#ifndef AUTOSTEERARM_H
#define AUTOSTEERARM_H

#include <QtGlobal>

// Pure logic for the "double-click, wait 5 s, engage on movement" autosteer
// activation mode.  No timers or Qt objects: the caller supplies a monotonic
// clock in milliseconds, which keeps the state machine easy to test and lets
// MainWindowState drive the QTimer and the UI separately.
class AutoSteerArm
{
public:
    static constexpr qint64 WindowMs = 5000;
    static constexpr double MinSpeedKph = 1.0;

    enum class Result {
        NotArmed,   // no arm window active
        Waiting,    // armed, conditions not met yet
        Engage,     // armed and all conditions met: arm is consumed
        Expired,    // the 5 s window ran out: arm is consumed
    };

    void arm(qint64 nowMs);
    void cancel();
    bool isArmed() const { return m_armed; }
    qint64 remainingMs(qint64 nowMs) const;
    bool isExpired(qint64 nowMs) const;

    // speedKph is the filtered vehicle speed (magnitude); min/max steer speed
    // are the configured limits.  Consumes the arm when engaging or expiring.
    Result evaluate(double speedKph, double minSteerSpeedKph,
                    double maxSteerSpeedKph, bool guidanceValid,
                    bool reverse, bool jobStarted, qint64 nowMs);

private:
    bool m_armed = false;
    qint64 m_deadlineMs = 0;
};

#endif // AUTOSTEERARM_H
