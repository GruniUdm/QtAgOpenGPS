// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Coverage path planner, see coverageplanner.h

#include "coverageplanner.h"

#include <clipper2/clipper.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <memory>

namespace CoveragePlanner {

namespace {

using namespace Clipper2Lib;

constexpr double kPi = 3.14159265358979323846;
constexpr double kTwoPi = 2.0 * kPi;
constexpr double kInf = std::numeric_limits<double>::infinity();

constexpr int kPrecision = 2;       // Clipper2 works in cm
constexpr double kArcTolerance = 0.05;
constexpr double kTurnStep = 0.5;   // Dubins sampling distance (m)
constexpr double kPointSpacing = 1.0; // max distance between recorded path points
constexpr double kMinSwath = 0.5;   // swaths shorter than this are dropped

double mod2pi(double a)
{
    a = std::fmod(a, kTwoPi);
    if (a < 0) a += kTwoPi;
    return a;
}

double dist(const Pt &a, const Pt &b)
{
    return std::hypot(a.x - b.x, a.y - b.y);
}

// th is a math angle: from +x (east), counter-clockwise.  AOG headings are
// compass headings (from north, clockwise) and are only used at the edges.
struct Pose {
    double x = 0;
    double y = 0;
    double th = 0;
    Pt pt() const { return Pt{x, y}; }
};

// How far `to` is ahead of `from` along heading `th`, m.
double alongOf(const Pt &from, const Pt &to, double th)
{
    return (to.x - from.x) * std::cos(th) + (to.y - from.y) * std::sin(th);
}

// How far `to` is to the left of `from` along heading `th`, m (right is negative).
double acrossOf(const Pt &from, const Pt &to, double th)
{
    return -(to.x - from.x) * std::sin(th) + (to.y - from.y) * std::cos(th);
}

double polylineLength(const QVector<Pt> &pts)
{
    double len = 0;
    for (int i = 1; i < pts.size(); i++)
        len += dist(pts[i - 1], pts[i]);
    return len;
}

// The polyline moved d to the left of its direction of travel (right for
// negative d), corners mitred.  Used for the small sideways tool offset.
QVector<Pt> shiftLeft(const QVector<Pt> &pts, double d)
{
    int n = pts.size();
    if (std::fabs(d) < 1e-6 || n < 2) return pts;
    auto normal = [&](int i) { // left normal of segment i -> i+1
        double dx = pts[i + 1].x - pts[i].x, dy = pts[i + 1].y - pts[i].y;
        double len = std::hypot(dx, dy);
        return len > 1e-9 ? Pt{-dy / len, dx / len} : Pt{0, 0};
    };
    QVector<Pt> out;
    out.reserve(n);
    Pt prev = normal(0);
    for (int i = 0; i < n; i++) {
        Pt next = i + 1 < n ? normal(i) : prev;
        if (next.x == 0 && next.y == 0) next = prev;
        Pt m{prev.x + next.x, prev.y + next.y};
        double len = std::hypot(m.x, m.y);
        // mitre length 1/cos(half angle), limited for hairpins
        double scale = len > 1e-9 ? std::min(2.0 / len, 4.0) : 1.0;
        if (len <= 1e-9) m = next; else { m.x /= len; m.y /= len; }
        out.append(Pt{pts[i].x + m.x * d * scale, pts[i].y + m.y * d * scale});
        prev = next;
    }
    return out;
}

PathD toPath(const QVector<Pt> &pts)
{
    PathD path;
    path.reserve(pts.size());
    for (const Pt &p : pts)
        path.emplace_back(p.x, p.y);
    return path;
}

QVector<Pt> fromPath(const PathD &path)
{
    QVector<Pt> pts;
    pts.reserve(static_cast<int>(path.size()));
    for (const PointD &p : path)
        pts.append(Pt{p.x, p.y});
    return pts;
}

PathsD offsetRegion(const PathsD &region, double delta, JoinType join)
{
    return InflatePaths(region, delta, join, EndType::Polygon, 4.0,
                        kPrecision, kArcTolerance);
}

// Morphological close with the turning radius, so that concave corners of a
// lap are no tighter than the vehicle can drive.  The close would bridge
// narrow notches, i.e. go outside the field, so the result is clipped back
// to the original region: those corners stay sharp.
PathsD smoothRegion(const PathsD &region, double radius)
{
    if (radius <= 0 || region.empty()) return region;
    PathsD r = offsetRegion(region, radius, JoinType::Round);
    r = offsetRegion(r, -radius, JoinType::Round);
    return Intersect(r, region, FillRule::NonZero, kPrecision);
}

// The field shrunk by inset with every corner drivable at radius.  Shrinking
// keeps the convex corners of the field sharp (round joins only appear on
// the growing side), so they are opened first: shrink by inset + radius,
// grow back by radius.  Capes narrower than that cannot be driven round and
// drop out; the concave corners are then closed by smoothRegion.
PathsD insetRounded(const PathsD &field, double inset, double radius)
{
    if (radius <= 0) return offsetRegion(field, -inset, JoinType::Round);
    PathsD r = offsetRegion(field, -(inset + radius), JoinType::Round);
    r = offsetRegion(r, radius, JoinType::Round);
    return SimplifyPaths(smoothRegion(r, radius), 0.05, true);
}

bool insideRegion(const PathsD &region, const Pt &p)
{
    PointD pt(p.x, p.y);
    int count = 0;
    for (const PathD &path : region) {
        if (PointInPolygon(pt, path) != PointInPolygonResult::IsOutside)
            count++;
    }
    return count % 2 == 1;
}

bool leavesRegion(const PathsD &region, const QVector<Pt> &pts)
{
    for (const Pt &p : pts) {
        if (!insideRegion(region, p)) return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Dubins curves (after Andrew Walker's dubins.c)
// ---------------------------------------------------------------------------

enum class Seg { L, S, R };

struct DubinsPath {
    double len[3] = {0, 0, 0}; // normalised by the radius
    Seg type[3] = {Seg::L, Seg::S, Seg::L};
    double total = kInf;
};

void dubinsCandidate(QVector<DubinsPath> &all, double t, double p, double q,
                     Seg a, Seg b, Seg c)
{
    DubinsPath dp;
    dp.len[0] = t;
    dp.len[1] = p;
    dp.len[2] = q;
    dp.type[0] = a;
    dp.type[1] = b;
    dp.type[2] = c;
    dp.total = t + p + q;
    all.append(dp);
}

// All valid Dubins words from `from` to `to`, shortest first
QVector<DubinsPath> dubinsAll(const Pose &from, const Pose &to, double radius)
{
    QVector<DubinsPath> best;
    double dx = to.x - from.x;
    double dy = to.y - from.y;
    double d = std::hypot(dx, dy) / radius;
    double theta = d > 1e-9 ? mod2pi(std::atan2(dy, dx)) : 0.0;
    double alpha = mod2pi(from.th - theta);
    double beta = mod2pi(to.th - theta);

    double sa = std::sin(alpha), ca = std::cos(alpha);
    double sb = std::sin(beta), cb = std::cos(beta);
    double cab = std::cos(alpha - beta);

    // LSL
    {
        double tmp0 = d + sa - sb;
        double psq = 2 + d * d - 2 * cab + 2 * d * (sa - sb);
        if (psq >= 0) {
            double tmp1 = std::atan2(cb - ca, tmp0);
            dubinsCandidate(best, mod2pi(tmp1 - alpha), std::sqrt(psq),
                            mod2pi(beta - tmp1), Seg::L, Seg::S, Seg::L);
        }
    }
    // RSR
    {
        double tmp0 = d - sa + sb;
        double psq = 2 + d * d - 2 * cab + 2 * d * (sb - sa);
        if (psq >= 0) {
            double tmp1 = std::atan2(ca - cb, tmp0);
            dubinsCandidate(best, mod2pi(alpha - tmp1), std::sqrt(psq),
                            mod2pi(tmp1 - beta), Seg::R, Seg::S, Seg::R);
        }
    }
    // LSR
    {
        double psq = -2 + d * d + 2 * cab + 2 * d * (sa + sb);
        if (psq >= 0) {
            double p = std::sqrt(psq);
            double tmp0 = std::atan2(-ca - cb, d + sa + sb) - std::atan2(-2.0, p);
            dubinsCandidate(best, mod2pi(tmp0 - alpha), p,
                            mod2pi(tmp0 - mod2pi(beta)), Seg::L, Seg::S, Seg::R);
        }
    }
    // RSL
    {
        double psq = -2 + d * d + 2 * cab - 2 * d * (sa + sb);
        if (psq >= 0) {
            double p = std::sqrt(psq);
            double tmp0 = std::atan2(ca + cb, d - sa - sb) - std::atan2(2.0, p);
            dubinsCandidate(best, mod2pi(alpha - tmp0), p,
                            mod2pi(beta - tmp0), Seg::R, Seg::S, Seg::L);
        }
    }
    // RLR
    {
        double tmp0 = (6.0 - d * d + 2 * cab + 2 * d * (sa - sb)) / 8.0;
        if (std::fabs(tmp0) <= 1) {
            double phi = std::atan2(ca - cb, d - sa + sb);
            double p = mod2pi(kTwoPi - std::acos(tmp0));
            double t = mod2pi(alpha - phi + mod2pi(p / 2.0));
            dubinsCandidate(best, t, p, mod2pi(alpha - beta - t + mod2pi(p)),
                            Seg::R, Seg::L, Seg::R);
        }
    }
    // LRL
    {
        double tmp0 = (6.0 - d * d + 2 * cab + 2 * d * (sb - sa)) / 8.0;
        if (std::fabs(tmp0) <= 1) {
            double phi = std::atan2(ca - cb, d + sa - sb);
            double p = mod2pi(kTwoPi - std::acos(tmp0));
            double t = mod2pi(-alpha - phi + p / 2.0);
            dubinsCandidate(best, t, p, mod2pi(mod2pi(beta) - alpha - t + mod2pi(p)),
                            Seg::L, Seg::R, Seg::L);
        }
    }
    std::sort(best.begin(), best.end(), [](const DubinsPath &a, const DubinsPath &b) {
        return a.total < b.total;
    });
    return best;
}

DubinsPath dubinsShortest(const Pose &from, const Pose &to, double radius)
{
    QVector<DubinsPath> all = dubinsAll(from, to, radius);
    return all.isEmpty() ? DubinsPath() : all.first();
}

// Shortest curve - straight - curve path, no RLR/LRL loops
DubinsPath dubinsShortestCSC(const Pose &from, const Pose &to, double radius)
{
    for (const DubinsPath &dp : dubinsAll(from, to, radius))
        if (dp.type[1] == Seg::S) return dp;
    return DubinsPath();
}

Pose advance(const Pose &p, Seg type, double s, double radius)
{
    Pose n = p;
    double dth = s / radius;
    switch (type) {
    case Seg::S:
        n.x += s * std::cos(p.th);
        n.y += s * std::sin(p.th);
        break;
    case Seg::L:
        n.x += radius * (std::sin(p.th + dth) - std::sin(p.th));
        n.y -= radius * (std::cos(p.th + dth) - std::cos(p.th));
        n.th = p.th + dth;
        break;
    case Seg::R:
        n.x -= radius * (std::sin(p.th - dth) - std::sin(p.th));
        n.y += radius * (std::cos(p.th - dth) - std::cos(p.th));
        n.th = p.th - dth;
        break;
    }
    return n;
}

// Sampled Dubins curve from `from` to `to`, both end points included.
QVector<Pt> dubinsPoints(const Pose &from, const Pose &to, double radius,
                         const DubinsPath &dp)
{
    QVector<Pt> pts;
    pts.append(from.pt());
    if (!std::isfinite(dp.total)) {
        pts.append(to.pt());
        return pts;
    }

    Pose cur = from;
    for (int i = 0; i < 3; i++) {
        double segLen = dp.len[i] * radius;
        int steps = static_cast<int>(std::ceil(segLen / kTurnStep));
        if (steps < 1) continue;
        double step = segLen / steps;
        Pose segStart = cur;
        for (int k = 1; k <= steps; k++) {
            Pose p = advance(segStart, dp.type[i], step * k, radius);
            pts.append(p.pt());
        }
        cur = advance(segStart, dp.type[i], segLen, radius);
    }
    // close the tiny numerical gap to the exact goal
    pts.last() = to.pt();
    return pts;
}

// ---------------------------------------------------------------------------
// Closed loops (headland laps and the transit ring)
// ---------------------------------------------------------------------------

struct Loop {
    QVector<Pt> pts;     // not closed, last != first
    QVector<double> arc; // arc[i] = distance from pts[0] to pts[i], arc[n] = length
    double length = 0;

    explicit Loop(const QVector<Pt> &p) : pts(p)
    {
        int n = pts.size();
        arc.resize(n + 1);
        arc[0] = 0;
        for (int i = 1; i <= n; i++)
            arc[i] = arc[i - 1] + dist(pts[i - 1], pts[i % n]);
        length = arc[n];
    }

    double wrap(double s) const
    {
        s = std::fmod(s, length);
        if (s < 0) s += length;
        return s;
    }

    // pose at arc position s, heading along the travel direction dir (+1/-1)
    Pose poseAt(double s, int dir) const
    {
        s = wrap(s);
        int n = pts.size();
        int k = static_cast<int>(std::upper_bound(arc.begin(), arc.end(), s) - arc.begin()) - 1;
        k = std::clamp(k, 0, n - 1);
        const Pt &a = pts[k];
        const Pt &b = pts[(k + 1) % n];
        double segLen = arc[k + 1] - arc[k];
        double t = segLen > 1e-9 ? (s - arc[k]) / segLen : 0;
        Pose p;
        p.x = a.x + (b.x - a.x) * t;
        p.y = a.y + (b.y - a.y) * t;
        p.th = std::atan2(b.y - a.y, b.x - a.x);
        if (dir < 0) p.th += kPi;
        return p;
    }

    // closest point on the loop, returns its arc position
    double nearest(const Pt &p, double *distance) const
    {
        int n = pts.size();
        double best = kInf;
        double bestArc = 0;
        for (int i = 0; i < n; i++) {
            const Pt &a = pts[i];
            const Pt &b = pts[(i + 1) % n];
            double dx = b.x - a.x, dy = b.y - a.y;
            double l2 = dx * dx + dy * dy;
            double t = l2 > 1e-12 ? ((p.x - a.x) * dx + (p.y - a.y) * dy) / l2 : 0;
            t = std::clamp(t, 0.0, 1.0);
            double d = std::hypot(a.x + dx * t - p.x, a.y + dy * t - p.y);
            if (d < best) {
                best = d;
                bestArc = arc[i] + t * (arc[i + 1] - arc[i]);
            }
        }
        if (distance) *distance = best;
        return bestArc;
    }

    // arc position where the ray from p along th first meets the loop, or
    // -1 if it does not
    double rayHit(const Pose &p, double *distance) const
    {
        const double ux = std::cos(p.th), uy = std::sin(p.th);
        int n = pts.size();
        double best = kInf, bestArc = -1;
        for (int i = 0; i < n; i++) {
            const Pt &a = pts[i];
            const Pt &b = pts[(i + 1) % n];
            double ex = b.x - a.x, ey = b.y - a.y;
            double den = ux * ey - uy * ex;
            if (std::fabs(den) < 1e-12) continue;
            double wx = a.x - p.x, wy = a.y - p.y;
            double t = (wx * ey - wy * ex) / den;   // along the ray
            double u = (wx * uy - wy * ux) / den;   // along the edge
            if (t > 1e-6 && u >= 0 && u <= 1 && t < best) {
                best = t;
                bestArc = arc[i] + u * (arc[i + 1] - arc[i]);
            }
        }
        if (distance) *distance = best;
        return bestArc;
    }

    // points from arc s0 travelling len metres in direction dir, both ends included
    QVector<Pt> walk(double s0, double len, int dir) const
    {
        QVector<Pt> out;
        int n = pts.size();
        s0 = wrap(s0);
        out.append(poseAt(s0, dir).pt());
        if (dir > 0) {
            int k = static_cast<int>(std::upper_bound(arc.begin(), arc.end(), s0) - arc.begin());
            for (int i = 0; i < n; i++) {
                int idx = (k + i) % n;
                double d = wrap(arc[idx] - s0);
                if (d < 1e-6 || d >= len) break;
                out.append(pts[idx]);
            }
        } else {
            int k = static_cast<int>(std::lower_bound(arc.begin(), arc.end(), s0) - arc.begin()) - 1;
            for (int i = 0; i < n; i++) {
                int idx = ((k - i) % n + n) % n;
                double d = wrap(s0 - arc[idx]);
                if (d < 1e-6 || d >= len) break;
                out.append(pts[idx]);
            }
        }
        out.append(poseAt(s0 + dir * len, dir).pt());
        return out;
    }
};

QVector<Loop> loopsOf(const PathsD &region)
{
    QVector<Loop> loops;
    for (const PathD &path : region) {
        if (path.size() < 3) continue;
        Loop loop(fromPath(path));
        if (loop.length > 1.0) loops.append(loop);
    }
    return loops;
}

// Fast "inside the turn line": CYouTurn tests every turn point against the
// turn line hundreds of times while it pushes the turn onto it, so the edges
// are bucketed by horizontal band instead of scanning the whole contour.
class TurnArea
{
public:
    explicit TurnArea(const PathsD &paths)
    {
        const RectD b = GetBounds(paths);
        m_n0 = b.top;
        const int n = std::max(1, static_cast<int>(std::ceil((b.bottom - b.top) / kBand)) + 1);
        m_bands.resize(n);
        for (const PathD &path : paths) {
            const int m = static_cast<int>(path.size());
            for (int i = 0; i < m; i++) {
                const PointD &p = path[i];
                const PointD &q = path[(i + 1) % m];
                const int b0 = static_cast<int>(std::floor((std::min(p.y, q.y) - m_n0) / kBand));
                const int b1 = static_cast<int>(std::floor((std::max(p.y, q.y) - m_n0) / kBand));
                for (int k = std::max(0, b0); k <= std::min(n - 1, b1); k++)
                    m_bands[k].append(Edge{p.x, p.y, q.x, q.y});
            }
        }
    }

    bool contains(const Pt &p) const
    {
        const int k = static_cast<int>(std::floor((p.y - m_n0) / kBand));
        if (k < 0 || k >= m_bands.size()) return false;
        bool inside = false;
        for (const Edge &e : m_bands[k]) {
            if ((e.y1 > p.y) == (e.y2 > p.y)) continue;
            if (p.x < e.x1 + (p.y - e.y1) / (e.y2 - e.y1) * (e.x2 - e.x1)) inside = !inside;
        }
        return inside;
    }

private:
    struct Edge { double x1, y1, x2, y2; };
    static constexpr double kBand = 4;
    double m_n0 = 0;
    QVector<QVector<Edge>> m_bands;
};

// ---------------------------------------------------------------------------
// Swaths
// ---------------------------------------------------------------------------

struct Swath {
    int line;
    double v;
    double u0;
    double u1;
};

struct Frame {
    double angle; // swath direction, math angle
    double dx, dy; // swath direction
    double nx, ny; // normal

    explicit Frame(double a) : angle(a), dx(std::cos(a)), dy(std::sin(a)),
                               nx(-std::sin(a)), ny(std::cos(a)) {}

    Pt toWorld(double u, double v) const
    {
        return Pt{u * dx + v * nx, u * dy + v * ny};
    }
};

// Parallel swaths `width` apart clipped to region (even-odd, holes allowed).
// With an anchor, the grid is shifted so that one swath runs through it.
QVector<QVector<Swath>> scanSwaths(const PathsD &region, const Frame &f, double width,
                                   const Pt *anchor = nullptr)
{
    QVector<QVector<Swath>> lines;

    struct Edge { double u0, v0, u1, v1; };
    QVector<Edge> edges;
    double vmin = kInf, vmax = -kInf;
    for (const PathD &path : region) {
        size_t n = path.size();
        if (n < 3) continue;
        for (size_t i = 0; i < n; i++) {
            const PointD &a = path[i];
            const PointD &b = path[(i + 1) % n];
            Edge e;
            e.u0 = a.x * f.dx + a.y * f.dy;
            e.v0 = a.x * f.nx + a.y * f.ny;
            e.u1 = b.x * f.dx + b.y * f.dy;
            e.v1 = b.x * f.nx + b.y * f.ny;
            edges.append(e);
            vmin = std::min(vmin, e.v0);
            vmax = std::max(vmax, e.v0);
        }
    }
    if (edges.isEmpty() || vmax - vmin < 1e-6) return lines;

    QVector<double> vs;
    if (vmax - vmin <= width) {
        vs.append((vmin + vmax) / 2);
    } else {
        double last = vmax - width / 2;
        double first = vmin + width / 2;
        if (anchor) {
            double av = anchor->x * f.nx + anchor->y * f.ny;
            double aligned = av + std::ceil((first - av) / width - 1e-6) * width;
            // the strip before the first aligned swath gets an overlapping
            // pass along the near edge, like the remainder at the far edge
            if (aligned - first > width * 0.1 && aligned <= last + 1e-6)
                vs.append(first);
            first = aligned;
        }
        for (double v = first; v <= last + 1e-6; v += width)
            vs.append(v);
        if (vs.isEmpty()) vs.append(last);
        // the remainder gets one more, overlapping pass along the far edge
        if (last - vs.last() > width * 0.1)
            vs.append(last);
    }

    QVector<double> hits;
    for (int li = 0; li < vs.size(); li++) {
        double v = vs[li];
        hits.clear();
        for (const Edge &e : std::as_const(edges)) {
            if ((e.v0 <= v && v < e.v1) || (e.v1 <= v && v < e.v0))
                hits.append(e.u0 + (v - e.v0) / (e.v1 - e.v0) * (e.u1 - e.u0));
        }
        std::sort(hits.begin(), hits.end());
        QVector<Swath> line;
        for (int i = 0; i + 1 < hits.size(); i += 2) {
            if (hits[i + 1] - hits[i] < kMinSwath) continue;
            line.append(Swath{li, v, hits[i], hits[i + 1]});
        }
        lines.append(line);
    }
    return lines;
}

// Boustrophedon decomposition: chains of swaths on consecutive lines that
// overlap exactly one swath on the line before and after.
QVector<QVector<Swath>> buildCells(const QVector<QVector<Swath>> &lines)
{
    QVector<QVector<Swath>> cells;
    QVector<int> prevCell;           // cell index of each swath on the previous line
    QVector<Swath> prev;

    auto overlaps = [](const Swath &a, const Swath &b) {
        return std::min(a.u1, b.u1) - std::max(a.u0, b.u0) > 0;
    };

    for (const QVector<Swath> &line : lines) {
        QVector<int> curCell(line.size(), -1);
        for (int i = 0; i < line.size(); i++) {
            int match = -1;
            int matches = 0;
            for (int j = 0; j < prev.size(); j++) {
                if (overlaps(line[i], prev[j])) {
                    match = j;
                    matches++;
                }
            }
            if (matches == 1) {
                int back = 0;
                for (const Swath &s : line)
                    if (overlaps(s, prev[match])) back++;
                if (back == 1) curCell[i] = prevCell[match];
            }
            if (curCell[i] < 0) {
                curCell[i] = cells.size();
                cells.append(QVector<Swath>());
            }
            cells[curCell[i]].append(line[i]);
        }
        prev = line;
        prevCell = curCell;
    }
    return cells;
}

int swathTotal(const QVector<QVector<Swath>> &lines)
{
    int n = 0;
    for (const auto &l : lines) n += l.size();
    return n;
}

// Direction of the longest straight side of the fence, as a math angle.
// Consecutive edges that keep their direction are joined into one side, so
// a side that GPS wobble or a slight kink splits into pieces still counts
// as one; parallel sides elsewhere on the fence are not added up.
double longestEdgeAngle(const QVector<Pt> &outer)
{
    constexpr double kTolerance = 3.0 * kPi / 180.0;
    PathD simple = SimplifyPath(toPath(outer), 0.3, true);
    int n = static_cast<int>(simple.size());
    if (n < 2) return 0;

    auto dirOf = [&](int i) {
        const PointD &a = simple[i % n];
        const PointD &b = simple[(i + 1) % n];
        return std::atan2(b.y - a.y, b.x - a.x);
    };
    auto lenOf = [&](int i) {
        const PointD &a = simple[i % n];
        const PointD &b = simple[(i + 1) % n];
        return std::hypot(b.x - a.x, b.y - a.y);
    };
    auto turn = [](double a, double b) { return std::fabs(std::remainder(b - a, kTwoPi)); };

    // start at a real corner so that no side is cut in two at index 0
    int start = 0;
    for (int i = 0; i < n; i++) {
        if (turn(dirOf(i + n - 1), dirOf(i)) > kTolerance) {
            start = i;
            break;
        }
    }

    double best = -1, angle = 0;
    int i = 0;
    while (i < n) {
        double sx = 0, sy = 0, len = 0;
        // weighted mean direction of the side so far
        while (i < n) {
            double d = dirOf(start + i);
            double l = lenOf(start + i);
            if (len > 0 && turn(std::atan2(sy, sx), d) > kTolerance) break;
            sx += l * std::cos(d);
            sy += l * std::sin(d);
            len += l;
            i++;
        }
        if (len > best) {
            best = len;
            angle = std::atan2(sy, sx);
        }
    }
    return angle;
}

double compassToMath(double compassDeg)
{
    return (90.0 - compassDeg) * kPi / 180.0;
}

double mathToCompassDeg(double angle)
{
    double deg = std::fmod(90.0 - angle * 180.0 / kPi, 180.0);
    if (deg < 0) deg += 180.0;
    if (deg >= 179.95) deg = 0;
    return deg;
}

// Skip order visits every skip-th swath first so the turns are skip widths
// wide, then comes back through the ones in between.  skip 2 gives the
// classic 0 2 4 5 3 1 pattern.
QVector<int> swathOrder(int count, int skip)
{
    QVector<int> order;
    order.reserve(count);
    skip = std::max(skip, 1);
    if (skip == 1 || count < 3) {
        for (int i = 0; i < count; i++) order.append(i);
        return order;
    }
    QVector<int> classes{0};
    for (int c = skip - 1; c >= 1; c--) classes.append(c);
    bool forward = true;
    for (int cls : classes) {
        QVector<int> phase;
        for (int i = cls; i < count; i += skip) phase.append(i);
        if (!forward) std::reverse(phase.begin(), phase.end());
        order += phase;
        forward = !forward;
    }
    return order;
}

// ---------------------------------------------------------------------------
// Shortest paths inside the field, for transits the headland ring cannot
// carry (narrow necks split it, obstacles get their own ring).  Shortest
// paths in a polygon only bend at reflex corners, so the visibility graph
// over those stays small.
// ---------------------------------------------------------------------------

double cross(const Pt &o, const Pt &a, const Pt &b)
{
    return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
}

class NavGraph
{
public:
    explicit NavGraph(const PathsD &region) : m_region(region)
    {
        for (const PathD &path : region) {
            size_t n = path.size();
            if (n < 3) continue;
            for (size_t i = 0; i < n; i++) {
                Pt a{path[(i + n - 1) % n].x, path[(i + n - 1) % n].y};
                Pt b{path[i].x, path[i].y};
                Pt c{path[(i + 1) % n].x, path[(i + 1) % n].y};
                m_edges.append({b, c});
                // Clipper keeps the inside on the left of every path, so a
                // right turn is a reflex corner
                if (cross(a, b, c) < 0) m_nodes.append(b);
            }
        }
    }

    // a, the corners to go round, b - or nothing if there is no way through
    QVector<Pt> route(const Pt &a, const Pt &b) const
    {
        if (visible(a, b)) return {a, b};
        buildGraph();

        int n = m_nodes.size();
        QVector<double> best(n, kInf);
        QVector<int> from(n, -1);
        QVector<bool> done(n, false);
        for (int i = 0; i < n; i++)
            if (visible(a, m_nodes[i])) best[i] = dist(a, m_nodes[i]);

        QVector<double> toB(n, kInf);
        for (int i = 0; i < n; i++)
            if (visible(m_nodes[i], b)) toB[i] = dist(m_nodes[i], b);

        double total = kInf;
        int last = -1;
        for (int step = 0; step < n; step++) {
            int u = -1;
            for (int i = 0; i < n; i++)
                if (!done[i] && (u < 0 || best[i] < best[u])) u = i;
            if (u < 0 || !std::isfinite(best[u]) || best[u] >= total) break;
            done[u] = true;
            if (best[u] + toB[u] < total) {
                total = best[u] + toB[u];
                last = u;
            }
            for (const auto &e : m_adj[u]) {
                if (best[u] + e.second < best[e.first]) {
                    best[e.first] = best[u] + e.second;
                    from[e.first] = u;
                }
            }
        }
        if (last < 0) return {};

        QVector<Pt> path{b};
        for (int u = last; u >= 0; u = from[u])
            path.prepend(m_nodes[u]);
        path.prepend(a);
        return path;
    }

private:
    const PathsD &m_region;
    QVector<std::pair<Pt, Pt>> m_edges;
    QVector<Pt> m_nodes;
    // the corner to corner visibility is O(n^2) edge tests, and most plans
    // never need it: built on the first route that is not a straight line
    mutable QVector<QVector<std::pair<int, double>>> m_adj;
    mutable bool m_built = false;

    void buildGraph() const
    {
        if (m_built) return;
        m_built = true;
        int n = m_nodes.size();
        m_adj.resize(n);
        for (int i = 0; i < n; i++) {
            for (int j = i + 1; j < n; j++) {
                if (visible(m_nodes[i], m_nodes[j])) {
                    double d = dist(m_nodes[i], m_nodes[j]);
                    m_adj[i].append({j, d});
                    m_adj[j].append({i, d});
                }
            }
        }
    }

    bool visible(const Pt &a, const Pt &b) const
    {
        const double eps = 1e-6;
        for (const auto &e : m_edges) {
            double d1 = cross(a, b, e.first);
            double d2 = cross(a, b, e.second);
            double d3 = cross(e.first, e.second, a);
            double d4 = cross(e.first, e.second, b);
            if (((d1 > eps && d2 < -eps) || (d1 < -eps && d2 > eps))
                && ((d3 > eps && d4 < -eps) || (d3 < -eps && d4 > eps)))
                return false;
        }
        // a chord between two corners can cross a notch without touching
        // any edge, so also check that it runs inside
        for (double t : {0.25, 0.5, 0.75}) {
            Pt m{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
            if (!insideRegion(m_region, m)) return false;
        }
        return true;
    }
};

// ---------------------------------------------------------------------------
// Route
// ---------------------------------------------------------------------------

// Straight from a to b sampled every half metre, both ends included
QVector<Pt> straightPts(const Pt &a, const Pt &b)
{
    QVector<Pt> pts;
    double len = std::hypot(b.x - a.x, b.y - a.y);
    int steps = std::max(1, int(std::ceil(len / kTurnStep)));
    for (int i = 0; i <= steps; i++) {
        double t = double(i) / steps;
        pts.append(Pt{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t});
    }
    return pts;
}

// Where the vehicle may drive.  Turns between swaths keep the full
// youturn_distanceFromBoundary off the fence; the outer lap runs half a
// working width from it, so laps, the curves onto them and transits only
// keep the edge margin, which is limited by that.
struct Regions {
    PathsD turns;
    PathsD laps;
    // CYouTurn's turn line: the outermost line turns may follow, i.e. the
    // edge of `turns` with its corners rounded to the turning radius
    QVector<Loop> turnLine;
    // the same as a region, for the inside test the turn builder needs
    PathsD turnPaths;
};

class Route
{
public:
    Route(const Params &p, const Regions &regions, const QVector<Loop> &transit,
          const NavGraph &nav, double edgeBand)
        : m_p(p), m_regions(regions), m_transit(transit), m_nav(nav), m_edge(edgeBand)
    {
        if (!regions.turnPaths.empty()) m_turnArea = std::make_unique<TurnArea>(regions.turnPaths);
        m_band = std::make_unique<TurnArea>(regions.turns);
    }

    Result result;

    // where the vehicle is; false until the first piece is laid down, the
    // route then simply begins where that piece begins
    bool hasPose = false;
    Pose pose;

    void driveCells(const QVector<QVector<Swath>> &cells, const Frame &f, int skip);
    void driveLaps(const QVector<QVector<Loop>> &laps, bool outwards);

private:
    const Params &m_p;
    const Regions &m_regions;
    const QVector<Loop> &m_transit;
    const NavGraph &m_nav;
    // how far the passes end from the fence (headland band, or the turn line
    // when there is no headland): a turn must meet the turn line near the end
    // of its pass, not on the far side of a bay
    const double m_edge;
    std::unique_ptr<TurnArea> m_turnArea; // inside CYouTurn's turn line, null without one
    std::unique_ptr<TurnArea> m_band;     // inside the turning band (the field less the turn margin), for cheap tests
    bool m_turning = false; // inside turnTo: check against the turn region

    // One point inside the turning band, cheap: the own turn checks thousands
    // of candidate points.
    bool inBand(const Pt &p) const { return m_band && m_band->contains(p); }

    bool inside(const QVector<Pt> &pts) const
    {
        return !leavesRegion(m_turning ? m_regions.turns : m_regions.laps, pts);
    }
    Pose vehiclePose(const Pose &tool) const;
    QVector<Pt> curve(const Pose &from, const Pose &to, bool *ok, bool noLoops = false) const;
    QVector<Pt> wideTurn(const Pose &from, const Pose &to, bool *ok) const;
    QVector<Pt> omegaTurn(const Pose &from, const Pose &to, bool *ok) const;
    QVector<Pt> edgeTurn(const Pose &from, const Pose &to, bool *ok) const;
    QVector<Pt> ringRoute(const Pose &to, bool *ok) const;
    QVector<Pt> cornerRoute(const Pose &to, bool *ok) const;

    // AOG's AB turns (CYouTurn): built on the turn line, so the turn lies in
    // the headland instead of bulging out of the field.
    int passCrossing(const Pose &pass, Pt *cross, double *arc) const;
    bool inTurnArea(const Pt &p) const;
    QVector<Pt> pushToTurnLine(QVector<Pt> pts, double head, bool deleteSecondHalf) const;
    static QVector<Pt> halfCircle(const Pt &start, double head, bool left, double radius);
    QVector<Pt> aogOmega(double turnOffset, bool left, bool *ok) const;
    QVector<Pt> aogWide(const Pose &to, bool left, bool *ok) const;

    // The planner's own turn, as AOG's own route planner builds it: the
    // shortest Dubins path between the ends of the two passes that stays in the
    // turning band, slid out towards the turn line until it touches it.
    QVector<Pt> ownTurn(const Pose &from, const Pose &to, bool *ok) const;
    bool safeLine(const Pt &a, const Pt &b) const;
    bool canSlide(const QVector<Pt> &path, const Pose &from, const Pose &to, double head, double d) const;

    void addPiece(PieceType type, const QVector<Pt> &pts, bool ok = true);
    void turnTo(const Pose &to);
    void transitTo(const Pose &to);
};

// Where the pivot is when the tool centre is at `tool`: the tool runs
// toolOffset to the right of the vehicle, as in CABLine.
Pose Route::vehiclePose(const Pose &tool) const
{
    Pose p = tool;
    p.x -= m_p.toolOffset * std::sin(tool.th);
    p.y += m_p.toolOffset * std::cos(tool.th);
    return p;
}

// Shortest Dubins curve that stays inside the field; if none of the six does,
// the shortest one with ok = false.  noLoops skips the RLR/LRL paths, which
// look like rings when used to get somewhere; as a U-turn between close rows
// they are the omega turn of CYouTurn.
QVector<Pt> Route::curve(const Pose &from, const Pose &to, bool *ok, bool noLoops) const
{
    const double r = m_p.turnRadius;
    auto isLoop = [](const DubinsPath &dp) {
        return dp.type[1] != Seg::S;
    };
    QVector<Pt> first;
    for (const DubinsPath &dp : dubinsAll(from, to, r)) {
        if (noLoops && isLoop(dp)) continue;
        QVector<Pt> pts = dubinsPoints(from, to, r, dp);
        if (inside(pts)) {
            *ok = true;
            return pts;
        }
        if (first.isEmpty()) first = pts;
    }
    *ok = false;
    if (first.isEmpty()) first = {from.pt(), to.pt()};
    return first;
}

// AOG's wide turn: run straight out past the swath end, a quarter circle
// along the turn line, straight across to the next row, another quarter
// circle back in, then straight into the next swath.  Both arcs are exactly
// one turn radius; the run-ups take up the stagger of the two swath ends.
QVector<Pt> Route::wideTurn(const Pose &from, const Pose &to, bool *ok) const
{
    *ok = false;
    const double r = m_p.turnRadius;
    const double ux = std::cos(from.th), uy = std::sin(from.th);
    const double sx = -uy, sy = ux; // left normal

    const double dx = to.x - from.x, dy = to.y - from.y;
    const double stagger = dx * ux + dy * uy; // goal ahead along our heading
    const double lateral = dx * sx + dy * sy; // goal to the side
    if (std::fabs(lateral) <= 2.0 * r + 0.01) return {};

    const int side = lateral > 0 ? 1 : -1;
    const double straightPart = std::fabs(lateral) - 2.0 * r;
    const double lo = std::max(stagger, 0.0);
    const double eMax = std::clamp(m_p.extensionLength, 0.0, 100.0);

    QVector<double> candidates;
    for (double e = std::max(eMax, lo); e > lo + 0.05; e *= 0.5)
        candidates.append(e);
    candidates.append(lo);

    auto arc = [&](const Pt &center, const Pt &start) {
        QVector<Pt> pts;
        const double r0x = start.x - center.x, r0y = start.y - center.y;
        int steps = std::max(2, int(std::ceil(r * kPi / 2.0 / 0.5)));
        for (int i = 0; i <= steps; i++) {
            double t = side * (kPi / 2.0) * double(i) / steps;
            double c = std::cos(t), s = std::sin(t);
            pts.append(Pt{center.x + r0x * c - r0y * s,
                          center.y + r0x * s + r0y * c});
        }
        return pts;
    };

    for (double eIn : std::as_const(candidates)) {
        const double eOut = eIn - stagger;
        if (eOut < -1e-6) continue;

        Pt f = from.pt(), t = to.pt();
        Pt a{f.x + ux * eIn, f.y + uy * eIn};
        Pt c1{a.x + side * r * sx, a.y + side * r * sy};
        Pt p1{a.x + r * ux + side * r * sx, a.y + r * uy + side * r * sy};
        Pt p2{p1.x + side * sx * straightPart, p1.y + side * sy * straightPart};
        Pt c2{p2.x - r * ux, p2.y - r * uy};
        Pt p3{p2.x - r * ux + side * r * sx, p2.y - r * uy + side * r * sy};

        QVector<Pt> pts = straightPts(f, a);
        pts += arc(c1, a).mid(1);
        pts += straightPts(p1, p2).mid(1);
        pts += arc(c2, p2).mid(1);
        if (eOut > 0.05) pts += straightPts(p3, t).mid(1);
        if (!inside(pts)) continue;
        *ok = true;
        return pts;
    }
    return {};
}

// CYouTurn's turn for rows closer than a turning diameter: the shortest
// Dubins curve, the omega (RLR/LRL) included, with youturn_extensionLength
// of straight in the headland on both sides so the vehicle leaves and
// enters the rows lined up.  The legs are shortened where they do not fit.
QVector<Pt> Route::omegaTurn(const Pose &from, const Pose &to, bool *ok) const
{
    *ok = false;
    const double r = m_p.turnRadius;
    QVector<double> legs;
    for (double e = std::clamp(m_p.extensionLength, 0.0, 100.0); e > 0.25; e *= 0.5)
        legs.append(e);
    legs.append(0);

    QVector<Pt> first;
    for (double e : std::as_const(legs)) {
        Pose a = advance(from, Seg::S, e, r);
        Pose b = advance(to, Seg::S, -e, r);
        bool okCurve;
        QVector<Pt> mid = curve(a, b, &okCurve);
        QVector<Pt> pts = e > 0 ? straightPts(from.pt(), a.pt()) : QVector<Pt>{from.pt()};
        pts += mid.mid(1);
        if (e > 0) pts += straightPts(b.pt(), to.pt()).mid(1);
        if (okCurve && inside(pts)) {
            *ok = true;
            return pts;
        }
        if (first.isEmpty()) first = pts;
    }
    return first;
}

// CYouTurn's wide turn: out of the row, a curve onto the turn line, along
// the turn line - parallel to the field edge, round its corners - to the
// next row and a curve into it.  youturn_extensionLength of straight is kept
// before and after where it fits.  Where the curves join the turn line is
// searched around the points closest to both rows; the shortest route that
// stays inside wins.
QVector<Pt> Route::edgeTurn(const Pose &from, const Pose &to, bool *ok) const
{
    *ok = false;
    const double r = m_p.turnRadius;
    const QVector<Loop> &lines = m_regions.turnLine;

    int lineA = -1, lineB = -1;
    double sA0 = 0, sB0 = 0, dA = kInf, dB = kInf;
    for (int i = 0; i < lines.size(); i++) {
        double d;
        double s = lines[i].nearest(from.pt(), &d);
        if (d < dA) { dA = d; sA0 = s; lineA = i; }
        s = lines[i].nearest(to.pt(), &d);
        if (d < dB) { dB = d; sB0 = s; lineB = i; }
    }
    if (lineA < 0 || lineA != lineB) return {};
    const Loop &line = lines[lineA];

    const double fwd = line.wrap(sB0 - sA0);
    const int dir = fwd <= line.length - fwd ? 1 : -1;
    const double base = std::min(fwd, line.length - fwd);

    QVector<double> legs;
    for (double e = std::clamp(m_p.extensionLength, 0.0, 100.0); e > 0.25; e *= 0.5)
        legs.append(e);
    legs.append(0);

    // Where to join the turn line: round the point closest to this row, so
    // that the turn steps out to the edge at once, and round the point where
    // the row run on straight would meet it - on an edge nearly parallel to
    // the rows that is far out, and running on there is smoother than a
    // sideways step.  The same for leaving towards the next row.  All arc
    // positions are kept relative to sA0 in the direction of travel.
    auto around = [&](double centre) { // from r before to 3 r past centre
        QVector<double> out;
        for (int k = -4; k <= 12; k++)
            out.append(centre + k * r / 4.0);
        return out;
    };
    auto rel = [&](double s) { // signed distance from sA0 along dir, near (-L/2, L/2]
        return std::remainder(dir * (s - sA0), line.length);
    };
    QVector<double> joins = around(0);
    QVector<double> leaves;
    for (double b : around(0)) leaves.append(base - b);
    // A single arc of radius r tangent to both the row run on and the turn
    // line touches the turn line r tan(phi / 2) past where they cross, phi
    // being the angle turned: run straight to there, then one arc, as
    // CYouTurn does.  Without it the curve onto the line takes a short cut
    // at some odd angle.
    auto tangent = [&](double hitArc, double rowTh) {
        double phi = std::fabs(std::remainder(line.poseAt(hitArc, dir).th - rowTh, kTwoPi));
        return phi < 170.0 * kPi / 180.0 ? r * std::tan(phi / 2) : -1;
    };
    double exactJoin = kInf, exactLeave = kInf;
    double hitDist;
    double hit = line.rayHit(from, &hitDist);
    if (hit >= 0 && hitDist < 500) {
        joins += around(rel(hit));
        double t = tangent(hit, from.th);
        if (t >= 0) exactJoin = rel(hit) + t;
    }
    Pose back = to;
    back.th += kPi;
    hit = line.rayHit(back, &hitDist);
    if (hit >= 0 && hitDist < 500) {
        for (double b : around(0)) leaves.append(rel(hit) - b);
        double t = tangent(hit, to.th);
        if (t >= 0) exactLeave = rel(hit) - t;
    }

    // On a rounded corner of the turn line the tangent above is only near:
    // look round it for where the curve really is straight + one arc.
    auto refine = [&](double rel0, bool joining) {
        double best = rel0, bestArc = kInf;
        for (double d = -2 * r; d <= 2 * r + 1e-9; d += 0.25) {
            const Pose q = line.poseAt(sA0 + dir * (rel0 + d), dir);
            DubinsPath dp = joining ? dubinsShortestCSC(from, q, r) : dubinsShortestCSC(q, to, r);
            if (!std::isfinite(dp.total)) continue;
            // the arc next to the row should vanish, and the curve stay
            // short: no loop at the turn line end
            double score = dp.total + 4 * (joining ? dp.len[0] : dp.len[2]);
            if (score < bestArc - 1e-9) {
                bestArc = score;
                best = rel0 + d;
            }
        }
        return best;
    };
    if (std::isfinite(exactJoin)) exactJoin = refine(exactJoin, true);
    if (std::isfinite(exactLeave)) exactLeave = refine(exactLeave, false);

    // CYouTurn's construction first: straight on along the row, one arc
    // onto the turn line, along it, one arc onto the next row, straight in.
    // The rows themselves are the straight legs before and after.  It wins
    // unless the search below finds something much shorter.
    QVector<Pt> classic;
    if (std::isfinite(exactJoin) && std::isfinite(exactLeave)) {
        const double along = exactLeave - exactJoin;
        if (along >= 0 && along <= line.length / 2) {
            const Pose j = line.poseAt(sA0 + dir * exactJoin, dir);
            const Pose l = line.poseAt(sA0 + dir * exactLeave, dir);
            DubinsPath in = dubinsShortestCSC(from, j, r);
            DubinsPath out = dubinsShortestCSC(l, to, r);
            if (std::isfinite(in.total) && std::isfinite(out.total)) {
                QVector<Pt> pts = dubinsPoints(from, j, r, in);
                if (along > 1e-3) pts += line.walk(sA0 + dir * exactJoin, along, dir).mid(1);
                pts += dubinsPoints(l, to, r, out).mid(1);
                if (inside(pts)) classic = pts;
            }
        }
    }
    if (std::isfinite(exactJoin)) joins.append(exactJoin);
    if (std::isfinite(exactLeave)) leaves.append(exactLeave);

    // Every metre the legs fall short of youturn_extensionLength counts a
    // little more than a metre of route: full legs are kept unless they cost
    // a loop or a long detour, as next to a short pass that starts in a
    // corner.
    const double eMax = legs.first();
    // A straight in a curve that runs neither along nor square to the rows,
    // nor along the turn line, cuts across the headland at an odd angle; it
    // counts extra, so a route that keeps to the rows and the edge wins at
    // about the same length.  (Square to the rows is the middle of a U.)
    auto askew = [&](const Pose &start, const DubinsPath &dp, double lineTh) {
        double sign = dp.type[0] == Seg::L ? 1 : -1;
        double th = start.th + sign * dp.len[0];
        double offRow = std::fabs(std::sin(th - from.th));
        double offSquare = std::fabs(std::cos(th - from.th));
        double offLine = std::fabs(std::sin(th - lineTh));
        return 3.0 * dp.len[1] * r * std::min({offRow, offSquare, offLine});
    };
    struct Option { double score, e, join, along; DubinsPath in, out; };
    QVector<Option> options;
    for (double e : std::as_const(legs)) {
        const Pose a0 = advance(from, Seg::S, e, r);
        const Pose b0 = advance(to, Seg::S, -e, r);
        struct Out { double leave; DubinsPath dp; double penalty; };
        QVector<Out> outs;
        for (double l : std::as_const(leaves)) {
            const Pose lp = line.poseAt(sA0 + dir * l, dir);
            DubinsPath out = dubinsShortestCSC(lp, b0, r);
            if (std::isfinite(out.total)) outs.append({l, out, askew(lp, out, lp.th)});
        }
        for (double j : std::as_const(joins)) {
            const double join = sA0 + dir * j;
            const Pose jp = line.poseAt(join, dir);
            DubinsPath in = dubinsShortestCSC(a0, jp, r);
            if (!std::isfinite(in.total)) continue;
            const double inPenalty = askew(a0, in, jp.th);
            for (const Out &o : std::as_const(outs)) {
                const double along = o.leave - j;
                // never the long way round the field
                if (along < 0 || along > line.length / 2) continue;
                double len = (in.total + o.dp.total) * r + along + 2 * e;
                options.append({len + 2.1 * (eMax - e) + inPenalty + o.penalty,
                                e, join, along, in, o.dp});
            }
        }
    }
    std::sort(options.begin(), options.end(), [](const Option &x, const Option &y) {
        return x.score < y.score;
    });

    // the first few best are enough: past them the route only gets worse,
    // and each check walks every point against the field
    int tries = 0;
    for (const Option &o : std::as_const(options)) {
        if (++tries > 24) break;
        const Pose a0 = advance(from, Seg::S, o.e, r);
        const Pose b0 = advance(to, Seg::S, -o.e, r);
        const Pose j = line.poseAt(o.join, dir);
        const Pose l = line.poseAt(o.join + dir * o.along, dir);
        QVector<Pt> pts = o.e > 0 ? straightPts(from.pt(), a0.pt()) : QVector<Pt>{from.pt()};
        pts += dubinsPoints(a0, j, r, o.in).mid(1);
        if (o.along > 1e-3) pts += line.walk(o.join, o.along, dir).mid(1);
        pts += dubinsPoints(l, b0, r, o.out).mid(1);
        if (o.e > 0) pts += straightPts(b0.pt(), to.pt()).mid(1);
        if (inside(pts)) {
            const double len = polylineLength(pts);
            *ok = true;
            if (!classic.isEmpty() && polylineLength(classic) <= 1.15 * len + 10) return classic;
            return pts;
        }
    }
    *ok = !classic.isEmpty();
    return classic;
}

// Along the transit ring (middle of the headland), joining it a little after
// the closest point and leaving it a little before.
QVector<Pt> Route::ringRoute(const Pose &to, bool *ok) const
{
    *ok = false;
    const double r = m_p.turnRadius;

    int ringA = -1, ringB = -1;
    double sA = 0, sB = 0, dA = kInf, dB = kInf;
    for (int i = 0; i < m_transit.size(); i++) {
        double d;
        double s = m_transit[i].nearest(pose.pt(), &d);
        if (d < dA) { dA = d; sA = s; ringA = i; }
        s = m_transit[i].nearest(to.pt(), &d);
        if (d < dB) { dB = d; sB = s; ringB = i; }
    }
    if (ringA < 0 || ringA != ringB) return {};

    const Loop &loop = m_transit[ringA];
    double fwd = loop.wrap(sB - sA);
    double bwd = loop.length - fwd;
    int dir = fwd <= bwd ? 1 : -1;
    double along = std::min(fwd, bwd);

    struct Option { double len, join, leave; };
    QVector<Option> options;
    for (int j = 1; j <= 4; j++) {
        double join = j * r;
        double lenJoin = dubinsShortest(pose, loop.poseAt(sA + dir * join, dir), r).total * r;
        for (int l = 1; l <= 4; l++) {
            double leave = l * r;
            if (along - join - leave <= 0) continue;
            Pose lp = loop.poseAt(sA + dir * (along - leave), dir);
            options.append({lenJoin + dubinsShortest(lp, to, r).total * r - join - leave, join, leave});
        }
    }
    std::sort(options.begin(), options.end(), [](const Option &a, const Option &b) {
        return a.len < b.len;
    });

    QVector<Pt> fallback;
    for (const Option &o : std::as_const(options)) {
        double inner = along - o.join - o.leave;
        bool okJoin, okLeave;
        QVector<Pt> pts = curve(pose, loop.poseAt(sA + dir * o.join, dir), &okJoin);
        pts.append(loop.walk(sA + dir * o.join, inner, dir).mid(1));
        pts.append(curve(loop.poseAt(sA + dir * (o.join + inner), dir), to, &okLeave).mid(1));
        if (okJoin && okLeave && inside(pts)) {
            *ok = true;
            return pts;
        }
        if (fallback.isEmpty()) fallback = pts;
    }
    return fallback;
}

// Straight between the reflex corners of the field that are in the way.
// Curves join it at both ends where they fit; where they do not, the joins
// are straight too, so the route stays in the field but would have to turn
// on the spot: that is not drivable and comes back with ok = false.
QVector<Pt> Route::cornerRoute(const Pose &to, bool *ok) const
{
    *ok = false;
    QVector<Pt> corners = m_nav.route(pose.pt(), to.pt());
    if (corners.size() < 3) return {};

    Pose at;
    at.x = corners[1].x;
    at.y = corners[1].y;
    at.th = std::atan2(corners[2].y - corners[1].y, corners[2].x - corners[1].x);
    bool okJoin, okLeave;
    QVector<Pt> pts = curve(pose, at, &okJoin);
    if (!okJoin) pts = {pose.pt(), at.pt()};
    for (int i = 2; i < corners.size() - 1; i++)
        pts.append(corners[i]);
    int k = corners.size() - 2;
    at.x = corners[k].x;
    at.y = corners[k].y;
    at.th = std::atan2(corners[k].y - corners[k - 1].y, corners[k].x - corners[k - 1].x);
    QVector<Pt> tail = curve(at, to, &okLeave);
    if (!okLeave) tail = {at.pt(), to.pt()};
    pts.append(tail.mid(1));
    *ok = okJoin && okLeave && inside(pts);
    return pts;
}

// ---------------------------------------------------------------------------
// AOG's own turns: CYouTurn::CreateABOmegaTurn and CreateABWideTurn.
//
// The turn is built from where the pass line meets the turn line, not from the
// end of the pass, and it is then pushed up against that line.  The loop lies
// along the headland and bulges into the field, so it fits in the turning band
// and is about 2*pi*R long; built from the pass end instead it would have to
// bulge out towards the fence, miss by a few decimetres and be replaced by a
// long detour.
// ---------------------------------------------------------------------------

// Where the pass line meets the turn line, the nearest crossing: CYouTurn's
// FindABTurnPoint extends the pass and takes the closest hit.  -1 if none.
int Route::passCrossing(const Pose &pass, Pt *cross, double *arc) const
{
    double best = kInf;
    int bestLoop = -1;
    double bestArc = -1;
    for (int i = 0; i < m_regions.turnLine.size(); i++) {
        double d = kInf;
        const double s = m_regions.turnLine[i].rayHit(pass, &d);
        if (s >= 0 && d < best) {
            best = d;
            bestArc = s;
            bestLoop = i;
        }
    }
    // the crossing has to be the end of this pass: a pass in a bay can meet the
    // turn line again on the far side of the field
    if (bestLoop >= 0
        && best > m_edge + m_p.turnMargin + 2.0 * m_p.turnRadius + m_p.workWidth)
        return -1;
    if (bestLoop >= 0) {
        *cross = m_regions.turnLine[bestLoop].poseAt(bestArc, 1).pt();
        if (arc) *arc = bestArc;
    }
    return bestLoop;
}

// Inside the turn line: CYouTurn's IsPointInsideTurnArea() == 0.
bool Route::inTurnArea(const Pt &p) const
{
    return m_turnArea && m_turnArea->contains(p);
}

// CYouTurn::MoveTurnInsideTurnLine.  The turn is generated at the turn line
// and may poke out; slide it back along the pass until every point is inside
// the turn line, then forward in 10 cm steps until it just touches it.  For a
// half circle (deleteSecondHalf) the points past the touch point are dropped.
QVector<Pt> Route::pushToTurnLine(QVector<Pt> pts, double head, bool deleteSecondHalf) const
{
    if (pts.size() < 2 || !m_turnArea) return pts;
    const double ux = std::cos(head), uy = std::sin(head);
    auto outside = [&]() {
        for (const Pt &p : pts)
            if (!inTurnArea(p)) return true;
        return false;
    };
    // back along the pass, as CYouTurn does with 1 m steps.  The turn is as
    // deep as its loops: half a circle is one radius, an omega loop about two
    // and a half, so the limit has to follow the radius, not be a fixed 40 m.
    const int backLimit = static_cast<int>(std::max(100.0, 4.0 * m_p.turnRadius));
    for (int step = 0; outside(); step++) {
        if (step > backLimit) return {};   // will not fit however far it is pushed
        for (Pt &p : pts) {
            p.x -= ux;
            p.y -= uy;
        }
    }
    // forward until a point reaches the turn line
    int touch = -1;
    for (int step = 0; step < 1000 && touch < 0; step++) {
        for (Pt &p : pts) {
            p.x += 0.1 * ux;
            p.y += 0.1 * uy;
        }
        for (int i = 0; i < pts.size(); i++)
            if (!inTurnArea(pts[i])) {
                touch = i;
                break;
            }
    }
    if (deleteSecondHalf) {
        if (touch <= 0) return {};
        pts.resize(touch);
    }
    return pts;
}

// Half a circle of the turning radius from `start` heading `head`, as CYouTurn
// builds it point by point (pointSpacing = R / 10).
QVector<Pt> Route::halfCircle(const Pt &start, double head, bool left, double radius)
{
    QVector<Pt> pts;
    const double step = std::max(0.1, radius / 10.0);
    double h = head;
    Pt p = start;
    pts.append(p);
    while (std::fabs(std::remainder(h - head, kTwoPi)) < kPi && pts.size() < 10000) {
        p.x += step * std::cos(h);
        p.y += step * std::sin(h);
        h += (step / radius) * (left ? 1.0 : -1.0);
        pts.append(p);
    }
    return pts;
}

// CYouTurn::CreateABOmegaTurn: passes closer than a turning diameter.  From the
// point where the pass meets the turn line, a Dubins loop to the next pass's
// point on that line with the heading reversed, then pushed onto the line.
// The loop begins and ends on the pass lines; the pass it leaves and the one it
// enters are trimmed to it by turnTo.
QVector<Pt> Route::aogOmega(double turnOffset, bool left, bool *ok) const
{
    *ok = false;
    if (!m_turnArea || turnOffset < 1e-6) return {};
    const double r = m_p.turnRadius;
    const double h = pose.th;

    Pt cross;
    if (passCrossing(pose, &cross, nullptr) < 0) return {};

    Pose start;
    start.x = cross.x;
    start.y = cross.y;
    start.th = h;
    Pose goal = start;
    const double side = left ? 1.0 : -1.0;
    goal.x += side * turnOffset * -std::sin(h);   // left normal of the pass
    goal.y += side * turnOffset * std::cos(h);
    goal.th = h + kPi;

    // the shortest loop that fits, else the shortest one pushed onto the line
    QVector<Pt> turn;
    QVector<Pt> shortest;
    for (const DubinsPath &dp : dubinsAll(start, goal, r)) {
        QVector<Pt> cand = dubinsPoints(start, goal, r, dp);
        if (shortest.isEmpty()) shortest = cand;
        bool all = cand.size() > 1;
        for (const Pt &p : cand)
            if (!inTurnArea(p)) { all = false; break; }
        if (all) { turn = cand; break; }
    }
    if (turn.isEmpty()) turn = pushToTurnLine(shortest, h, false);
    if (turn.size() < 2) return {};
    *ok = true;
    return turn;
}

// CYouTurn::CreateABWideTurn: passes further apart than a turning diameter.
// Out of the pass, half a circle onto the turn line, along the line, half a
// circle into the next pass.  Both half circles are pushed onto the line.
QVector<Pt> Route::aogWide(const Pose &to, bool left, bool *ok) const
{
    *ok = false;
    if (!m_turnArea) return {};
    const double r = m_p.turnRadius;
    const double h = pose.th;

    Pt crossIn;
    if (passCrossing(pose, &crossIn, nullptr) < 0) return {};
    Pose next;
    next.x = to.x;
    next.y = to.y;
    next.th = h + kPi;
    Pt crossOut;
    if (passCrossing(next, &crossOut, nullptr) < 0) return {};

    QVector<Pt> semiIn = pushToTurnLine(halfCircle(crossIn, h, left, r), h, true);
    if (semiIn.size() < 3) return {};
    QVector<Pt> semiOut = pushToTurnLine(halfCircle(crossOut, h, !left, r), h, true);
    if (semiOut.size() < 3) return {};

    // along the turn line between the two half circles, the short way round
    const Loop *line = nullptr;
    double bestIn = kInf, bestOut = kInf;
    double sIn = 0, sOut = 0;
    for (const Loop &loop : m_regions.turnLine) {
        double dIn, dOut;
        const double a = loop.nearest(semiIn.last(), &dIn);
        const double b = loop.nearest(semiOut.last(), &dOut);
        if (dIn < bestIn && dOut < bestOut) {
            bestIn = dIn;
            bestOut = dOut;
            sIn = a;
            sOut = b;
            line = &loop;
        }
    }
    if (!line) return {};
    const double fwd = line->wrap(sOut - sIn);
    const double along = std::min(fwd, line->length - fwd);
    const int dir = fwd <= line->length - fwd ? 1 : -1;
    if (along > line->length / 2) return {};

    QVector<Pt> out = semiIn;
    out += line->walk(sIn, along, dir).mid(1);
    std::reverse(semiOut.begin(), semiOut.end());
    out += semiOut;
    *ok = true;
    return out;
}

// ---------------------------------------------------------------------------
// The planner's own turn, copied from AOG's own route planner (FieldRoutePlanner
// OwnTurn / SlideToTurnLine): when the AOG turn builder cannot place a turn, the
// shortest Dubins path between the ends of the two passes that stays in the
// turning band is taken, and then slid out along the pass in 25 cm steps until
// it touches the turn line.  Both ends may be shifted along their passes (back
// into the pass too), that is how a turn by a corner or a fence is made to fit.
// ---------------------------------------------------------------------------

// Straight line a -> b inside the turning band, sampled every metre.
bool Route::safeLine(const Pt &a, const Pt &b) const
{
    const double len = dist(a, b);
    const int n = std::max(1, static_cast<int>(std::ceil(len)));
    for (int i = 0; i <= n; i++) {
        const double t = n > 0 ? static_cast<double>(i) / n : 0;
        const Pt p{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
        if (!inBand(p)) return false;
    }
    return true;
}

// The whole path moved `d` along `head` stays in the band, and the straights
// from the pass end to it and from it to the next pass start do too.
bool Route::canSlide(const QVector<Pt> &path, const Pose &from, const Pose &to, double head, double d) const
{
    const double ux = std::cos(head), uy = std::sin(head);
    auto moved = [&](const Pt &p) { return Pt{p.x + ux * d, p.y + uy * d}; };
    if (!safeLine(from.pt(), moved(path.first()))) return false;
    if (!safeLine(moved(path.last()), to.pt())) return false;
    for (const Pt &p : path)
        if (!inBand(moved(p))) return false;
    return true;
}

// The turn is driven from where the vehicle is: points behind the end of the
// pass (a turn shifted back into the pass, as AOG's own planner may build) are
// skipped, as AOG's planner does when it drives the turn from the axis.  Without
// this the route would go out and straight back — a needle, not a turn.
static QVector<Pt> skipBehind(const QVector<Pt> &pts, const Pose &from)
{
    int i = 0;
    while (i + 2 < pts.size() && alongOf(from.pt(), pts[i], from.th) < -0.5) i++;
    return pts.mid(i);
}

QVector<Pt> Route::ownTurn(const Pose &from, const Pose &to, bool *ok) const
{
    *ok = false;
    const double r = m_p.turnRadius;
    // shifts of the start and the end along their passes: forwards as they are,
    // backwards (into the pass) four times as expensive
    static const double shifts[] = {0, 2, 5, 10, 15, 20, 30, -3, -6, -10, -15};
    auto penalty = [](double d) { return d >= 0 ? d : -4.0 * d; };
    const double h1 = from.th, h2 = to.th;

    double bestCost = kInf;
    QVector<Pt> best;
    for (double d1 : shifts) {
        for (double d2 : shifts) {
            const double extra = penalty(d1) + penalty(d2);
            if (extra >= bestCost) continue;
            Pose s = from, e = to;
            s.x += std::cos(h1) * d1;
            s.y += std::sin(h1) * d1;
            e.x += std::cos(h2) * -d2;
            e.y += std::sin(h2) * -d2;
            if (!safeLine(from.pt(), s.pt()) || !safeLine(e.pt(), to.pt())) continue;
            for (const DubinsPath &dp : dubinsAll(s, e, r)) {
                QVector<Pt> path = dubinsPoints(s, e, r, dp);
                if (path.size() < 2) continue;
                bool all = true;
                for (int i = 0; i < path.size() && all; i++)
                    if (!inBand(path[i])) all = false;
                if (!all) continue;
                const double cost = extra + polylineLength(path);
                if (cost >= bestCost) continue;
                bestCost = cost;
                best = path;
                if (d1 > 0) best.prepend(from.pt());
                if (d2 > 0) best.append(to.pt());
                break;   // words come shortest first: the first that fits wins
            }
        }
    }
    if (best.size() < 2) return {};

    // slide it out onto the turn line: 25 cm steps, at most two radii
    double slide = 0;
    for (double d = 0.25; d <= 2.0 * r + 1e-9; d += 0.25) {
        if (!canSlide(best, from, to, h1, d)) break;
        slide = d;
    }
    if (slide > 0)
        for (Pt &p : best) {
            p.x += std::cos(h1) * slide;
            p.y += std::sin(h1) * slide;
        }

    QVector<Pt> out;
    // a straight from the end of the pass, if the turn now starts beyond it
    if (alongOf(from.pt(), best.first(), h1) > 0.01) out.append(from.pt());
    out += best;
    // and on to the start of the next pass, if the turn ends short of it
    if (alongOf(to.pt(), best.last(), h1) > 0.01) out.append(to.pt());
    *ok = true;
    return out;
}

void Route::addPiece(PieceType type, const QVector<Pt> &pts, bool ok)
{
    if (pts.size() < 2) return;
    Piece piece;
    piece.type = type;
    piece.pts = pts;
    double len = polylineLength(pts);
    if (type == PieceType::Swath || type == PieceType::Lap)
        result.workLength += len;
    else
        result.turnLength += len;
    if (!ok) result.turnsOutside++;
    result.pieces.append(piece);
}

void Route::turnTo(const Pose &to)
{
    m_turning = true;
    bool ok = false;
    QVector<Pt> pts;
    const Pose from = pose;
    const double head = from.th;
    // lateral distance from the line we are on to the next swath; with a
    // tool offset it already holds the 2 * offset CYouTurn adds
    const double lateral = -(to.pt().x - from.pt().x) * std::sin(head)
                           + (to.pt().y - from.pt().y) * std::cos(head);
    // CYouTurn: wide when the row offset exceeds a turning diameter, omega
    // otherwise.  The K turn needs reversing, which a recorded path cannot do,
    // so it is planned as a U turn (Result::kTurnReplaced).
    const bool wide = std::fabs(lateral) > 2.0 * m_p.turnRadius;

    // AOG's turn first: it is built on the turn line and pushed up against it,
    // so it stays in the turning band instead of bulging out of the field.
    if (m_turnArea)
        pts = wide ? aogWide(to, lateral > 0, &ok)
                   : aogOmega(std::fabs(lateral), lateral > 0, &ok);

    // AOG's turn has to sit exactly on the pass lines, and it may eat into the
    // passes no further than AOG's planner allows (three radii back, four
    // forward); otherwise it is the planner's own turn, as AOG's planner does.
    if (ok) {
        const double back = alongOf(from.pt(), pts.first(), head);
        const double ahead = alongOf(to.pt(), pts.last(), head + kPi);
        const bool onLine = std::fabs(acrossOf(from.pt(), pts.first(), head)) < 0.5
                            && std::fabs(acrossOf(to.pt(), pts.last(), head + kPi)) < 0.5;
        const bool canTrim = !result.pieces.isEmpty() && result.pieces.last().type == PieceType::Swath;
        if (!onLine || back < -3.0 * m_p.turnRadius || ahead > 4.0 * m_p.turnRadius
            || (back < -0.3 && !canTrim))
            ok = false;
    }

    if (!ok) {
        // AOG's builder cannot place the turn here (a corner, a gap, a pass by
        // the fence): the planner's own turn, as AOG's own route planner builds
        // it, counted as AOG's planner counts its own turns.
        result.ownTurns++;
        pts = ownTurn(from, to, &ok);
        if (ok) pts = skipBehind(pts, from);
        if (!ok) {
            // nothing fits: go round the field corner
            bool okCorners;
            QVector<Pt> around = cornerRoute(to, &okCorners);
            if (okCorners) {
                pts = around;
                ok = true;
            }
        }
    }

    if (!ok || pts.size() < 2) {
        pose = to;
        addPiece(PieceType::Turn, pts, false);
        result.turnCount++;
        m_turning = false;
        return;
    }

    // The turn eats into the pass it leaves and into the one it enters: the
    // pass ends where the turn begins and the next one begins where the turn
    // ends.  A bridge back to the pass start would be a needle in the route —
    // the tractor would drive out and straight back — so the next pass starts
    // where the turn ended instead.
    double back = alongOf(from.pt(), pts.first(), head);
    const bool canTrim = !result.pieces.isEmpty() && result.pieces.last().type == PieceType::Swath;
    if (back < 0 && back > -0.6) {
        // the turn starts a few centimetres behind the pass end: start it there
        pts[0] = from.pt();
        back = 0;
    }
    if (back < -0.3 && canTrim) {
        QVector<Pt> &swath = result.pieces.last().pts;
        const Pt end = swath.last();
        swath.last() = Pt{end.x + std::cos(head) * back, end.y + std::sin(head) * back};
        result.workLength += back;   // back is negative
        result.eatenLength += -back;
        pts[0] = swath.last();
    } else if (back > 0.3) {
        QVector<Pt> lead = straightPts(from.pt(), pts.first());
        lead += pts.mid(1);
        pts = lead;
    }
    const double ahead = alongOf(to.pt(), pts.last(), head + kPi);
    if (ahead >= -0.3) {
        result.eatenLength += std::max(0.0, ahead);
        pose = Pose{pts.last().x, pts.last().y, head + kPi};
    } else {
        pts += straightPts(pts.last(), to.pt()).mid(1);
        pose = to;
    }

    addPiece(PieceType::Turn, pts, true);
    result.turnCount++;
    m_turning = false;
}

void Route::transitTo(const Pose &to)
{
    bool okDirect, okRing, okCorners = false;
    QVector<Pt> direct = curve(pose, to, &okDirect, true);
    if (!okDirect) direct = curve(pose, to, &okDirect);
    QVector<Pt> ring = ringRoute(to, &okRing);
    QVector<Pt> corners;
    if (!okDirect) corners = cornerRoute(to, &okCorners);

    // Cutting across is fine as long as it stays in the field; a modest
    // detour along the headland is preferred anyway.
    if (okRing && (!okDirect || polylineLength(ring) <= 1.5 * polylineLength(direct)))
        addPiece(PieceType::Transit, ring);
    else if (okDirect)
        addPiece(PieceType::Transit, direct);
    else if (okCorners)
        addPiece(PieceType::Transit, corners);
    else
        addPiece(PieceType::Transit, corners.isEmpty() ? direct : corners, false);
    pose = to;
}

void Route::driveCells(const QVector<QVector<Swath>> &cells, const Frame &f, int skip)
{
    QVector<bool> done(cells.size(), false);
    int remaining = cells.size();

    auto entryOf = [&](const QVector<Swath> &cell, bool reversed, bool positive) {
        QVector<int> order = swathOrder(cell.size(), skip);
        const Swath &s = cell[order[reversed ? order.size() - 1 : 0]];
        return positive ? f.toWorld(s.u0, s.v) : f.toWorld(s.u1, s.v);
    };

    while (remaining > 0) {
        // nearest cell entry to where we are, or to the chosen start point
        bool haveRef = hasPose || m_p.hasStart;
        Pt ref = hasPose ? pose.pt() : m_p.start;
        int bestCell = -1;
        bool bestRev = false, bestPos = true;
        double bestCost = kInf;
        for (int c = 0; c < cells.size(); c++) {
            if (done[c]) continue;
            if (!haveRef) { bestCell = c; break; }
            for (int variant = 0; variant < 4; variant++) {
                bool rev = variant & 1;
                bool pos = variant & 2;
                double cost = dist(ref, entryOf(cells[c], rev, pos));
                if (cost < bestCost) {
                    bestCost = cost;
                    bestCell = c;
                    bestRev = rev;
                    bestPos = pos;
                }
            }
        }

        const QVector<Swath> &cell = cells[bestCell];
        QVector<int> order = swathOrder(cell.size(), skip);
        if (bestRev) std::reverse(order.begin(), order.end());

        for (int k = 0; k < order.size(); k++) {
            const Swath &s = cell[order[k]];
            bool positive = (k % 2 == 0) == bestPos;
            Pose start, end;
            Pt a = f.toWorld(positive ? s.u0 : s.u1, s.v);
            Pt b = f.toWorld(positive ? s.u1 : s.u0, s.v);
            start.x = a.x; start.y = a.y;
            end.x = b.x; end.y = b.y;
            start.th = end.th = positive ? f.angle : f.angle + kPi;
            start = vehiclePose(start);
            end = vehiclePose(end);
            a = start.pt();
            b = end.pt();

            if (hasPose) {
                if (k == 0) transitTo(start);
                else turnTo(start);
                // a turn can eat into the pass: it begins where the turn ends
                a = pose.pt();
            }
            addPiece(PieceType::Swath, {a, b});
            result.swathCount++;
            pose = end;
            hasPose = true;
        }

        done[bestCell] = true;
        remaining--;
    }
}

void Route::driveLaps(const QVector<QVector<Loop>> &laps, bool outwards)
{
    const double r = m_p.turnRadius;
    for (int n = 0; n < laps.size(); n++) {
        const QVector<Loop> &rings = laps[outwards ? laps.size() - 1 - n : n];
        QVector<bool> done(rings.size(), false);
        for (int left = rings.size(); left > 0; left--) {
            bool haveRef = hasPose || m_p.hasStart;
            Pt ref = hasPose ? pose.pt() : m_p.start;
            int best = -1;
            double bestDist = kInf, bestArc = 0;
            for (int i = 0; i < rings.size(); i++) {
                if (done[i]) continue;
                if (!haveRef) { best = i; break; }
                double d;
                double s = rings[i].nearest(ref, &d);
                if (d < bestDist) { bestDist = d; bestArc = s; best = i; }
            }
            done[best] = true;
            const Loop &loop = rings[best];

            int dir = 1;
            double s0 = haveRef ? bestArc : 0;
            if (hasPose) {
                Pose along = loop.poseAt(bestArc, 1);
                if (std::cos(along.th - pose.th) < 0) dir = -1;
                // enter where the connecting curve is shortest and inside
                QVector<std::pair<double, double>> entries; // length, arc
                for (int k = 0; k <= 16; k++) {
                    double s = bestArc + dir * k * r / 2;
                    entries.append({dubinsShortest(pose, vehiclePose(loop.poseAt(s, dir)), r).total, s});
                }
                std::sort(entries.begin(), entries.end());
                s0 = entries.first().second;
                bool entered = false;
                for (const auto &e : std::as_const(entries)) {
                    bool ok;
                    QVector<Pt> pts = curve(pose, vehiclePose(loop.poseAt(e.second, dir)), &ok);
                    if (ok) {
                        s0 = e.second;
                        addPiece(PieceType::Transit, pts);
                        entered = true;
                        break;
                    }
                }
                if (!entered) transitTo(vehiclePose(loop.poseAt(s0, dir)));
            }
            addPiece(PieceType::Lap, shiftLeft(loop.walk(s0, loop.length, dir), m_p.toolOffset));
            result.lapCount++;
            pose = vehiclePose(loop.poseAt(s0, dir));
            hasPose = true;
        }
    }
}

void finishPoints(Result &result, const Params &p)
{
    result.points.clear();
    QVector<Pt> pts;
    QVector<int> owner; // piece index of the segment starting at each point

    for (int i = 0; i < result.pieces.size(); i++) {
        const QVector<Pt> &src = result.pieces[i].pts;
        for (int k = 0; k < src.size(); k++) {
            if (!pts.isEmpty() && dist(pts.last(), src[k]) < 1e-3) {
                owner.last() = i;
                continue;
            }
            if (!pts.isEmpty()) {
                double gap = dist(pts.last(), src[k]);
                int extra = static_cast<int>(std::ceil(gap / kPointSpacing)) - 1;
                Pt from = pts.last();
                for (int e = 1; e <= extra; e++) {
                    double t = static_cast<double>(e) / (extra + 1);
                    pts.append(Pt{from.x + (src[k].x - from.x) * t,
                                  from.y + (src[k].y - from.y) * t});
                    owner.append(owner.last());
                }
            }
            pts.append(src[k]);
            owner.append(i);
        }
    }

    auto isWork = [&](int i) {
        PieceType type = result.pieces[owner[i]].type;
        return type == PieceType::Swath || type == PieceType::Lap;
    };

    // The working flag switches section control, which acts where the tool
    // is: toolTrail behind the pivot along the route.  So each point gets
    // the flag of the point toolTrail metres back, and a towed tool is still
    // switched on until it reaches the end of the pass.
    QVector<double> along(pts.size(), 0);
    for (int i = 1; i < pts.size(); i++)
        along[i] = along[i - 1] + dist(pts[i - 1], pts[i]);
    const double trail = std::clamp(p.toolTrail, -50.0, 50.0);

    result.points.reserve(pts.size());
    double heading = 0;
    for (int i = 0; i < pts.size(); i++) {
        if (i + 1 < pts.size())
            heading = mod2pi(std::atan2(pts[i + 1].x - pts[i].x, pts[i + 1].y - pts[i].y));
        int toolAt = static_cast<int>(std::upper_bound(along.begin(), along.end(),
                                                       along[i] - trail) - along.begin()) - 1;
        toolAt = std::clamp(toolAt, 0, static_cast<int>(pts.size()) - 1);
        bool working = isWork(toolAt);
        result.points.append(PathPoint{pts[i].x, pts[i].y, heading,
                                       isWork(i) ? p.workSpeed : p.turnSpeed, working});
    }
}

double chooseAngle(const Params &p, const QVector<Pt> &outer, const PathsD &mainland)
{
    switch (p.angleMode) {
    case AngleMode::Manual:
    case AngleMode::Track:
        return compassToMath(p.angleDeg);
    case AngleMode::LongestEdge:
        return longestEdgeAngle(outer);
    case AngleMode::Auto:
        break;
    }

    // Fewest turns: every pass but the first is reached by a turn or, from
    // the next cell, by a transit, so fewer passes means fewer turns; of
    // those, fewer cells means fewer long transits.  Ties go to the
    // direction closest to the longest side, so the result does not drift
    // with the scan order.  Whole degrees first, then tenths round the best.
    const double edge = longestEdgeAngle(outer);
    struct Cost {
        int swaths = std::numeric_limits<int>::max();
        int cells = std::numeric_limits<int>::max();
        double offEdge = kInf;
        bool operator<(const Cost &o) const
        {
            if (swaths != o.swaths) return swaths < o.swaths;
            if (cells != o.cells) return cells < o.cells;
            return offEdge < o.offEdge - 1e-9;
        }
    };
    auto costOf = [&](double compassDeg) {
        Cost c;
        double a = compassToMath(compassDeg);
        QVector<QVector<Swath>> lines = scanSwaths(mainland, Frame(a), p.workWidth);
        int swaths = swathTotal(lines);
        if (swaths == 0) return c;
        c.swaths = swaths;
        c.cells = buildCells(lines).size();
        c.offEdge = std::fabs(std::remainder(a - edge, kPi));
        return c;
    };

    double bestDeg = 0;
    Cost best;
    for (int deg = 0; deg < 180; deg++) {
        Cost c = costOf(deg);
        if (c < best) {
            best = c;
            bestDeg = deg;
        }
    }
    const double whole = bestDeg;
    for (int k = -9; k <= 9; k++) {
        if (k == 0) continue;
        double deg = whole + k * 0.1;
        Cost c = costOf(deg);
        if (c < best) {
            best = c;
            bestDeg = deg;
        }
    }
    double angle = compassToMath(bestDeg);
    return angle;
}

// Working area left uncovered by the swath and lap bands, in m^2.  Ends are
// square (section control starts and stops at the piece ends), which is the
// conservative case.
double uncoveredArea(const PathsD &field, const QVector<Piece> &pieces, double width,
                     double toolOffset)
{
    PathsD paths;
    for (const Piece &piece : pieces) {
        if (piece.type != PieceType::Swath && piece.type != PieceType::Lap) continue;
        if (piece.pts.size() < 2) continue;
        // pieces are where the vehicle drives, the tool is toolOffset right
        paths.push_back(toPath(shiftLeft(piece.pts, -toolOffset)));
    }
    if (paths.empty()) return std::fabs(Area(field));

    PathsD bands = InflatePaths(paths, width / 2.0, JoinType::Miter, EndType::Butt,
                                4.0, kPrecision, kArcTolerance);
    PathsD gap = Difference(field, bands, FillRule::NonZero, kPrecision);
    return std::fabs(Area(gap));
}

// One plan with a fixed number of headland passes.  regions is the field
// shrunk by the edge margin: everything driven must stay in it.
Result planWithPasses(const QVector<Pt> &outer, const PathsD &field,
                      const Regions &regions, const Params &p, int passes,
                      double angle, bool fixedAngle)
{
    Result result;
    const double w = p.workWidth;

    // a lap ring inset from the fence, corners drivable if asked for, with
    // the cm zig-zags of a recorded fence taken out
    auto lapRing = [&](double inset) {
        if (p.smoothLaps) return insetRounded(field, inset, p.turnRadius);
        return SimplifyPaths(offsetRegion(field, -inset, JoinType::Round), 0.05, true);
    };

    // headland laps, outermost first
    QVector<QVector<Loop>> laps;
    if (p.headlandMode != HeadlandMode::None) {
        for (int i = 0; i < passes; i++) {
            PathsD ring = lapRing((i + 0.5) * w);
            QVector<Loop> loops = loopsOf(ring);
            if (loops.isEmpty()) break;
            laps.append(loops);
        }
    }

    // area left for the swaths.  With no headland of its own the passes still
    // have to end on the turn line: that is where AOG's turns begin, and a pass
    // running past it to the fence has nothing to turn from.
    const double edge = passes > 0 ? passes * w : p.turnMargin + 0.5;
    PathsD mainland = offsetRegion(field, -edge, JoinType::Miter);
    mainland = SimplifyPaths(mainland, 0.05, true);
    for (const PathD &path : mainland)
        result.mainland.append(fromPath(path));

    // transits go round the middle of the headland, but no closer to the
    // fence than turns may come
    const double turnMargin = std::clamp(p.turnMargin, 0.0, 10.0);
    PathsD transitRegion = passes > 0
        ? insetRounded(field, std::max(passes * w / 2.0, turnMargin + 0.5), p.turnRadius)
        : mainland;
    QVector<Loop> transit = loopsOf(transitRegion);

    // free space for going round corners, a bit further off the fence than
    // the edge margin so cut corners stay inside too
    double navMargin = std::max(std::clamp(passes * w / 2.0, 1.5, 3.0), turnMargin + 0.3);
    PathsD navRegion = SimplifyPaths(offsetRegion(field, -navMargin, JoinType::Miter), 1.0, true);
    NavGraph nav(navRegion);

    if (!fixedAngle) angle = chooseAngle(p, outer, mainland);
    Frame frame(angle);
    QVector<QVector<Swath>> cells = buildCells(
        scanSwaths(mainland, frame, w, p.hasAnchor ? &p.anchor : nullptr));
    if (cells.isEmpty() && laps.isEmpty()) {
        result.error = mainland.empty() ? Error::NoMainland : Error::NoSwaths;
        return result;
    }

    auto makeRoute = [&](const QVector<QVector<Loop>> &lapSet) {
        auto build = [&](int skip) {
            Route route(p, regions, transit, nav, passes > 0 ? passes * w : p.turnMargin + 0.5);
            if (p.headlandMode == HeadlandMode::Before) route.driveLaps(lapSet, false);
            route.driveCells(cells, frame, skip);
            if (p.headlandMode == HeadlandMode::After) route.driveLaps(lapSet, true);
            route.result.usedSnake = skip > 1;
            route.result.timeMinutes = (route.result.workLength / (p.workSpeed / 3.6)
                                        + route.result.turnLength / (p.turnSpeed / 3.6)) / 60.0;
            return route.result;
        };
        const int skip = std::max(p.skipWidth, 1);
        switch (p.order) {
        case Order::Boustrophedon: return build(1);
        case Order::Snake: return build(std::max(2, skip));
        case Order::Auto:
            // youturn_skipWidth drives the same skip-and-fill pattern as the
            // main program; with no skip, keep choosing the faster order.
            if (skip > 1) return build(skip);
            {
                Result a = build(1);
                Result b = build(2);
                bool bBetter = b.turnsOutside != a.turnsOutside ? b.turnsOutside < a.turnsOutside
                                                                 : b.timeMinutes < a.timeMinutes;
                return bBetter ? b : a;
            }
        }
        return Result{};
    };

    // The number of rings driven is exactly the number of headland passes asked
    // for: no extra lap is slipped in (the designer shows this number).
    Result route = makeRoute(laps);
    const double totalArea = std::fabs(Area(field));
    double gap = route.pieces.isEmpty() ? totalArea
                                        : uncoveredArea(field, route.pieces, w, p.toolOffset);

    route.mainland = result.mainland;
    route.cellCount = cells.size();
    route.headlandPasses = passes;
    route.swathAngleDeg = mathToCompassDeg(angle);
    route.coveredArea = std::max(0.0, totalArea - gap);
    route.ok = !route.pieces.isEmpty();
    if (!route.ok) route.error = Error::NoSwaths;
    return route;
}

} // namespace

Result plan(const QVector<Pt> &outer, const QVector<QVector<Pt>> &holes,
            const Params &params)
{
    Result result;
    Params p = params;
    p.workWidth = std::max(p.workWidth, 0.1);
    p.turnRadius = std::max(p.turnRadius, 0.5);
    p.headlandPasses = std::max(p.headlandPasses, 0);
    p.workSpeed = std::max(p.workSpeed, 0.5);
    p.turnSpeed = std::max(p.turnSpeed, 0.5);
    p.turnStyle = p.turnStyle != 0 ? 1 : 0;
    p.skipWidth = std::clamp(p.skipWidth, 1, 10);
    p.extensionLength = std::clamp(p.extensionLength, 0.0, 100.0);
    p.turnMargin = std::clamp(p.turnMargin, 0.0, 10.0);
    p.toolOffset = std::clamp(p.toolOffset, -20.0, 20.0);
    if (p.angleMode != AngleMode::Manual && p.angleMode != AngleMode::Track)
        p.hasAnchor = false;

    if (outer.size() < 3) {
        result.error = Error::BoundaryTooSmall;
        return result;
    }

    PathsD field = Union(PathsD{toPath(outer)}, FillRule::NonZero, kPrecision);
    if (!holes.isEmpty()) {
        PathsD holePaths;
        for (const QVector<Pt> &h : holes)
            if (h.size() >= 3) holePaths.push_back(toPath(h));
        field = Difference(field, holePaths, FillRule::NonZero, kPrecision);
    }
    double fieldArea = std::fabs(Area(field));
    if (field.empty() || fieldArea < 1.0) {
        result.error = Error::BoundaryTooSmall;
        return result;
    }

    // The vehicle's centre keeps this far from the fence and obstacles.  The
    // main program's youturn_distanceFromBoundary is the same idea for turns.
    // The outer lap runs half a working width off the fence, so laps only
    // keep the margin as far as that allows; turns keep all of it.
    const double edgeMargin = std::clamp(p.turnMargin, 0.0, 0.45 * p.workWidth);
    Regions regions;
    regions.laps = SimplifyPaths(offsetRegion(field, -edgeMargin, JoinType::Miter), 0.1, true);
    regions.turns = p.turnMargin > edgeMargin
        ? SimplifyPaths(offsetRegion(field, -p.turnMargin, JoinType::Miter), 0.1, true)
        : regions.laps;
    // a little inside the turn region so that simplifying cannot push it out
    regions.turnPaths = insetRounded(field, p.turnMargin + 0.2, p.turnRadius);
    regions.turnLine = loopsOf(regions.turnPaths);

    // The headland is exactly what was asked for: the planner no longer widens
    // it behind the user's back (the designer shows the requested number, and
    // now the plan drives the same one).  A turn or transit that does not fit
    // is reported (Result::turnsOutside) instead.
    Result best = planWithPasses(outer, field, regions, p, p.headlandPasses, 0, false);

    best.fieldArea = fieldArea;
    best.kTurnReplaced = p.turnStyle == 1;
    if (best.ok) {
        finishPoints(best, p);
        best.ok = best.points.size() > 1;
        if (!best.ok) best.error = Error::NoSwaths;
    }
    return best;
}

} // namespace CoveragePlanner
