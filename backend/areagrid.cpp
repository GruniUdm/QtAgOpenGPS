#include "areagrid.h"

#include <algorithm>
#include <cmath>

namespace {

inline int floorDiv(int a, int b)
{
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

// Convex quad test: inside when the point sits on the same side of every edge.
// A lattice point landing exactly on a shared edge is possible but vanishingly
// rare at a 1/6 m pitch, so no half-open convention is needed here.
inline bool insideQuad(const double xs[4], const double ys[4], double px, double py)
{
    bool pos = false, neg = false;
    for (int i = 0; i < 4; ++i) {
        const int j = (i + 1) & 3;
        const double d = (xs[j] - xs[i]) * (py - ys[i]) - (ys[j] - ys[i]) * (px - xs[i]);
        if (d > 0) pos = true;
        else if (d < 0) neg = true;
        if (pos && neg) return false;
    }
    return true;
}

} // namespace

void AreaGrid::clear()
{
    m_tiles.clear();
    m_pass = 0;
    m_cellsSeen = 0;
    m_uniqueHits = 0;
    m_overlapHits = 0;
}

void AreaGrid::beginPass()
{
    // 32-bit counter: wrapping would need ~4e9 measurements, far past any session
    ++m_pass;
    if (m_pass == 0) m_pass = 1;
}

void AreaGrid::addSample(int cx, int cy)
{
    const int tx = floorDiv(cx, CELLS_PER_TILE);
    const int ty = floorDiv(cy, CELLS_PER_TILE);
    const int lx = cx - tx * CELLS_PER_TILE;
    const int ly = cy - ty * CELLS_PER_TILE;
    const qint64 key = (qint64(ty) << 32) | quint32(tx);

    auto it = m_tiles.find(key);
    if (it == m_tiles.end())
        it = m_tiles.insert(key, QVector<Cell>(TILE_CELLS));
    Cell &cell = (*it)[ly * CELLS_PER_TILE + lx];

    if (cell.passId == m_pass) {
        // same measurement reaching the same cell again: still first cover
        if (cell.hits < 0xFF) cell.hits++;
        m_uniqueHits++;
        return;
    }
    if (cell.passId == 0) {
        cell.passId = m_pass;
        cell.hits = 1;
        m_cellsSeen++;
        m_uniqueHits++;
        return;
    }
    // a later pass over ground already covered: this is the overlap
    m_overlapHits++;
}

void AreaGrid::addQuad(double x0, double y0, double x1, double y1,
                       double x2, double y2, double x3, double y3)
{
    const double xs[4] = { x0, x1, x2, x3 };
    const double ys[4] = { y0, y1, y2, y3 };

    double minX = xs[0], maxX = xs[0], minY = ys[0], maxY = ys[0];
    for (int i = 1; i < 4; ++i) {
        minX = std::min(minX, xs[i]); maxX = std::max(maxX, xs[i]);
        minY = std::min(minY, ys[i]); maxY = std::max(maxY, ys[i]);
    }
    if (!(maxX > minX) || !(maxY > minY))
        return;   // zero area: nothing swept

    const int cx0 = int(std::floor(minX / CELL_SIZE_M));
    const int cx1 = int(std::floor(maxX / CELL_SIZE_M));
    const int cy0 = int(std::floor(minY / CELL_SIZE_M));
    const int cy1 = int(std::floor(maxY / CELL_SIZE_M));

    const double step = CELL_SIZE_M / SUB;
    const double off = step * 0.5;   // first sample, kept off the cell edges

    for (int cy = cy0; cy <= cy1; ++cy) {
        const double by = cy * CELL_SIZE_M;
        for (int cx = cx0; cx <= cx1; ++cx) {
            const double bx = cx * CELL_SIZE_M;
            for (int sy = 0; sy < SUB; ++sy) {
                const double py = by + off + sy * step;
                for (int sx = 0; sx < SUB; ++sx) {
                    const double px = bx + off + sx * step;
                    if (insideQuad(xs, ys, px, py))
                        addSample(cx, cy);
                }
            }
        }
    }
}

double AreaGrid::appliedAreaM2() const
{
    return (m_uniqueHits + m_overlapHits) * subAreaM2();
}

double AreaGrid::uniqueAreaM2() const
{
    return m_uniqueHits * subAreaM2();
}

double AreaGrid::overlapAreaM2() const
{
    return m_overlapHits * subAreaM2();
}

double AreaGrid::overlapPercent() const
{
    const double a = appliedAreaM2();
    return a > 0.0 ? overlapAreaM2() / a * 100.0 : 0.0;
}
