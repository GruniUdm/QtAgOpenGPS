// Unit test for AreaGrid: the worked-area / overlap arithmetic.
// Plain executable so it runs anywhere the desktop build runs.

#include "areagrid.h"

#include <cmath>
#include <cstdio>

static int g_failures = 0;

static void check(bool ok, const char *what)
{
    std::printf("  %s  %s\n", ok ? "ok  " : "FAIL", what);
    if (!ok) g_failures++;
}

static bool near(double a, double b, double tol)
{
    return std::fabs(a - b) <= tol;
}

int main()
{
    std::printf("AreaGrid\n");

    // A single 10 x 10 m quad in one pass: 100 m2 applied, no overlap.
    {
        AreaGrid g;
        g.beginPass();
        g.addQuad(0, 0, 10, 0, 10, 10, 0, 10);
        check(near(g.appliedAreaM2(), 100.0, 2.0), "single 10x10 quad ~= 100 m2");
        check(near(g.uniqueAreaM2(), 100.0, 2.0), "single quad unique ~= 100 m2");
        check(g.overlapAreaM2() < 1e-9, "single quad has no overlap");
        check(g.overlapPercent() < 1e-9, "single quad overlap percent is 0");
    }

    // Repeating the same quad in a new pass is a second drive: unique area
    // stays put, applied doubles and the overlap equals the quad.
    {
        AreaGrid g;
        g.beginPass();
        g.addQuad(0, 0, 10, 0, 10, 10, 0, 10);
        const double first = g.appliedAreaM2();
        g.beginPass();
        g.addQuad(0, 0, 10, 0, 10, 10, 0, 10);
        check(near(g.uniqueAreaM2(), 100.0, 2.0), "second pass: unique area unchanged");
        check(near(g.appliedAreaM2(), first * 2.0, 1.0), "second pass: applied area doubles");
        check(near(g.overlapAreaM2(), 100.0, 2.0), "second pass: overlap ~= one quad");
        check(near(g.overlapPercent(), 50.0, 1.0), "second pass: overlap percent ~= 50");
    }

    // Slices of one strip inside the same pass touch along shared edges only,
    // so they must not register as overlap.
    {
        AreaGrid g;
        g.beginPass();
        for (int i = 0; i < 10; ++i)
            g.addQuad(0, i * 1.0, 10, i * 1.0, 10, (i + 1) * 1.0, 0, (i + 1) * 1.0);
        check(near(g.uniqueAreaM2(), 100.0, 3.0), "strip slices unique ~= 100 m2");
        check(g.overlapAreaM2() < 2.0, "strip slices in one pass: no phantom overlap");
    }

    // Two adjacent quads in separate passes overlap only along the shared edge,
    // which the lattice does not sample twice.
    {
        AreaGrid g;
        g.beginPass();
        g.addQuad(0, 0, 10, 0, 10, 10, 0, 10);
        g.beginPass();
        g.addQuad(10, 0, 20, 0, 20, 10, 10, 10);
        check(near(g.uniqueAreaM2(), 200.0, 4.0), "adjacent quads unique ~= 200 m2");
        check(g.overlapAreaM2() < 2.0, "adjacent quads: no phantom overlap");
    }

    // Degenerate input must be ignored rather than produce NaN or area.
    {
        AreaGrid g;
        g.beginPass();
        g.addQuad(5, 5, 5, 5, 5, 5, 5, 5);
        check(g.appliedAreaM2() == 0.0, "degenerate quad adds nothing");
        check(g.overlapPercent() == 0.0, "empty grid overlap percent is 0");
    }

    // A rotated strip: 4 m wide, 10 m long at 45 degrees, swept as 8 slices.
    // Area is width * length regardless of orientation.
    {
        AreaGrid g;
        g.beginPass();
        const double dx = std::cos(M_PI / 4), dy = std::sin(M_PI / 4);
        const double nx = -dy * 2.0, ny = dx * 2.0;   // half-width 2 m
        for (int i = 0; i < 8; ++i) {
            const double t0 = i * 1.25, t1 = (i + 1) * 1.25;
            g.addQuad(t0 * dx + nx, t0 * dy + ny,
                      t0 * dx - nx, t0 * dy - ny,
                      t1 * dx - nx, t1 * dy - ny,
                      t1 * dx + nx, t1 * dy + ny);
        }
        check(near(g.uniqueAreaM2(), 40.0, 3.0), "rotated 4x10 m strip ~= 40 m2");
        check(g.overlapAreaM2() < 3.0, "rotated strip: slices do not overlap");
    }

    // Clearing must reset every counter.
    {
        AreaGrid g;
        g.beginPass();
        g.addQuad(0, 0, 10, 0, 10, 10, 0, 10);
        g.clear();
        check(g.appliedAreaM2() == 0.0 && g.uniqueAreaM2() == 0.0
              && g.cellCount() == 0, "clear resets the grid");
    }

    std::printf(g_failures == 0 ? "PASSED (0 failures)\n" : "FAILED (%d)\n", g_failures);
    return g_failures == 0 ? 0 : 1;
}
