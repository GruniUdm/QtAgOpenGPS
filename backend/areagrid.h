// Copyright (C) 2024 Michael Torrie and the QtAgOpenGPS Dev Team
// SPDX-License-Identifier: GNU General Public License v3.0 or later
//
// Worked-area grid: tracks which ground has been passed over, in field metres.
//
// A quad swept between two cross-sections is rasterised into small cells and
// sampled on a sub-cell lattice. Every cell remembers which *pass* last covered
// it. A pass is one measurement (one PGN 223 count), so:
//   - a cell first met in the current pass   -> unique area,
//   - a cell already marked by an earlier pass -> overlap area.
// Consecutive quads of the same strip share an exact edge, so a lattice point
// falls in one of them and never in both: a normal pass reports zero overlap
// without any tolerance constant.
//
// Counters are kept incrementally, so publishing the areas is O(1) - this runs
// at the PGN 223 rate and a full-field scan would not keep up.

#ifndef AREAGRID_H
#define AREAGRID_H

#include <QHash>
#include <QVector>

class AreaGrid
{
public:
    // 0.5 m cells with a 3x3 lattice: ~0.17 m resolution per sample, enough to
    // keep the absolute area within a couple of percent.
    static constexpr double CELL_SIZE_M = 0.5;
    static constexpr int CELLS_PER_TILE = 64;
    static constexpr int TILE_CELLS = CELLS_PER_TILE * CELLS_PER_TILE;
    static constexpr int SUB = 3;
    static constexpr int SUB_PER_CELL = SUB * SUB;

    AreaGrid() = default;

    void clear();

    // Start a new pass. Every quad added afterwards belongs to it until the
    // next call. Callers use it per measurement and whenever a strip is broken.
    void beginPass();

    // Quad in traversal order (left0, right0, right1, left1); any orientation.
    // Degenerate quads (zero width or length) contribute nothing.
    void addQuad(double x0, double y0, double x1, double y1,
                 double x2, double y2, double x3, double y3);

    double appliedAreaM2() const;   // every pass, summed
    double uniqueAreaM2() const;    // ground covered at least once
    double overlapAreaM2() const;   // ground covered by more than one pass
    double overlapPercent() const;  // overlap / applied * 100

    qint64 cellCount() const { return m_cellsSeen; }
    double subAreaM2() const { return CELL_SIZE_M * CELL_SIZE_M / SUB_PER_CELL; }

private:
    struct Cell {
        quint16 passId = 0;   // 0 = never covered; passes are 1-based
        quint8  hits = 0;     // lattice points of this pass inside the cell
    };
    void addSample(int cx, int cy);

    QHash<qint64, QVector<Cell>> m_tiles;   // key = (tileY << 32) | tileX
    quint16 m_pass = 0;
    qint64 m_cellsSeen = 0;     // cells covered by any pass
    qint64 m_uniqueHits = 0;    // lattice points of the first covering pass
    qint64 m_overlapHits = 0;   // lattice points of later passes
};

#endif // AREAGRID_H
