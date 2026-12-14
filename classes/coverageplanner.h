// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Coverage path planner for the Coverage Path Designer.
//
// Self-contained replacement for the Fields2Cover pipeline used by the old
// designer: headland rings -> swath angle -> swaths -> boustrophedon cells ->
// swath order -> Dubins turns -> transits along the headland.  It only needs
// Clipper2 (vendored in thirdparty/) so it builds on every platform, Android
// included.  plan() touches no shared state and is safe to call from a worker
// thread.
#ifndef COVERAGEPLANNER_H
#define COVERAGEPLANNER_H

#include <QVector>
#include <QString>

namespace CoveragePlanner {

struct Pt {
    double x = 0; // easting
    double y = 0; // northing
};

enum class HeadlandMode { None = 0, Before = 1, After = 2 };
enum class AngleMode { Auto = 0, LongestEdge = 1, Manual = 2, Track = 3 };
enum class Order { Boustrophedon = 0, Snake = 1, Auto = 2 };
enum class PieceType { Swath = 0, Lap = 1, Turn = 2, Transit = 3 };

enum class Error {
    None = 0,
    BoundaryTooSmall,
    NoMainland,
    NoSwaths,
};

struct Params {
    double workWidth = 6;       // distance between neighbouring passes (m)
    int headlandPasses = 2;     // headland width = passes * workWidth
    HeadlandMode headlandMode = HeadlandMode::After;
    AngleMode angleMode = AngleMode::Auto;
    double angleDeg = 0;        // compass heading of the swaths (Manual/Track)
    Order order = Order::Auto;
    double turnRadius = 8;      // minimum turning radius (m)
    double toolOffset = 0;      // tool centre right of the vehicle (m), vehicle_toolOffset
    double toolTrail = 0;       // tool works this far behind the pivot (m), negative = ahead
    double workSpeed = 10;      // km/h
    double turnSpeed = 6;       // km/h
    bool smoothLaps = true;     // keep headland laps at least turnRadius round
    // U-turn behaviour, mirroring the main program's youturn_* settings.
    int turnStyle = 0;          // 0 = U (wide or omega), 1 = K: needs reversing, driven as U
    int skipWidth = 1;          // rows skipped by a wide/K turn
    double extensionLength = 0; // straight legs in the headland before and after a turn
    double turnMargin = 1;      // keep turns and transits at least this far from the fence
    // Manual/Track: one pass (tool centre) runs through this point, so the
    // passes line up with the guidance lines of an AB line.
    bool hasAnchor = false;
    Pt anchor;
    // The route starts on the field edge at the swath end or headland lap
    // closest to this point; nothing is driven from the point itself.
    bool hasStart = false;
    Pt start;
};

struct Piece {
    PieceType type = PieceType::Swath;
    QVector<Pt> pts;                  // path of the vehicle pivot
};

struct PathPoint {
    double easting;
    double northing;
    double heading;   // AOG heading (radians, 0 = north, clockwise)
    double speed;     // km/h
    bool working;     // section control on
};

struct Result {
    bool ok = false;
    Error error = Error::None;

    QVector<Piece> pieces;            // route in driving order, for drawing
    QVector<PathPoint> points;        // resampled route for the recorded path
    QVector<QVector<Pt>> mainland;    // inner edge of the headland

    double swathAngleDeg = 0;         // compass heading of the swaths, [0,180)
    int headlandPasses = 0;           // passes used, may exceed Params::headlandPasses
    int swathCount = 0;
    int cellCount = 0;
    int lapCount = 0;
    int turnCount = 0;
    int ownTurns = 0;                 // turns AOG's builder could not place, planned by the fallback
    double eatenLength = 0;           // m of pass the turns begin and end on (AOG turns eat into it)
    int turnsOutside = 0;             // turns or transits that could not be kept inside or driven
    bool usedSnake = false;
    bool kTurnReplaced = false;       // youturn_style K was asked for, U-turns were planned

    double workLength = 0;            // m, swaths + laps
    double turnLength = 0;            // m, turns + transits
    double fieldArea = 0;             // m^2
    double coveredArea = 0;           // m^2, approximate
    double timeMinutes = 0;
};

// outer is the field fence, holes are inner boundaries.  Points need not be
// closed or oriented in any particular way.
//
// The headland is exactly the requested number of passes; nothing is widened
// behind the caller's back.  Turns and transits that do not fit are reported
// in Result::turnsOutside, and the caller decides (more headland, less radius).
Result plan(const QVector<Pt> &outer, const QVector<QVector<Pt>> &holes,
            const Params &params);

} // namespace CoveragePlanner

#endif // COVERAGEPLANNER_H
