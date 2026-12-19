// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Regression test for the double-click armed autosteer activation logic.
// Plain executable, returns non-zero on failure:
//   cmake -DAOG_BUILD_TESTS=ON, then ctest.

#include "autosteerarm.h"

#include <cstdio>

namespace {

int failures = 0;

void check(bool ok, const char *name, const char *what)
{
    std::printf("%s %-34s %s\n", ok ? "  ok  " : "FAILED", name, what);
    if (!ok) failures++;
}

using R = AutoSteerArm::Result;

void testArmAndCancel()
{
    AutoSteerArm a;
    check(!a.isArmed(), "initial", "not armed");
    check(a.evaluate(5.0, 0.0, 15.0, true, false, true, 0) == R::NotArmed,
          "initial", "evaluate while idle is NotArmed");
    check(a.remainingMs(0) == 0, "initial", "no remaining time when idle");

    a.arm(1000);
    check(a.isArmed(), "arm", "armed after arm()");
    check(a.remainingMs(1000) == 5000, "arm", "window is 5 s");

    a.cancel();
    check(!a.isArmed(), "cancel", "disarmed after cancel()");
    check(a.evaluate(5.0, 0.0, 15.0, true, false, true, 2000) == R::NotArmed,
          "cancel", "cannot engage after cancel");
}

void testSpeedThresholdAndEngage()
{
    AutoSteerArm a;
    a.arm(0);
    check(a.evaluate(0.0, 0.0, 15.0, true, false, true, 100) == R::Waiting,
          "speed", "stationary waits");
    check(a.evaluate(1.0, 0.0, 15.0, true, false, true, 100) == R::Waiting,
          "speed", "exactly 1 km/h waits (strictly greater required)");
    check(a.evaluate(1.0001, 0.0, 15.0, true, false, true, 100) == R::Engage,
          "speed", "just above 1 km/h engages");
    check(!a.isArmed(), "engage", "arm consumed when engaging");
    check(a.evaluate(5.0, 0.0, 15.0, true, false, true, 200) == R::NotArmed,
          "engage", "does not engage twice");
}

void testArmWindow()
{
    AutoSteerArm a;
    a.arm(10000);
    check(a.remainingMs(10000) == 5000, "window", "full window right after arm");
    check(a.remainingMs(12500) == 2500, "window", "remaining time counts down");
    check(a.evaluate(5.0, 0.0, 15.0, true, false, true, 14999) == R::Engage,
          "window", "engages just before deadline");

    AutoSteerArm b;
    b.arm(10000);
    check(b.evaluate(0.0, 0.0, 15.0, true, false, true, 14999) == R::Waiting,
          "window", "still waiting just before deadline");
    check(b.isArmed(), "window", "still armed just before deadline");
    check(b.evaluate(5.0, 0.0, 15.0, true, false, true, 15000) == R::Expired,
          "window", "expires at exactly 5 s");
    check(!b.isArmed(), "window", "arm consumed on expiry");
    check(b.evaluate(5.0, 0.0, 15.0, true, false, true, 15001) == R::NotArmed,
          "window", "cannot engage after expiry");
}

void testRearmRestartsWindow()
{
    AutoSteerArm a;
    a.arm(1000);
    a.arm(3000);
    check(a.remainingMs(3000) == 5000, "rearm", "second arm restarts the 5 s window");
    check(a.evaluate(5.0, 0.0, 15.0, true, false, true, 7999) == R::Engage,
          "rearm", "engages according to the new deadline");

    AutoSteerArm b;
    b.arm(1000);
    b.arm(3000);
    check(b.evaluate(0.0, 0.0, 15.0, true, false, true, 6000) == R::Waiting,
          "rearm", "old deadline does not expire the re-armed state");
    check(b.evaluate(0.0, 0.0, 15.0, true, false, true, 8000) == R::Expired,
          "rearm", "new deadline expires");
}

void testSafetyConditions()
{
    auto eval = [](double speed, double minS, double maxS, bool guidance,
                   bool reverse, bool job) {
        AutoSteerArm a;
        a.arm(0);
        return a.evaluate(speed, minS, maxS, guidance, reverse, job, 1000);
    };

    check(eval(5.0, 0.0, 15.0, false, false, true) == R::Waiting,
          "conditions", "no guidance line waits");
    check(eval(5.0, 0.0, 15.0, true, false, false) == R::Waiting,
          "conditions", "job not started waits");
    check(eval(5.0, 0.0, 15.0, true, true, true) == R::Waiting,
          "conditions", "reverse waits");
    check(eval(15.0, 0.0, 15.0, true, false, true) == R::Engage,
          "conditions", "speed equal to max engages");
    check(eval(15.1, 0.0, 15.0, true, false, true) == R::Waiting,
          "conditions", "above max speed waits");
    check(eval(1.5, 2.0, 15.0, true, false, true) == R::Waiting,
          "conditions", "respects min steer speed setting");
    check(eval(2.0, 2.0, 15.0, true, false, true) == R::Engage,
          "conditions", "engages at min steer speed above 1 km/h");
    check(eval(-5.0, 0.0, 15.0, true, false, true) == R::Engage,
          "conditions", "uses speed magnitude");
    check(eval(5.0, 10.0, 5.0, true, false, true) == R::Waiting,
          "conditions", "inverted min/max never engages");
}

void testWaitingThenExpire()
{
    AutoSteerArm a;
    a.arm(0);
    check(a.evaluate(0.0, 0.0, 15.0, true, false, true, 4999) == R::Waiting,
          "timeout", "still waiting at 4.999 s");
    check(a.evaluate(0.0, 0.0, 15.0, true, false, true, 5000) == R::Expired,
          "timeout", "expires after 5 s without movement");
}

} // namespace

int main()
{
    testArmAndCancel();
    testSpeedThresholdAndEngage();
    testArmWindow();
    testRearmRestartsWindow();
    testSafetyConditions();
    testWaitingThenExpire();

    if (failures) {
        std::printf("\n%d check(s) FAILED\n", failures);
        return 1;
    }
    std::printf("\nall checks passed\n");
    return 0;
}
