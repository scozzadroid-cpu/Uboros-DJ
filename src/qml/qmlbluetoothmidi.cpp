#include "qml/qmlbluetoothmidi.h"

#include <QStringList>
#include <QVariantMap>

#include "controllers/controllermanager.h"
#include "moc_qmlbluetoothmidi.cpp"
#include "qml/qmlconfigproxy.h"
#include "qml/qmlpreferencesproxy.h"
#include "util/logger.h"

#ifdef Q_OS_ANDROID
#include <QCoreApplication>
#include <QJniEnvironment>
#include <QJniObject>
#include <QtCore/private/qandroidextras_p.h>
#endif

namespace {

const mixxx::Logger kLogger("BluetoothMidi");

const ConfigKey kLastAddress(QStringLiteral("[BluetoothMidi]"), QStringLiteral("address"));
const ConfigKey kLastName(QStringLiteral("[BluetoothMidi]"), QStringLiteral("name"));

// The Java side is asked for its state: often while something moves, slowly
// while a controller is connected or waited for, never when Bluetooth is not used
constexpr int kPollBusyMs = 300;
constexpr int kPollSlowMs = 1500;
// A request is posted to the main thread of Android, which may start it late:
// this many polls with nothing new before the asking ends
constexpr int kIdlePolls = 10;

#ifdef Q_OS_ANDROID
constexpr const char* kClass = "org/mixxx/BluetoothMidi";
constexpr const char* kContextSignature = "(Landroid/content/Context;)V";

QJniObject androidContext() {
    return QNativeInterface::QAndroidApplication::context();
}

bool callBool(const char* method) {
    const bool result = QJniObject::callStaticMethod<jboolean>(kClass,
            method,
            "(Landroid/content/Context;)Z",
            androidContext().object<jobject>());
    QJniEnvironment env;
    return !env.checkAndClearExceptions() && result;
}

void call(const char* method) {
    QJniObject::callStaticMethod<void>(
            kClass, method, kContextSignature, androidContext().object<jobject>());
    QJniEnvironment env;
    env.checkAndClearExceptions();
}
#endif

bool isSupported() {
#ifdef Q_OS_ANDROID
    return callBool("isSupported");
#else
    return false;
#endif
}

} // namespace

QmlBluetoothMidi::QmlBluetoothMidi(QObject* parent)
        : QObject(parent),
          m_supported(isSupported()) {
    connect(&m_timer, &QTimer::timeout, this, &QmlBluetoothMidi::readStatus);
}

// static
QmlBluetoothMidi* QmlBluetoothMidi::create(QQmlEngine* pQmlEngine, QJSEngine*) {
    return new QmlBluetoothMidi(pQmlEngine);
}

void QmlBluetoothMidi::setError(const QString& error) {
    if (m_error != error) {
        m_error = error;
        emit statusChanged();
    }
}

void QmlBluetoothMidi::startPolling() {
    m_idlePolls = 0;
    m_timer.start(kPollBusyMs);
}

QString QmlBluetoothMidi::savedName() const {
    UserSettingsPointer pConfig = mixxx::qml::QmlConfigProxy::get();
    const QString name = pConfig->getValueString(kLastName);
    return name.isEmpty() ? pConfig->getValueString(kLastAddress) : name;
}

void QmlBluetoothMidi::scan() {
#ifdef Q_OS_ANDROID
    if (!m_supported) {
        return;
    }
    if (!callBool("hasPermission")) {
        // One question for the user: the two belong to "Nearby devices"
        // (Android answers the second one by itself after a yes to the first;
        // after a no it would ask again)
        QtAndroidPrivate::requestPermission(
                QStringLiteral("android.permission.BLUETOOTH_SCAN"))
                .then(this, [this](QtAndroidPrivate::PermissionResult result) {
                    if (result != QtAndroidPrivate::Authorized) {
                        kLogger.info() << "permission denied";
                        setError(QStringLiteral("denied"));
                        return;
                    }
                    QtAndroidPrivate::requestPermission(
                            QStringLiteral("android.permission.BLUETOOTH_CONNECT"))
                            .then(this, [this](QtAndroidPrivate::PermissionResult) {
                                if (callBool("hasPermission")) {
                                    scan();
                                } else {
                                    kLogger.info() << "permission denied";
                                    setError(QStringLiteral("denied"));
                                }
                            });
                });
        return;
    }
    call("scan");
    startPolling();
#endif
}

void QmlBluetoothMidi::stopScan() {
#ifdef Q_OS_ANDROID
    if (m_supported) {
        call("stopScan");
        startPolling();
    }
#endif
}

void QmlBluetoothMidi::connectDevice(const QString& address) {
#ifdef Q_OS_ANDROID
    QJniObject::callStaticMethod<void>(kClass,
            "connect",
            "(Landroid/content/Context;Ljava/lang/String;)V",
            androidContext().object<jobject>(),
            QJniObject::fromString(address).object<jstring>());
    QJniEnvironment env;
    env.checkAndClearExceptions();
    startPolling();
#else
    Q_UNUSED(address);
#endif
}

void QmlBluetoothMidi::disconnectDevice() {
#ifdef Q_OS_ANDROID
    UserSettingsPointer pConfig = mixxx::qml::QmlConfigProxy::get();
    pConfig->remove(kLastAddress);
    pConfig->remove(kLastName);
    // The app holds the device twice: the port of the mapping is closed first (with
    // its goodbye to the lights), then the link itself
    const auto pManager = mixxx::qml::QmlControllerManagerProxy::manager();
    if (pManager) {
        QMetaObject::invokeMethod(pManager.get(), [pManager] {
            pManager->closeBluetoothControllers();
            call("disconnect");
        });
    } else {
        call("disconnect");
    }
    startPolling();
    emit statusChanged(); // savedName
#endif
}

void QmlBluetoothMidi::reconnect() {
#ifdef Q_OS_ANDROID
    UserSettingsPointer pConfig = mixxx::qml::QmlConfigProxy::get();
    const QString address = pConfig->getValueString(kLastAddress);
    if (!m_supported || address.isEmpty() || !callBool("hasPermission")) {
        return;
    }
    QJniObject::callStaticMethod<void>(kClass,
            "reconnect",
            "(Landroid/content/Context;Ljava/lang/String;Ljava/lang/String;)V",
            androidContext().object<jobject>(),
            QJniObject::fromString(address).object<jstring>(),
            QJniObject::fromString(pConfig->getValueString(kLastName)).object<jstring>());
    QJniEnvironment env;
    env.checkAndClearExceptions();
    startPolling();
#endif
}

void QmlBluetoothMidi::readStatus() {
#ifdef Q_OS_ANDROID
    const QString status = QJniObject::callStaticObjectMethod(
            kClass, "getStatus", "()Ljava/lang/String;")
                                   .toString();
    QJniEnvironment env;
    if (env.checkAndClearExceptions() || status == m_lastStatus) {
        // Nothing moves any more: stop asking
        if (m_state == QStringLiteral("idle") && ++m_idlePolls >= kIdlePolls) {
            m_timer.stop();
        }
        return;
    }
    m_lastStatus = status;
    m_idlePolls = 0;
    const QStringList lines = status.split(QChar('\n'));
    const QStringList head = lines.first().split(QChar('|'));
    if (head.size() < 4) {
        return;
    }
    const QString previous = m_state;
    m_state = head.at(0);
    m_error = head.at(1);
    m_deviceName = head.at(3);
    m_devices.clear();
    for (qsizetype i = 1; i < lines.size(); ++i) {
        QVariantMap device;
        device.insert(QStringLiteral("address"), lines.at(i).section(QChar('|'), 0, 0));
        device.insert(QStringLiteral("name"), lines.at(i).section(QChar('|'), 1));
        m_devices.append(device);
    }
    if (m_state != previous) {
        kLogger.info() << m_state << m_error << m_deviceName;
        if (m_state == QStringLiteral("connected")) {
            UserSettingsPointer pConfig = mixxx::qml::QmlConfigProxy::get();
            pConfig->setValue(kLastAddress, head.at(2));
            pConfig->setValue(kLastName, m_deviceName);
        }
    }
    const bool slow = m_state == QStringLiteral("connected") ||
            m_state == QStringLiteral("waiting");
    m_timer.start(slow ? kPollSlowMs : kPollBusyMs);
    emit statusChanged();
#endif
}
