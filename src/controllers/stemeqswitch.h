#pragma once

#include <QHash>
#include <QMutex>
#include <QObject>
#include <QString>
#include <atomic>
#include <optional>

#include "preferences/usersettings.h"

namespace mixxx {

/// A button of any MIDI controller that turns its EQ knobs into stem volumes and
/// back, whatever its mapping: HIGH = vocals, MID = bass + other, LOW = drums,
/// as with SMART CFX on the DDJ-FLX4. The user chooses the button by pressing it.
/// A deck without stems keeps its EQ. Nothing jumps: after each change a knob
/// does nothing until it reaches the value it is going to drive.
///
/// The controllers call message() and knob() from their thread, the interface
/// calls the rest from the main thread.
class StemEqSwitch : public QObject {
    Q_OBJECT
  public:
    enum class Result {
        NotMine, ///< the mapping handles the message as ever
        Used,
        SwitchedOn,
        SwitchedOff,
    };

    static StemEqSwitch& instance();

    /// Reads the saved buttons. Call it before the controllers are opened.
    void setConfig(UserSettingsPointer pConfig);

    Result message(const QString& device,
            unsigned char status,
            unsigned char control,
            unsigned char value);
    /// A knob is about to set this control (parameter 0..1). True: the stems took
    /// it, or it is on its way to the value of the EQ, and the control must not move.
    bool knob(const QString& group, const QString& item, double parameter);
    /// The controller was closed: no stem mode that nothing can switch off
    void deviceClosed(const QString& device);

    bool hasButton(const QString& device) const;
    void clearButton(const QString& device);
    /// The next button pressed on this device becomes the switch
    void startLearning(const QString& device);
    void stopLearning();

    /// True the first time only, for each device
    bool firstTime(const QString& device);

  signals:
    /// From the thread of the controllers
    void learned(const QString& device, int status, int control);
    void buttonChanged(const QString& device);

  private slots:
    void slotSave(const QString& device, int status, int control);

  private:
    StemEqSwitch();

    struct Pickup {
        std::optional<double> last;
        bool released = false;
    };

    void switchTo(bool on);
    static bool reached(Pickup* pPickup, double knob, double target, double tolerance);

    mutable QMutex m_mutex;
    QHash<QString, int> m_buttons; // device -> status << 8 | control
    QString m_learningDevice;
    int m_learningCandidate = -1;
    UserSettingsPointer m_pConfig;

    std::atomic<bool> m_active{false};
    std::atomic<bool> m_everUsed{false};
    // Only the thread of the controllers
    QString m_activeDevice;
    QHash<int, Pickup> m_stemPickups; // deck * 4 + band
    QHash<int, Pickup> m_eqPickups;   // the knobs turned for the stems
};

} // namespace mixxx
