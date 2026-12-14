// Unit test for the yield measurement-window boundary policy.
// Plain executable so it runs anywhere the desktop build runs.

#include "yieldwindow.h"

#include <cstdio>

static int g_failures = 0;

static void check(bool ok, const char *what)
{
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) g_failures++;
}

static qint64 cutStart(qint64 cutMs, qint64 periodMs,
                       bool hasPrev, qint64 prevCaptureMs, int prevPulseCount,
                       int pulseCount)
{
    return yieldwindow::cutStartMs(cutMs, periodMs,
                                   hasPrev, prevCaptureMs, prevPulseCount, pulseCount);
}

int main()
{
    std::printf("YieldWindow\n");

    const qint64 period = 2000;

    // First count of the session: nothing to chain to, the window is the
    // nominal period that ends at the cut moment.
    check(cutStart(100000, period, false, 0, -1, 10) == 98000,
          "no previous window: cut - period");

    // Delivery jitter. The counter increments once every ~2 s but the packet
    // reaches the event loop 18 ms late: the grain flowed continuously, so the
    // window must start exactly where the previous one ended.
    check(cutStart(102018, period, true, 100000, 10, 11) == 100000,
          "jitter +18 ms: window starts at the previous capture");

    // Early arrival: the counter still reports one period elapsed.
    check(cutStart(101650, period, true, 100000, 10, 11) == 100000,
          "jitter -350 ms: window starts at the previous capture, no overlap");

    // A stalled event loop (save, redraw) delays the packet by 1.076 s. The
    // counts are consecutive, so this is the same continuous measurement.
    check(cutStart(103076, period, true, 100000, 10, 11) == 100000,
          "stall +1.076 s with consecutive counts: still tiled");

    // Exactly at the tolerance edge.
    check(cutStart(100000 + 3 * period, period, true, 100000, 10, 11) == 100000,
          "gap == 3 periods: still tiled");
    check(cutStart(100000 + 3 * period + 1, period, true, 100000, 10, 11)
              == 100000 + 3 * period + 1 - period,
          "gap > 3 periods: real hole, keep cut - period");

    // Lost count: the sensor advanced more than one period, so the span between
    // the two captures is genuinely unmeasured.
    check(cutStart(106000, period, true, 100000, 10, 12) == 104000,
          "count gap (diff 2): hole kept");
    check(cutStart(130000, period, true, 100000, 10, 25) == 128000,
          "count gap (diff 15, 30 s): hole kept");

    // 16-bit wrap of the flow counter: 65535 -> 0 is one step.
    check(cutStart(102018, period, true, 100000, 65535, 0) == 100000,
          "16-bit counter wrap is one step, not a hole");

    // Out-of-order / duplicated capture stamps can never widen a window
    // backwards into negative length.
    check(cutStart(100000, period, true, 100000, 10, 11) == 98000,
          "zero interval falls back to cut - period");
    check(cutStart(99000, period, true, 100000, 10, 11) == 97000,
          "capture going backwards falls back to cut - period");

    // A zero/unknown period has no nominal window to fall back on.
    check(cutStart(100000, 0, true, 100000, 10, 11) == 100000,
          "period 0: degenerate window at the cut moment");

    // Property: for a run of consecutive counts with jitter, the windows tile
    // the whole span - no holes, no overlaps.
    {
        const qint64 periodMs = 2000;
        const qint64 jitter[] = {2018, 1650, 3076, 2022, 416, 2450, 1888};
        qint64 prevCap = 500000;
        qint64 covered = 0;
        qint64 span = 0;
        bool ok = true;
        for (int i = 0, pc = 100; i < 7; ++i, ++pc) {
            const qint64 cap = prevCap + jitter[i];
            const qint64 start = cutStart(cap, periodMs, true, prevCap, pc, pc + 1);
            ok = ok && start == prevCap;
            covered += cap - start;
            span += cap - prevCap;
            prevCap = cap;
        }
        check(ok, "jittered run: every window starts at the previous capture");
        check(covered == span, "jittered run: windows cover the span exactly");
    }

    if (g_failures == 0)
        std::printf("all yield window checks passed\n");
    else
        std::printf("%d yield window check(s) FAILED\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
