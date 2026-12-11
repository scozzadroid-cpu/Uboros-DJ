#include "qml/qmlconfigproxy.h"

#include "moc_qmlconfigproxy.cpp"
#include "preferences/colorpalettesettings.h"
#include "control/controlobject.h"
#include "preferences/constants.h"

#include <QCoreApplication>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFunctions>

#include "util/logger.h"
#include "util/useractivity.h"
#include <QEvent>
#include <algorithm>

#ifdef __ANDROID__
#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>
#endif

namespace {
QVariantList paletteToQColorList(const ColorPalette& palette) {
    QVariantList colors;
    for (mixxx::RgbColor rgbColor : palette) {
        colors.append(mixxx::RgbColor::toQVariantColor(rgbColor));
    }
    return colors;
}

const QString kPreferencesGroup = QStringLiteral("[Preferences]");
const QString kMultiSamplingKey = QStringLiteral("multi_sampling");
const QString k3DHardwareAccelerationKey = QStringLiteral("force_hardware_acceleration");

const QString kWaveformGroup = QStringLiteral("[Waveform]");
const QString kWaveformZoomSynchronizationKey = QStringLiteral("ZoomSynchronization");
const QString kWaveformDefaultZoomKey = QStringLiteral("DefaultZoom");
const bool kWaveformZoomSynchronizationDefault = true;
const double kWaveformDefaultZoomDefault = 3.0;
const QString kWaveformGpuKey = QStringLiteral("GpuRendering");
const QString kScreenGroup = QStringLiteral("[Screen]");
const QString kTutorialGroup = QStringLiteral("[Tutorial]");
const QString kTutorialDoneKey = QStringLiteral("Done");
const QString kBurnInProtectionKey = QStringLiteral("BurnInProtection");
const QString kScreenOffMinutesKey = QStringLiteral("ScreenOffMinutes");
const QString kSkinGroup = QStringLiteral("[Skin]");
const QString kInterfaceProfileKey = QStringLiteral("interface_profile");
const QString kInterfaceProfileDefault = QStringLiteral("uboros");

#ifdef __ANDROID__
// ApplicationExitInfo.REASON_* of the previous run of this app, or -1.
int readPreviousExitReason() {
    QJniEnvironment env;
    QJniObject activity = QNativeInterface::QAndroidApplication::context();
    if (!activity.isValid()) {
        return -1;
    }
    QJniObject service = activity.callObjectMethod("getSystemService",
            "(Ljava/lang/String;)Ljava/lang/Object;",
            QJniObject::fromString(QStringLiteral("activity")).object<jstring>());
    int reason = -1;
    if (service.isValid()) {
        // The running process is not in the history yet: entry 0 is the last one
        // that died.
        QJniObject list = service.callObjectMethod("getHistoricalProcessExitReasons",
                "(Ljava/lang/String;II)Ljava/util/List;",
                activity.callObjectMethod<jstring>("getPackageName").object<jstring>(),
                0,
                1);
        if (list.isValid() && !list.callMethod<jboolean>("isEmpty")) {
            QJniObject info = list.callObjectMethod("get", "(I)Ljava/lang/Object;", 0);
            if (info.isValid()) {
                reason = info.callMethod<jint>("getReason");
            }
        }
    }
    if (env.checkAndClearExceptions()) {
        return -1;
    }
    return reason;
}
#endif

/// The interface profiles QML knows about
bool isValidInterfaceProfile(const QString& profile) {
#ifndef __NO_STAGE_PROFILE__
    if (profile == QStringLiteral("stage")) {
        return true;
    }
#endif
    return profile == QStringLiteral("uboros") ||
            profile == QStringLiteral("club") ||
            profile == QStringLiteral("stack");
}

const mixxx::Logger kLogger("QmlConfigProxy");

#ifndef GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS
#define GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS 0x8B4C
#endif

/// Whether the GPU can draw the waveforms (waveformfiltered.vert): OpenGL
/// (ES) 3 or newer, texture reads in the vertex shader, and a hardware
/// renderer (with a software one the CPU renderer is cheaper).
bool detectWaveformGpuSupport() {
    QOffscreenSurface surface;
    surface.create();
    QOpenGLContext context;
    if (!context.create() || !context.makeCurrent(&surface)) {
        kLogger.warning() << "GPU waveform: no OpenGL context, using the CPU";
        return false;
    }
    QOpenGLFunctions* pFunctions = context.functions();
    GLint vertexTextureUnits = 0;
    pFunctions->glGetIntegerv(GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS, &vertexTextureUnits);
    const auto renderer = QByteArray(reinterpret_cast<const char*>(
                                             pFunctions->glGetString(GL_RENDERER)))
                                  .toLower();
    const QSurfaceFormat format = context.format();
    context.doneCurrent();
    const bool software = renderer.contains("llvmpipe") ||
            renderer.contains("softpipe") || renderer.contains("swiftshader") ||
            renderer.contains("software");
    const bool supported = format.majorVersion() >= 3 && vertexTextureUnits > 0 && !software;
    kLogger.info() << "GPU waveform:" << (supported ? "supported" : "not supported")
                   << "-" << renderer << "OpenGL" << format.majorVersion()
                   << format.minorVersion() << (context.isOpenGLES() ? "ES" : "")
                   << "vertex texture units" << vertexTextureUnits;
    return supported;
}

} // namespace

namespace mixxx {
namespace qml {

namespace {
void applyNormalizeLevel(bool enabled);
} // namespace

QmlConfigProxy::QmlConfigProxy(
        UserSettingsPointer pConfig, QObject* parent)
        : QObject(parent), m_pConfig(pConfig) {
    // DJ controller input (any thread, queued here) and touches wake the
    // screen; the filter sees every input event of the windows: a type
    // check each, no cost worth measuring
    connect(UserActivity::instance(),
            &UserActivity::activity,
            this,
            &QmlConfigProxy::userActivity,
            Qt::QueuedConnection);
    QCoreApplication::instance()->installEventFilter(this);
    // The ReplayGain controls of the engine start at their own defaults: bring
    // them to what was chosen (on unless the DJ turned it off)
    applyNormalizeLevel(normalizeLevel());
}

QVariantList QmlConfigProxy::getHotcueColorPalette() {
    ColorPaletteSettings colorPaletteSettings(m_pConfig);
    return paletteToQColorList(colorPaletteSettings.getHotcueColorPalette());
}

QVariantList QmlConfigProxy::getTrackColorPalette() {
    ColorPaletteSettings colorPaletteSettings(m_pConfig);
    return paletteToQColorList(colorPaletteSettings.getTrackColorPalette());
}

int QmlConfigProxy::getMultiSamplingLevel() {
    return static_cast<int>(m_pConfig->getValue(
            ConfigKey(kPreferencesGroup, kMultiSamplingKey),
            mixxx::preferences::MultiSamplingMode::Disabled));
}

bool QmlConfigProxy::useAcceleration() {
    if (!m_pConfig->exists(
                ConfigKey(kPreferencesGroup, k3DHardwareAccelerationKey))) {
        // TODO: detect whether QML currently run with 3D acceleration. QSGRendererInterface?
        return false;
    }
    return m_pConfig->getValue<bool>(
            ConfigKey(kPreferencesGroup, k3DHardwareAccelerationKey));
}

bool QmlConfigProxy::waveformZoomSynchronization() {
    return m_pConfig->getValue(
            ConfigKey(kWaveformGroup, kWaveformZoomSynchronizationKey),
            kWaveformZoomSynchronizationDefault);
}
double QmlConfigProxy::waveformDefaultZoom() {
    return m_pConfig->getValue(
            ConfigKey(kWaveformGroup, kWaveformDefaultZoomKey),
            kWaveformDefaultZoomDefault);
}

// static
bool QmlConfigProxy::waveformGpuSupported() {
    // Once per run, on the first call (GUI thread)
    static const bool supported = detectWaveformGpuSupport();
    return supported;
}

// static
bool QmlConfigProxy::useWaveformGpu() {
    if (!s_pUserSettings) {
        return false;
    }
    const ConfigKey key(kWaveformGroup, kWaveformGpuKey);
    if (!s_pUserSettings->exists(key)) {
        // First start: decide from what the GPU can do; the user can
        // change it in the dashboard
        s_pUserSettings->setValue(key, waveformGpuSupported());
    }
    return s_pUserSettings->getValue<bool>(key) && waveformGpuSupported();
}

bool QmlConfigProxy::waveformGpu() const {
    return useWaveformGpu();
}

void QmlConfigProxy::setWaveformGpu(bool enabled) {
    if (enabled && !waveformGpuSupported()) {
        return;
    }
    if (enabled == waveformGpu()) {
        return;
    }
    m_pConfig->setValue(ConfigKey(kWaveformGroup, kWaveformGpuKey), enabled);
    m_pConfig->save();
    emit waveformGpuChanged(enabled);
}

bool QmlConfigProxy::tutorialDone() const {
    return m_pConfig->getValue(ConfigKey(kTutorialGroup, kTutorialDoneKey), false);
}

void QmlConfigProxy::setTutorialDone(bool done) {
    if (done == tutorialDone()) {
        return;
    }
    m_pConfig->setValue(ConfigKey(kTutorialGroup, kTutorialDoneKey), done);
    m_pConfig->save();
    emit tutorialDoneChanged(done);
}

namespace {
const ConfigKey kNormalizeLevelKey(QStringLiteral("[Audio]"), QStringLiteral("NormalizeLevel"));
// SMART CFX of the DDJ-FLX4 as a switch (see stemLock); QmlApplication reads the same key
const ConfigKey kStemLockKey(QStringLiteral("[Controls]"), QStringLiteral("SmartCfxStemLock"));
// Crossfader off at start (default on: the user's private build, 09/12/2026); QmlApplication reads it
const ConfigKey kCrossfaderOffAtStartKey(
        QStringLiteral("[Controls]"), QStringLiteral("CrossfaderOffAtStart"));

// Sets the engine's ReplayGain controls (EnginePregain): on, a track is played at
// its measured loudness (a track not measured yet at -6 dB, until its analysis
// is done); off, the pregain stays at what the knob says, nothing is added.
void applyNormalizeLevel(bool enabled) {
    ControlObject::set(ConfigKey(QStringLiteral("[ReplayGain]"), QStringLiteral("ReplayGainEnabled")),
            enabled ? 1.0 : 0.0);
    ControlObject::set(ConfigKey(QStringLiteral("[ReplayGain]"), QStringLiteral("ReplayGainBoost")), 1.0);
    ControlObject::set(ConfigKey(QStringLiteral("[ReplayGain]"), QStringLiteral("DefaultBoost")),
            enabled ? 0.5012 : 1.0); // -6 dB
}
} // namespace

bool QmlConfigProxy::normalizeLevel() const {
    // On by default (22/11/2026): the tracks of today are mastered to 0 dBFS, so
    // with the volume left untouched two decks, an EQ boost or a filter clip the
    // master and the DJ has to keep the trim low by hand. Normalized, the peaks
    // of a typical track sit 7-9 dB below full scale
    return m_pConfig->getValue(kNormalizeLevelKey, true);
}

void QmlConfigProxy::setNormalizeLevel(bool enabled) {
    if (enabled == normalizeLevel()) {
        return;
    }
    m_pConfig->setValue(kNormalizeLevelKey, enabled);
    m_pConfig->save();
    applyNormalizeLevel(enabled);
    emit normalizeLevelChanged(enabled);
}

bool QmlConfigProxy::stemLock() const {
    return m_pConfig->getValue(kStemLockKey, false);
}

void QmlConfigProxy::setStemLock(bool enabled) {
    if (enabled == stemLock()) {
        return;
    }
    m_pConfig->setValue(kStemLockKey, enabled);
    m_pConfig->save();
    // The control the controller script reads (made by QmlApplication)
    ControlObject::set(ConfigKey(QStringLiteral("[Skin]"), QStringLiteral("stem_lock")),
            enabled ? 1.0 : 0.0);
    emit stemLockChanged(enabled);
}

bool QmlConfigProxy::crossfaderOffAtStart() const {
    return m_pConfig->getValue(kCrossfaderOffAtStartKey, true);
}

void QmlConfigProxy::setCrossfaderOffAtStart(bool enabled) {
    if (enabled == crossfaderOffAtStart()) {
        return;
    }
    m_pConfig->setValue(kCrossfaderOffAtStartKey, enabled);
    m_pConfig->save();
    emit crossfaderOffAtStartChanged(enabled);
}

bool QmlConfigProxy::burnInProtection() const {
    return m_pConfig->getValue(ConfigKey(kScreenGroup, kBurnInProtectionKey), false);
}

void QmlConfigProxy::setBurnInProtection(bool enabled) {
    if (enabled == burnInProtection()) {
        return;
    }
    m_pConfig->setValue(ConfigKey(kScreenGroup, kBurnInProtectionKey), enabled);
    m_pConfig->save();
    emit burnInProtectionChanged(enabled);
}

namespace {
const ConfigKey kLogMaxFileSizeKey(QStringLiteral("[Logging]"), QStringLiteral("MaxFileSizeMb"));
const ConfigKey kLogMaxOldFilesKey(QStringLiteral("[Logging]"), QStringLiteral("MaxOldFiles"));
} // namespace

int QmlConfigProxy::logMaxFileSizeMb() const {
    return std::max(0, m_pConfig->getValue(kLogMaxFileSizeKey, 100));
}

void QmlConfigProxy::setLogMaxFileSizeMb(int megabytes) {
    megabytes = std::max(0, megabytes);
    if (megabytes == logMaxFileSizeMb() && !m_pConfig->getValueString(kLogMaxFileSizeKey).isEmpty()) {
        return;
    }
    m_pConfig->setValue(kLogMaxFileSizeKey, megabytes);
    m_pConfig->save();
    emit logLimitsChanged();
}

int QmlConfigProxy::logMaxOldFiles() const {
    return std::clamp(m_pConfig->getValue(kLogMaxOldFilesKey, 10), 1, 50);
}

void QmlConfigProxy::setLogMaxOldFiles(int files) {
    files = std::clamp(files, 1, 50);
    if (files == logMaxOldFiles() && !m_pConfig->getValueString(kLogMaxOldFilesKey).isEmpty()) {
        return;
    }
    m_pConfig->setValue(kLogMaxOldFilesKey, files);
    m_pConfig->save();
    emit logLimitsChanged();
}

int QmlConfigProxy::screenOffMinutes() const {
    // 5 minutes by default (22/11/2026): a screen that stays on with a still
    // interface can burn in on an OLED display. 0 = never, still the DJ's choice
    // (it is saved as 0 when picked)
    return std::max(0, m_pConfig->getValue(ConfigKey(kScreenGroup, kScreenOffMinutesKey), 5));
}

void QmlConfigProxy::setScreenOffMinutes(int minutes) {
    minutes = std::max(0, minutes);
    if (minutes == screenOffMinutes()) {
        return;
    }
    m_pConfig->setValue(ConfigKey(kScreenGroup, kScreenOffMinutesKey), minutes);
    m_pConfig->save();
    emit screenOffMinutesChanged(minutes);
}

bool QmlConfigProxy::stageProfile() const {
#ifdef __NO_STAGE_PROFILE__
    return false;
#else
    return true;
#endif
}

int QmlConfigProxy::lastExitReason() const {
#ifdef __ANDROID__
    static const int reason = []() {
        const int r = readPreviousExitReason();
        kLogger.info() << "previous run ended with Android exit reason" << r;
        return r;
    }();
    return reason;
#else
    return -1;
#endif
}

bool QmlConfigProxy::lastExitUnexpected() const {
    // ApplicationExitInfo: 1 EXIT_SELF, 8 PERMISSION_CHANGE, 10 USER_REQUESTED,
    // 11 USER_STOPPED, 15 PACKAGE_STATE_CHANGE, 16 PACKAGE_UPDATED are on
    // purpose. -1 = no information: treated as on purpose (nothing is restored).
    switch (lastExitReason()) {
    case -1:
    case 1:
    case 8:
    case 10:
    case 11:
    case 15:
    case 16:
        return false;
    default:
        return true;
    }
}

QString QmlConfigProxy::interfaceProfile() const {
    const QString profile = m_pConfig->getValueString(
            ConfigKey(kSkinGroup, kInterfaceProfileKey));
    return isValidInterfaceProfile(profile) ? profile : kInterfaceProfileDefault;
}

void QmlConfigProxy::setInterfaceProfile(const QString& profile) {
    if (!isValidInterfaceProfile(profile)) {
        return;
    }
    if (profile == interfaceProfile()) {
        return;
    }
    m_pConfig->setValue(ConfigKey(kSkinGroup, kInterfaceProfileKey), profile);
    m_pConfig->save();
    emit interfaceProfileChanged(profile);
}

void QmlConfigProxy::setScreenAsleep(bool asleep) {
    if (asleep == m_screenAsleep) {
        return;
    }
    m_screenAsleep = asleep;
    emit screenAsleepChanged(asleep);
}

bool QmlConfigProxy::eventFilter(QObject* pObject, QEvent* pEvent) {
    // Only the events for the window itself, not the copies Qt Quick hands
    // on to the items
    if (!pObject->isWindowType()) {
        return QObject::eventFilter(pObject, pEvent);
    }
    switch (pEvent->type()) {
    case QEvent::TouchBegin:
    case QEvent::MouseButtonPress:
        if (m_screenAsleep) {
            // This touch only wakes the screen: swallow it to its end, and
            // the mouse events Qt synthesizes from it (they may follow the
            // touch end)
            emit userActivity();
            setScreenAsleep(false);
            m_swallowingTouch = true;
            m_swallowTimer.start();
            return true;
        }
        if (m_swallowingTouch || isSwallowWindowOpen()) {
            return true;
        }
        emit userActivity();
        break;
    case QEvent::TouchUpdate:
    case QEvent::MouseMove:
        if (m_swallowingTouch || isSwallowWindowOpen()) {
            return true;
        }
        break;
    case QEvent::TouchEnd:
    case QEvent::TouchCancel:
    case QEvent::MouseButtonRelease:
    case QEvent::MouseButtonDblClick:
        if (m_swallowingTouch || isSwallowWindowOpen()) {
            m_swallowingTouch = false;
            // Keep the short window open for the synthesized release
            m_swallowTimer.start();
            return true;
        }
        break;
    default:
        break;
    }
    return QObject::eventFilter(pObject, pEvent);
}

bool QmlConfigProxy::isSwallowWindowOpen() const {
    constexpr qint64 kSwallowMs = 400;
    return m_swallowTimer.isValid() && m_swallowTimer.elapsed() < kSwallowMs;
}

// static
QmlConfigProxy* QmlConfigProxy::create(QQmlEngine* pQmlEngine, QJSEngine* pJsEngine) {
    // The implementation of this method is mostly taken from the code example
    // that shows the replacement for `qmlRegisterSingletonInstance()` when
    // using `QML_SINGLETON`.
    // https://doc.qt.io/qt-6/qqmlengine.html#QML_SINGLETON

    // The instance has to exist before it is used. We cannot replace it.
    VERIFY_OR_DEBUG_ASSERT(s_pUserSettings) {
        qWarning() << "UserSettings hasn't been registered yet";
        return nullptr;
    }
    // On the GUI thread, before any waveform display: the renderers are
    // made on the render thread, which must not create OpenGL contexts or
    // write the settings
    useWaveformGpu();
    return new QmlConfigProxy(s_pUserSettings, pQmlEngine);
}

void QmlConfigProxy::setScreenOrientation(ScreenOrientation orientation) {
#ifdef __ANDROID__
    // android.content.pm.ActivityInfo constants
    constexpr jint kSensorLandscape = 6;
    constexpr jint kSensorPortrait = 7;
    constexpr jint kFullUser = 13;
    jint value = kFullUser;
    switch (orientation) {
    case ScreenOrientation::Landscape:
        value = kSensorLandscape;
        break;
    case ScreenOrientation::Portrait:
        value = kSensorPortrait;
        break;
    case ScreenOrientation::Any:
        break;
    }
    QNativeInterface::QAndroidApplication::runOnAndroidMainThread([value]() {
        QJniObject activity = QNativeInterface::QAndroidApplication::context();
        if (activity.isValid()) {
            activity.callMethod<void>("setRequestedOrientation", "(I)V", value);
        }
    });
#else
    Q_UNUSED(orientation);
#endif
}

} // namespace qml
} // namespace mixxx
