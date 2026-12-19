#include "autosteerarm.h"

#include <algorithm>
#include <cmath>

void AutoSteerArm::arm(qint64 nowMs)
{
    m_armed = true;
    m_deadlineMs = nowMs + WindowMs;
}

void AutoSteerArm::cancel()
{
    m_armed = false;
    m_deadlineMs = 0;
}

qint64 AutoSteerArm::remainingMs(qint64 nowMs) const
{
    if (!m_armed)
        return 0;
    return std::max<qint64>(0, m_deadlineMs - nowMs);
}

bool AutoSteerArm::isExpired(qint64 nowMs) const
{
    return m_armed && nowMs >= m_deadlineMs;
}

AutoSteerArm::Result AutoSteerArm::evaluate(double speedKph,
                                            double minSteerSpeedKph,
                                            double maxSteerSpeedKph,
                                            bool guidanceValid,
                                            bool reverse,
                                            bool jobStarted,
                                            qint64 nowMs)
{
    if (!m_armed)
        return Result::NotArmed;

    if (isExpired(nowMs)) {
        cancel();
        return Result::Expired;
    }

    const double speed = std::fabs(speedKph);
    const bool conditionsMet = jobStarted
            && guidanceValid
            && !reverse
            && speed > MinSpeedKph
            && speed >= minSteerSpeedKph
            && speed <= maxSteerSpeedKph;

    if (!conditionsMet)
        return Result::Waiting;

    cancel();
    return Result::Engage;
}
