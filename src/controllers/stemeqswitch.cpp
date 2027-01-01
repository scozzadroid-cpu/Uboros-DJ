#include "controllers/stemeqswitch.h"

#include <QMutexLocker>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

#include "control/controlobject.h"
#include "moc_stemeqswitch.cpp"

namespace mixxx {

namespace {

const QString kGroup = QStringLiteral("[StemEqSwitch]");
const QString kToldGroup = QStringLiteral("[StemEqSwitchTold]");
const ConfigKey kStemModeKey(QStringLiteral("[Skin]"), QStringLiteral("stem_mode"));

constexpr int kDecks = 4;
constexpr int kLow = 0;
constexpr int kMid = 1;
constexpr int kHigh = 2;

// The same curve as common-stems.js: left end silent, centre the normal volume,
// right end the maximum of [ChannelN_StemK],volume
constexpr double kMaxGain = 2.0;
constexpr double kDeadZone = 0.02;
constexpr double kPickupTolerance = 0.03;

double volumeFromKnob(double knob) {
    knob = std::clamp(knob, 0.0, 1.0);
    if (knob < 0.5 - kDeadZone) {
        return std::pow(knob / (0.5 - kDeadZone), 1.5);
    }
    if (knob <= 0.5 + kDeadZone) {
        return 1.0;
    }
    return std::pow(kMaxGain, (knob - 0.5 - kDeadZone) / (0.5 - kDeadZone));
}

double knobFromVolume(double volume) {
    if (std::abs(volume - 1.0) < 0.001) {
        return 0.5;
    }
    if (volume < 1.0) {
        return (0.5 - kDeadZone) * std::pow(std::max(volume, 0.0), 1 / 1.5);
    }
    return 0.5 + kDeadZone +
            (0.5 - kDeadZone) * std::log(std::min(volume, kMaxGain)) / std::log(kMaxGain);
}

QString configName(QString device) {
    return device.replace(' ', '_').replace('/', '_').replace('\\', '_');
}

// Deck (1..4) and band of an EQ control, both names that the mappings use
bool eqBand(const QString& group, const QString& item, int* pDeck, int* pBand) {
    static const QHash<QString, int> kRackItems = {{QStringLiteral("parameter1"), kLow},
            {QStringLiteral("parameter2"), kMid},
            {QStringLiteral("parameter3"), kHigh}};
    static const QHash<QString, int> kChannelItems = {{QStringLiteral("filterLow"), kLow},
            {QStringLiteral("filterMid"), kMid},
            {QStringLiteral("filterHigh"), kHigh}};
    static const QRegularExpression kRack(
            QStringLiteral(R"(^\[EqualizerRack1_\[Channel(\d)\]_Effect1\]$)"));
    static const QRegularExpression kChannel(QStringLiteral(R"(^\[Channel(\d)\]$)"));
    const bool rack = kRackItems.contains(item);
    if (!rack && !kChannelItems.contains(item)) {
        return false;
    }
    const auto match = (rack ? kRack : kChannel).match(group);
    if (!match.hasMatch()) {
        return false;
    }
    *pDeck = match.captured(1).toInt();
    *pBand = rack ? kRackItems.value(item) : kChannelItems.value(item);
    return *pDeck >= 1 && *pDeck <= kDecks;
}

QString deckGroup(int deck) {
    return QStringLiteral("[Channel%1]").arg(deck);
}

ConfigKey stemVolumeKey(int deck, int stem) {
    return ConfigKey(QStringLiteral("[Channel%1_Stem%2]").arg(deck).arg(stem),
            QStringLiteral("volume"));
}

double controlValue(const ConfigKey& key) {
    ControlObject* pControl = ControlObject::getControl(key, ControlFlag::AllowMissingOrInvalid);
    return pControl ? pControl->get() : 0.0;
}

bool stemsReady(int deck) {
    return controlValue(ConfigKey(deckGroup(deck), QStringLiteral("stem_count"))) > 0 &&
            controlValue(ConfigKey(deckGroup(deck), QStringLiteral("stems_ready"))) > 0;
}

} // namespace

// static
StemEqSwitch& StemEqSwitch::instance() {
    static StemEqSwitch s_instance;
    return s_instance;
}

StemEqSwitch::StemEqSwitch() {
    connect(this, &StemEqSwitch::learned, this, &StemEqSwitch::slotSave, Qt::QueuedConnection);
}

void StemEqSwitch::setConfig(UserSettingsPointer pConfig) {
    const QMutexLocker locker(&m_mutex);
    m_pConfig = std::move(pConfig);
    m_buttons.clear();
    const QList<ConfigKey> keys = m_pConfig->getKeysWithGroup(kGroup);
    for (const ConfigKey& key : keys) {
        bool ok = false;
        const int button = m_pConfig->getValueString(key).toInt(&ok);
        if (ok && button > 0) {
            m_buttons.insert(key.item, button);
        }
    }
}

StemEqSwitch::Result StemEqSwitch::message(const QString& device,
        unsigned char status,
        unsigned char control,
        unsigned char value) {
    const int type = status & 0xF0;
    if (type != 0x80 && type != 0x90 && type != 0xB0) {
        return Result::NotMine;
    }
    // A button released may come as note off: the same button
    const int noteOn = type == 0x80 ? (status & 0x0F) | 0x90 : status;
    const int button = (noteOn << 8) | control;
    const bool pressed = type != 0x80 && value > 0;
    const QString name = configName(device);
    {
        const QMutexLocker locker(&m_mutex);
        if (!m_learningDevice.isEmpty() && m_learningDevice == name) {
            bool found = false;
            if (type == 0xB0) {
                // A knob or a fader sends these too: only a button goes from 127 to 0
                // in two messages
                found = value == 0 && m_learningCandidate == button;
                m_learningCandidate = value == 127 ? button : -1;
            } else {
                found = pressed;
            }
            if (found) {
                m_learningDevice.clear();
                m_learningCandidate = -1;
                m_buttons.insert(name, button);
                emit learned(name, noteOn, control);
            }
            // The buttons do nothing while one is being chosen; the knobs and the
            // releases go on as ever
            return (found || pressed) && type != 0xB0 ? Result::Used : Result::NotMine;
        }
        if (m_buttons.value(name, -1) != button) {
            return Result::NotMine;
        }
    }
    if (!pressed) {
        return Result::Used;
    }
    const bool on = !m_active.load();
    m_activeDevice = name;
    switchTo(on);
    return on ? Result::SwitchedOn : Result::SwitchedOff;
}

void StemEqSwitch::switchTo(bool on) {
    m_active.store(on);
    m_everUsed.store(true);
    m_stemPickups.clear();
    ControlObject::set(kStemModeKey, on ? 1.0 : 0.0);
    if (!on) {
        return;
    }
    // The separation of the tracks without stems, as the button of the DDJ-FLX4 does
    for (int deck = 1; deck <= kDecks; ++deck) {
        const QString group = deckGroup(deck);
        const ConfigKey separate(group, QStringLiteral("stem_separate"));
        if (controlValue(ConfigKey(group, QStringLiteral("track_loaded"))) > 0 &&
                controlValue(ConfigKey(group, QStringLiteral("stem_count"))) <= 0 &&
                ControlObject::exists(separate)) {
            ControlObject::set(separate, 1.0);
            ControlObject::set(separate, 0.0);
        }
    }
}

// static
bool StemEqSwitch::reached(Pickup* pPickup, double knob, double target, double tolerance) {
    if (pPickup->released) {
        return true;
    }
    const auto last = pPickup->last;
    pPickup->last = knob;
    pPickup->released = std::abs(knob - target) <= tolerance ||
            (last && (*last - target) * (knob - target) <= 0);
    return pPickup->released;
}

bool StemEqSwitch::knob(const QString& group, const QString& item, double parameter) {
    if (!m_everUsed.load()) {
        return false;
    }
    int deck = 0;
    int band = 0;
    if (!eqBand(group, item, &deck, &band)) {
        return false;
    }
    const int key = deck * 4 + band;
    if (m_active.load() && stemsReady(deck)) {
        // Bass and other together on MID
        const int first = band == kHigh ? 4 : (band == kMid ? 2 : 1);
        const int last = band == kHigh ? 4 : (band == kMid ? 3 : 1);
        const double volume = controlValue(stemVolumeKey(deck, first));
        // The whole middle of the knob is the normal volume
        const double tolerance = kPickupTolerance +
                (std::abs(volume - 1.0) < 0.001 ? kDeadZone : 0.0);
        if (reached(&m_stemPickups[key], parameter, knobFromVolume(volume), tolerance)) {
            for (int stem = first; stem <= last; ++stem) {
                ControlObject::set(stemVolumeKey(deck, stem), volumeFromKnob(parameter));
            }
        }
        m_eqPickups.insert(key, Pickup{parameter, false});
        return true;
    }
    const auto it = m_eqPickups.find(key);
    if (it == m_eqPickups.end()) {
        return false;
    }
    ControlObject* pControl = ControlObject::getControl(
            ConfigKey(group, item), ControlFlag::AllowMissingOrInvalid);
    if (!pControl ||
            reached(&it.value(), parameter, pControl->getParameter(), kPickupTolerance)) {
        m_eqPickups.erase(it);
        return false;
    }
    return true;
}

void StemEqSwitch::deviceClosed(const QString& device) {
    if (m_active.load() && m_activeDevice == configName(device)) {
        switchTo(false);
    }
}

bool StemEqSwitch::hasButton(const QString& device) const {
    const QMutexLocker locker(&m_mutex);
    return m_buttons.contains(configName(device));
}

void StemEqSwitch::clearButton(const QString& device) {
    const QString name = configName(device);
    {
        const QMutexLocker locker(&m_mutex);
        m_buttons.remove(name);
    }
    if (m_pConfig) {
        m_pConfig->remove(ConfigKey(kGroup, name));
        m_pConfig->save();
    }
    emit buttonChanged(name);
}

void StemEqSwitch::startLearning(const QString& device) {
    const QMutexLocker locker(&m_mutex);
    m_learningDevice = configName(device);
    m_learningCandidate = -1;
}

void StemEqSwitch::stopLearning() {
    const QMutexLocker locker(&m_mutex);
    m_learningDevice.clear();
}

void StemEqSwitch::slotSave(const QString& device, int status, int control) {
    if (m_pConfig) {
        m_pConfig->setValue(ConfigKey(kGroup, device), (status << 8) | control);
        m_pConfig->save();
    }
    emit buttonChanged(device);
}

bool StemEqSwitch::firstTime(const QString& device) {
    if (!m_pConfig) {
        return false;
    }
    const ConfigKey key(kToldGroup, configName(device));
    if (m_pConfig->getValue(key, false)) {
        return false;
    }
    m_pConfig->setValue(key, true);
    m_pConfig->save();
    return true;
}

} // namespace mixxx
