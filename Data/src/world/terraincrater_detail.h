#pragma once
#include "terraincrater_core.h"

namespace World::Crater
{
// Collision never gets edges shorter than the drawn lattice: nothing walks on
// a pit smaller than that, and a laser trench of small pits would otherwise
// turn one wall into tens of thousands of polygons.
constexpr double COLLISION_FINEST = VISUAL_STEP;
constexpr double VISUAL_FINEST = 5.0;

// Which shapes can move a point, asked for thousands of points of one face.
// Same shapes in the same order as the whole list, so the same sample.
class ShapeSquares
{
public:
    void Use(const std::vector<Shape> &shapes)
    {
        _all = &shapes;
        _squares.clear();
    }

    const std::vector<Shape> &Near(double x, double z)
    {
        if (_all->size() <= FEW) return *_all;
        const int64_t cx = (int64_t)std::floor(x / SIZE), cz = (int64_t)std::floor(z / SIZE);
        auto [it, fresh] = _squares.try_emplace(cx * 0x100000000LL + cz);
        if (fresh)
        {
            const double minX = cx * SIZE, minZ = cz * SIZE;
            for (const Shape &shape : *_all)
            {
                const double dx = std::max(minX, std::min(shape.x, minX + SIZE)) - shape.x;
                const double dz = std::max(minZ, std::min(shape.z, minZ + SIZE)) - shape.z;
                const double reach = Reach(shape);
                if (dx*dx + dz*dz <= reach*reach) it->second.push_back(shape);
            }
        }
        return it->second;
    }

private:
    static constexpr size_t FEW = 6;
    static constexpr double SIZE = 37.5;
    const std::vector<Shape> *_all = nullptr;
    std::unordered_map<int64_t, std::vector<Shape>> _squares;
};

// A ledge can end halfway along a wall edge. Give the wall that vertex
// too, with its own interpolated attributes, before either face is bent.
inline Polygon SharedBoundary(const Polygon &face, const Polygon &corners)
{
    // Only corners inside the box of the face can lie on its edges.
    constexpr double MARGIN = 1e-3;
    Point low = face.front(), high = low;
    for (const Point &p : face)
    {
        low.x = std::min(low.x, p.x); high.x = std::max(high.x, p.x);
        low.y = std::min(low.y, p.y); high.y = std::max(high.y, p.y);
        low.z = std::min(low.z, p.z); high.z = std::max(high.z, p.z);
    }
    std::vector<const Point *> close;
    for (const Point &p : corners)
        if (p.x >= low.x-MARGIN && p.x <= high.x+MARGIN && p.y >= low.y-MARGIN &&
            p.y <= high.y+MARGIN && p.z >= low.z-MARGIN && p.z <= high.z+MARGIN)
            close.push_back(&p);

    Polygon ring;
    std::vector<double> cuts;
    for (size_t i = 0; i < face.size(); ++i)
    {
        const Point &a = face[i], &b = face[(i+1) % face.size()];
        ring.push_back(a);
        const double x = b.x-a.x, y = b.y-a.y, z = b.z-a.z;
        const double len2 = x*x + y*y + z*z;
        if (len2 < 1e-10) continue;
        cuts.clear();
        for (const Point *corner : close)
        {
            const Point &p = *corner;
            const double dx = p.x-a.x, dy = p.y-a.y, dz = p.z-a.z;
            const double t = (dx*x + dy*y + dz*z) / len2;
            if (t <= 1e-8 || t >= 1.0-1e-8) continue;
            const double ex = dx-t*x, ey = dy-t*y, ez = dz-t*z;
            if (ex*ex + ey*ey + ez*ez < 1e-10) cuts.push_back(t);
        }
        std::sort(cuts.begin(), cuts.end());
        cuts.erase(std::unique(cuts.begin(), cuts.end()), cuts.end());
        for (double t : cuts) ring.push_back(Lerp(a,b,t));
    }
    return ring;
}

// A small hit can fall entirely between lattice points. Bisect only edges
// within its reach. Both faces sharing an edge make the same decision, even
// across separate materials or sector pieces.
//
// `reach` is a stack: its shapes from `first` on are the ones reaching the
// triangle. Each half only looks at those, so the cost follows the pits really
// there and not the length of the whole trench.
inline void RefineTriangle(const Point &a, const Point &b, const Point &c, double finest,
                           std::vector<const Shape *> &reach, size_t first, std::vector<Polygon> &out)
{
    const Point *v[] = {&a, &b, &c};
    const size_t last = reach.size();
    const double minX = std::min({a.x,b.x,c.x}), maxX = std::max({a.x,b.x,c.x});
    const double minY = std::min({a.y,b.y,c.y}), maxY = std::max({a.y,b.y,c.y});
    const double minZ = std::min({a.z,b.z,c.z}), maxZ = std::max({a.z,b.z,c.z});
    for (size_t i = first; i < last; ++i)
        if (ShapeReachesBox(*reach[i], minX, minY, minZ, maxX, maxY, maxZ))
            reach.push_back(reach[i]);

    int split = -1;
    double longest = 0.0;
    for (int i = 0; i < 3; ++i)
    {
        const Point &p = *v[i], &q = *v[(i + 1) % 3];
        const double dx = p.x - q.x, dy = p.y - q.y, dz = p.z - q.z;
        const double length2 = dx*dx + dy*dy + dz*dz;
        if (length2 <= longest) continue;
        for (size_t n = last; n < reach.size(); ++n)
        {
            const Shape &shape = *reach[n];
            const double step = std::max(finest, shape.radius * 0.5);
            if (length2 > step * step &&
                ShapeReachesBox(shape, std::min(p.x,q.x), std::min(p.y,q.y), std::min(p.z,q.z),
                                       std::max(p.x,q.x), std::max(p.y,q.y), std::max(p.z,q.z)))
            {
                split = i;
                longest = length2;
                break;
            }
        }
    }
    if (split < 0)
        out.push_back({a,b,c});
    else
    {
        const Point &p = *v[split], &q = *v[(split + 1) % 3], &r = *v[(split + 2) % 3];
        const Point mid = Lerp(p, q, 0.5);
        RefineTriangle(p, mid, r, finest, reach, last, out);
        RefineTriangle(mid, q, r, finest, reach, last, out);
    }
    reach.resize(last);
}

inline void CutSurface(const Polygon &polygon, double step, const std::vector<Shape> &local,
                       std::vector<Polygon> *pieces, HeightRanges *heights, const Polygon &corners = {},
                       double finest = 0.5)
{
    WallHeights(local, polygon, heights);
    // Clip and merge before generating rows. A barrage of large hits should
    // only walk the height of this face once.
    if (!heights->empty())
    {
        double low = polygon.front().y, high = low;
        for (const Point &p : polygon)
        {
            low = std::min(low, p.y);
            high = std::max(high, p.y);
        }
        std::sort(heights->begin(), heights->end(),
                  [](HeightRange a, HeightRange b) { return a.from < b.from; });
        size_t used = 0;
        for (HeightRange range : *heights)
        {
            range.from = std::max(range.from, low);
            range.to = std::min(range.to, high);
            if (range.from >= range.to) continue;
            if (used && range.from <= (*heights)[used-1].to)
                (*heights)[used-1].to = std::max((*heights)[used-1].to, range.to);
            else
                (*heights)[used++] = range;
        }
        heights->resize(used);
    }
    const Polygon ring = corners.empty() ? Polygon{} : SharedBoundary(polygon, corners);
    if (ring.size() > polygon.size())
    {
        // A fan from a corner would skip collinear boundary vertices.
        Point centre = polygon.front();
        for (size_t i=1; i<polygon.size(); ++i)
            centre = Lerp(centre, polygon[i], 1.0/(i+1));
        pieces->clear();
        std::vector<Polygon> cut;
        for (size_t i=0; i<ring.size(); ++i)
        {
            CutOnLattice({centre, ring[i], ring[(i+1)%ring.size()]}, step, &cut, *heights);
            for (auto &part : cut) pieces->push_back(std::move(part));
        }
    }
    else
        CutOnLattice(polygon, step, pieces, *heights);
    std::vector<const Shape *> small;
    for (const Shape &shape : local)
        if (shape.radius < 2 * step)
            small.push_back(&shape);
    if (small.empty()) return;

    std::vector<Polygon> coarse;
    coarse.swap(*pieces);
    for (Polygon &piece : coarse)
    {
        if (!Touches(local, piece))
            pieces->push_back(std::move(piece));
        else
            for (size_t i = 1; i + 1 < piece.size(); ++i)
                RefineTriangle(piece[0], piece[i], piece[i+1], finest, small, 0, *pieces);
    }
}
}
