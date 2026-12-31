#pragma once

#include <QObject>
#include <QQmlEngine>
#include <QString>
#include <QTimer>
#include <QVariantList>

/// DJ controllers over Bluetooth LE MIDI (Android only): search, connect, and
/// connect again the last one at the next start. The work is in
/// BluetoothMidi.java; a connected controller then shows up as any other MIDI
/// device in the ControllerManager.
class QmlBluetoothMidi : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool supported READ supported CONSTANT)
    /// "idle", "scanning", "waiting" (the last controller is not there yet),
    /// "connecting", "connected"
    Q_PROPERTY(QString state READ state NOTIFY statusChanged)
    /// "", "denied" (permission), "off" (Bluetooth), "notfound", "failed", "lost",
    /// "cable" (it is connected over USB)
    Q_PROPERTY(QString error READ error NOTIFY statusChanged)
    Q_PROPERTY(QString deviceName READ deviceName NOTIFY statusChanged)
    /// The controller used last, searched at every start; empty if there is none
    Q_PROPERTY(QString savedName READ savedName NOTIFY statusChanged)
    /// Controllers found: {address, name}
    Q_PROPERTY(QVariantList devices READ devices NOTIFY statusChanged)
    QML_NAMED_ELEMENT(BluetoothMidi)
    QML_SINGLETON

  public:
    explicit QmlBluetoothMidi(QObject* parent = nullptr);

    static QmlBluetoothMidi* create(QQmlEngine* pQmlEngine, QJSEngine* pJsEngine);

    bool supported() const {
        return m_supported;
    }
    QString state() const {
        return m_state;
    }
    QString error() const {
        return m_error;
    }
    QString deviceName() const {
        return m_deviceName;
    }
    QString savedName() const;
    QVariantList devices() const {
        return m_devices;
    }

    /// Asks for the permission the first time
    Q_INVOKABLE void scan();
    Q_INVOKABLE void stopScan();
    Q_INVOKABLE void connectDevice(const QString& address);
    /// Also forgets the controller: it is not connected at the next start.
    /// Works with no connection too.
    Q_INVOKABLE void disconnectDevice();
    /// At the start of the app: searches for the controller used last, if any,
    /// unless one is connected with the cable. Never asks for a permission.
    Q_INVOKABLE void reconnect();

  signals:
    void statusChanged();

  private slots:
    void readStatus();

  private:
    void setError(const QString& error);
    /// After every request to the Java side
    void startPolling();

    const bool m_supported;
    QString m_state = QStringLiteral("idle");
    QString m_error;
    QString m_deviceName;
    QVariantList m_devices;
    QString m_lastStatus;
    int m_idlePolls = 0;
    QTimer m_timer;
};
