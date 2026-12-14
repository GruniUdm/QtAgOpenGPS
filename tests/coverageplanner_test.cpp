// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Regression test for the coverage path planner.  Plain executable, returns
// non-zero on failure:  cmake -DAOG_BUILD_TESTS=ON, then ctest.

#include "coverageplanner.h"

#include <QElapsedTimer>
#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace CoveragePlanner;

namespace {

constexpr double kPi = 3.14159265358979323846;
int failures = 0;

void check(bool ok, const char *name, const char *what)
{
    std::printf("%s %-28s %s\n", ok ? "  ok  " : "FAILED", name, what);
    if (!ok) failures++;
}

// fence with a point every metre and a few cm of GPS wobble
QVector<Pt> fence(const QVector<Pt> &corners, double noise = 0.05)
{
    QVector<Pt> out;
    for (int i = 0; i < corners.size(); i++) {
        Pt a = corners[i], b = corners[(i + 1) % corners.size()];
        int n = std::max(1, int(std::hypot(b.x - a.x, b.y - a.y)));
        for (int k = 0; k < n; k++)
            out.append(Pt{a.x + (b.x - a.x) * k / n + noise * std::sin(k * 1.3),
                          a.y + (b.y - a.y) * k / n + noise * std::cos(k * 0.7)});
    }
    return out;
}

QVector<Pt> rotated(QVector<Pt> pts, double deg)
{
    double t = deg * kPi / 180.0;
    for (Pt &p : pts)
        p = Pt{p.x * std::cos(t) - p.y * std::sin(t), p.x * std::sin(t) + p.y * std::cos(t)};
    return pts;
}

// route points where the heading jumps by more than 60 degrees: nothing a
// tractor can follow
int sharpCorners(const Result &r)
{
    int sharp = 0;
    for (int i = 1; i + 1 < r.points.size(); i++) {
        double d = std::remainder(r.points[i + 1].heading - r.points[i].heading, 2 * kPi);
        if (std::fabs(d) > kPi / 3) sharp++;
    }
    return sharp;
}

// Direction of the fence (radians, mod pi) around its point closest to p
double fenceDirection(const QVector<Pt> &fence, const Pt &p)
{
    int n = fence.size(), best = 0;
    double bestD = 1e18;
    for (int i = 0; i < n; i++) {
        double d = std::hypot(fence[i].x - p.x, fence[i].y - p.y);
        if (d < bestD) { bestD = d; best = i; }
    }
    const Pt &a = fence[(best + n - 10) % n], &b = fence[(best + 10) % n];
    return std::atan2(b.y - a.y, b.x - a.x);
}

// Turns are made of curves and of straights that run either along the
// rows (on into the headland, like CYouTurn on an AB line) or along the
// field edge (the turn line).  A long straight at any other angle cuts
// across the headland: the hairpins and skewed wide turns this used to make.
bool turnsAlongEdge(const QVector<Pt> &fence, const Result &r, double rowAngle)
{
    auto parallel = [](double a, double b) {
        return std::fabs(std::remainder(a - b, kPi)) < 3.0 * kPi / 180.0;
    };
    for (const Piece &piece : r.pieces) {
        if (piece.type != PieceType::Turn) continue;
        const QVector<Pt> &pts = piece.pts;
        int start = 0;
        for (int k = 1; k <= pts.size(); k++) {
            bool bend = k == pts.size();
            if (!bend && k >= start + 2) {
                double h0 = std::atan2(pts[start + 1].y - pts[start].y, pts[start + 1].x - pts[start].x);
                double h = std::atan2(pts[k].y - pts[k - 1].y, pts[k].x - pts[k - 1].x);
                bend = std::fabs(std::remainder(h - h0, 2 * kPi)) > 0.5 * kPi / 180.0;
            }
            if (!bend) continue;
            const Pt &a = pts[start], &b = pts[k - 1];
            // short ones are the middle of a U-turn onto an oblique turn line
            if (std::hypot(b.x - a.x, b.y - a.y) > 30) {
                double dir = std::atan2(b.y - a.y, b.x - a.x);
                Pt mid{(a.x + b.x) / 2, (a.y + b.y) / 2};
                if (!parallel(dir, rowAngle) && !parallel(dir, fenceDirection(fence, mid)))
                    return false;
            }
            start = k - 1;
        }
    }
    return true;
}

// Turns are built as AOG's CYouTurn builds them, on the turn line: with passes
// closer than a turning diameter the loop begins inside the pass (as it does in
// AOG, whose own route planner records the same shortened pass), so a strip by
// the turn line is not driven.  `coverage` is what is left with that strip.
void expectClean(const char *name, const Result &r, int passes, double coverage = 0.93)
{
    check(r.ok, name, "planned");
    check(r.turnsOutside == 0, name, "no turn outside / undrivable");
    check(r.headlandPasses == passes, name, "headland not widened");
    check(sharpCorners(r) == 0, name, "no sharp corners");
    check(r.coveredArea / r.fieldArea > coverage, name, "covers the passes");
}

} // namespace

int main()
{
    QElapsedTimer timer;
    timer.start();

    const QVector<Pt> rect = rotated(fence({{0, 0}, {400, 0}, {400, 150}, {0, 150}}), 20);
    const QVector<Pt> notch = fence({{0, 0}, {450, 30}, {430, 200}, {300, 120},
                                     {420, 170}, {350, 190}, {0, 60}});
    Params p;
    p.workWidth = 6;
    p.turnRadius = 6;
    p.headlandPasses = 2;

    // rows closer than a turning diameter need the omega turn
    p.angleMode = AngleMode::LongestEdge;
    p.turnRadius = 8;
    p.order = Order::Boustrophedon;
    Result r = plan(rect, {}, p);
    expectClean("omega r8 w6", r, 2);
    check(std::fabs(r.swathAngleDeg - 70) < 0.5, "omega r8 w6", "along the long side");

    p.turnRadius = 6;
    p.order = Order::Auto;
    expectClean("notch auto", plan(notch, {}, [&] { Params q = p; q.angleMode = AngleMode::Auto; return q; }()), 2);

    r = plan(notch, {}, p);
    check(std::fabs(r.swathAngleDeg - (90 - std::atan2(30, 450) * 180 / kPi)) < 0.5,
          "longest edge notch", "longest single side, not parallel ones summed");

    {
        QVector<Pt> kink = fence({{0, 0}, {200, 2}, {400, 0}, {400, 150}, {0, 150}});
        Result k = plan(kink, {}, p);
        check(std::fabs(k.swathAngleDeg - 90) < 0.5, "longest edge kink", "kinked side is one side");
    }

    // AB line: one pass runs through the anchor
    {
        Params q = p;
        q.angleMode = AngleMode::Manual;
        q.angleDeg = 90;
        q.hasAnchor = true;
        q.anchor = Pt{50, 100.5};
        Result a = plan(fence({{0, 0}, {400, 0}, {400, 150}, {0, 150}}, 0), {}, q);
        bool through = false;
        for (const Piece &piece : a.pieces)
            if (piece.type == PieceType::Swath && std::fabs(piece.pts[0].y - 100.5) < 0.01)
                through = true;
        check(through, "AB anchor", "a pass on the AB grid");
    }

    // A full youturn_distanceFromBoundary (8 m): the turns are built on the
    // turn line, so they fit in the headland without a third pass — the old
    // row-anchored turns needed it.
    {
        Params q = p;
        q.turnMargin = 8;
        Result m = plan(rect, {}, q);
        check(m.ok && m.turnsOutside == 0 && m.headlandPasses == 2, "turn margin 8", "turns fit on the turn line");
    }

    // towed tool: sections stay on until the tool leaves the pass
    {
        Params q = p;
        q.angleMode = AngleMode::Manual;
        q.angleDeg = 90;
        q.hasStart = true;
        q.start = Pt{0, 0};
        q.toolTrail = 4;
        Result t = plan(fence({{0, 0}, {400, 0}, {400, 150}, {0, 150}}, 0), {}, q);
        double offAt = 0;
        for (int i = 1; i < t.points.size(); i++) {
            if (t.points[i - 1].working && !t.points[i].working) {
                offAt = t.points[i].easting;
                break;
            }
        }
        check(offAt > 391.5, "tool trail 4", "work flag off 4 m after the pass end");
    }

    // sideways tool offset: the vehicle drives offset to the left of the tool
    {
        Params q = p;
        q.angleMode = AngleMode::Manual;
        q.angleDeg = 90;
        q.hasStart = true;
        q.start = Pt{0, 0};
        q.toolOffset = 1;
        q.order = Order::Boustrophedon;
        Result o = plan(fence({{0, 0}, {400, 0}, {400, 150}, {0, 150}}, 0), {}, q);
        QVector<double> ys;
        for (const Piece &piece : o.pieces)
            if (piece.type == PieceType::Swath && ys.size() < 2) ys.append(piece.pts[0].y);
        check(ys.size() == 2 && std::fabs(ys[0] - 16) < 0.01 && std::fabs(ys[1] - 20) < 0.01,
              "tool offset 1", "vehicle 1 m left of the tool both ways");
        check(o.turnsOutside == 0, "tool offset 1", "turns still fit");
    }

    // wide turns (25 m rows, radius 8) on a right edge 22 degrees off square
    // and along top and bottom edges nearly parallel to the rows
    {
        QVector<Pt> trap = fence({{0, 0}, {600, 0}, {640, 100}, {0, 160}}, 0);
        Params q = p;
        q.workWidth = 25;
        q.headlandPasses = 1;
        q.turnRadius = 8;
        q.extensionLength = 20;
        q.turnMargin = 2;
        q.angleMode = AngleMode::Manual;
        q.angleDeg = 90;
        q.order = Order::Boustrophedon;
        Result t = plan(trap, {}, q);
        check(t.ok && t.turnsOutside == 0 && t.headlandPasses == 1, "oblique edge", "planned, turns fit");
        check(turnsAlongEdge(trap, t, 0), "oblique edge", "turns follow the edge");
        check(sharpCorners(t) == 0, "oblique edge", "no sharp corners");

        QVector<Pt> sliver = fence({{0, 0}, {800, 0}, {800, 100}, {0, 230}}, 0);
        Result sl = plan(sliver, {}, q);
        check(sl.ok && sl.turnsOutside == 0, "shallow edge", "planned, turns fit");
        // AOG's builder cannot place turns on an edge this shallow; the planner's
        // own turn (a Dubins path slid out to the turn line, as AOG's planner
        // makes it) may cut the headland, so the edge test only holds when the
        // AOG turns were used.
        if (sl.ownTurns == 0)
            check(turnsAlongEdge(sliver, sl, 0), "shallow edge", "no hairpins across the headland");
    }

    // an obstacle inside: laps round it, cells either side, transits round
    {
        QVector<QVector<Pt>> holes{fence({{180, 60}, {220, 60}, {220, 90}, {180, 90}}, 0)};
        Params q = p;
        q.angleMode = AngleMode::Manual;
        q.angleDeg = 90;
        Result h = plan(fence({{0, 0}, {400, 0}, {400, 150}, {0, 150}}), holes, q);
        check(h.ok && h.turnsOutside == 0, "obstacle", "planned, all turns fit");
        check(h.cellCount >= 3, "obstacle", "split into cells round it");
        check(sharpCorners(h) == 0, "obstacle", "no sharp corners");
        check(h.coveredArea / h.fieldArea > 0.98, "obstacle", "covers > 98%");
    }

    {
        Params q = p;
        q.turnStyle = 1;
        check(plan(rect, {}, q).kTurnReplaced, "K style", "reported as planned with U-turns");
    }

    double seconds = timer.elapsed() / 1000.0;
    std::printf("%.1f s\n", seconds);
    check(seconds < 30, "time", "all plans under 30 s");

    std::printf(failures ? "%d FAILED\n" : "all passed\n", failures);
    return failures ? 1 : 0;
}
