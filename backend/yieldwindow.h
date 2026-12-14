#ifndef YIELDWINDOW_H
#define YIELDWINDOW_H

#include <QtGlobal>

// Boundary policy for the delay-corrected yield measurement windows.
//
// The flow module reports a counter plus the nominal period it accumulated
// over, but the packet reaches the event loop whenever it reaches it: UDP
// repeats of the same count, thread stalls and lost frames all move the arrival
// time by tens of milliseconds to seconds. The counter itself keeps
// integrating continuously, so consecutive counts describe one continuous
// measurement and their windows must abut, otherwise the unanswered span shows
// up as an empty band on the yield map.
namespace yieldwindow {

// How far past the nominal period a pair of consecutive counts may drift
// before the span is treated as a real hole (lost counts, paused field) and
// left unmeasured.
constexpr qint64 kTileToleranceFactor = 3;

// Start of the measurement window that ends at cutMs.
// - consecutive counts that are close in time: start at the previous window's
//   end, so windows tile with no hole and no overlap;
// - count gap, long data loss, out-of-order stamps or no previous window:
//   fall back to the nominal period (cutMs - periodMs), leaving the lost span
//   unmeasured.
inline qint64 cutStartMs(qint64 cutMs, qint64 periodMs,
                         bool hasPrev, qint64 prevCaptureMs, int prevPulseCount,
                         int pulseCount)
{
    const qint64 nominal = cutMs - periodMs;
    if (!hasPrev || periodMs <= 0)
        return nominal;

    // Wrap-safe distance between the two counts (the module counts in 16 bits).
    int steps = pulseCount - prevPulseCount;
    if (steps < 0)
        steps += 65536;

    const qint64 sincePrev = cutMs - prevCaptureMs;
    const bool consecutive = steps == 1;
    const bool plausible = sincePrev > 0
                        && sincePrev <= kTileToleranceFactor * periodMs;
    if (consecutive && plausible)
        return prevCaptureMs;
    return nominal;
}

} // namespace yieldwindow

#endif // YIELDWINDOW_H
