#include <algorithm>
#include <vector>
#include "recast.h"

#include <DetourAlloc.h>
#include <DetourNavMesh.h>
#include <DetourNavMeshBuilder.h>
#include <Recast.h>

#include <cmath>
#include <memory>
#include <vector>

namespace {

struct Drop {
    void operator()(rcHeightfield *p) const { rcFreeHeightField(p); }
    void operator()(rcCompactHeightfield *p) const { rcFreeCompactHeightfield(p); }
    void operator()(rcContourSet *p) const { rcFreeContourSet(p); }
    void operator()(rcPolyMesh *p) const { rcFreePolyMesh(p); }
    void operator()(rcPolyMeshDetail *p) const { rcFreePolyMeshDetail(p); }
    void operator()(unsigned char *p) const { dtFree(p); }
};
template <class T> using Held = std::unique_ptr<T, Drop>;

struct Failure {
    const char *step;
};

void need(bool ok, const char *step)
{
    if (!ok) {
        throw Failure{step};
    }
}

struct Ground {
    Held<rcPolyMesh> mesh{rcAllocPolyMesh()};
    Held<rcPolyMeshDetail> detail{rcAllocPolyMeshDetail()};
};

// Whether a body on a floor meets level in a column beside it: something stands between his step and his head, or the ground goes up
// steeper than he walks. The edge of a cliff has air there and nothing that rises.
bool wall_in(const rcSpan *column, int floor, int height, int climb)
{
    for (const rcSpan *span = column; span; span = span->next) {
        const int low = static_cast<int>(span->smin), high = static_cast<int>(span->smax);
        if (low < floor + height && high > floor + climb) return true;
        if (span->area == RC_NULL_AREA && high > floor + 1 && high <= floor + climb) return true;
    }
    return false;
}

// Whether nothing lies under the edge of a floor on one side. The game raises a wall on such an edge, and looks for a floor past it as far
// as the radius of a fighter, at any depth. The last cells of a ledge are floor of the same height and do not count.
bool over_nothing(const rcHeightfield &ground, int x, int z, int side, int floor, int climb, int radius)
{
    constexpr int EDGE = 2; // cells that the edge itself may take
    int past = 0;
    for (int step = 1; past < radius && step <= radius + EDGE; ++step) {
        const int nx = x + step * rcGetDirOffsetX(side), nz = z + step * rcGetDirOffsetY(side);
        const bool inside = nx >= 0 && nz >= 0 && nx < ground.width && nz < ground.height;
        bool level = false;
        for (const rcSpan *span = inside ? ground.spans[nx + nz * ground.width] : nullptr; span; span = span->next) {
            const int top = static_cast<int>(span->smax);
            if (span->area == RC_NULL_AREA || top > floor + climb) continue;
            if (top < floor - climb) return false;
            level = true;
        }
        if (level && (past || step > EDGE)) return false;
        past += !level;
    }
    return true;
}

constexpr unsigned char WATER = 2;

// Whether the bed under the surface of water lies too deep for a step onto the ground beside it. A swimmer hangs under the surface, so there
// the bank is a wall for him, though ground and surface are level.
bool deep_under(const rcSpan *column, int surface, int climb)
{
    int bed = -1;
    for (const rcSpan *span = column; span; span = span->next) {
        const int top = static_cast<int>(span->smax);
        if (top < surface && span->area != WATER) bed = std::max(bed, top);
    }
    return bed < surface - 2 * climb;
}

// Takes the floor that lies nearer to a wall than the reach of a fighter, in cells. rcErodeWalkableArea knows one distance for walls and
// ledges, but the game keeps a body further from a wall than he may stand from a ledge. steep holds the columns and whole the areas
// before the ledges went.
// With swimmers it takes the surface of water alone, near the banks of deep water.
void clear_of_walls(bool swimmers, const rcHeightfield &steep, const std::vector<unsigned char> &whole, rcCompactHeightfield &floor, int reach, int radius, int height,
                    int climb)
{
    constexpr int STRAIGHT = 2, SLANTED = 3; // the measure of rcErodeWalkableArea
    struct Place {
        int x, z, span;
    };
    std::vector<int> away(static_cast<size_t>(floor.spanCount), STRAIGHT * reach);
    std::vector<std::vector<Place>> rings(static_cast<size_t>(STRAIGHT * reach));
    const auto spread = [&](Place at, int distance) {
        if (distance < away[at.span]) {
            away[at.span] = distance;
            rings[distance].push_back(at);
        }
    };
    const auto beside = [&](Place at, int side, Place &out) {
        const int next = rcGetCon(floor.spans[at.span], side);
        if (next == RC_NOT_CONNECTED) return false;
        out.x = at.x + rcGetDirOffsetX(side);
        out.z = at.z + rcGetDirOffsetY(side);
        out.span = static_cast<int>(floor.cells[out.x + out.z * floor.width].index) + next;
        return !swimmers || whole[out.span] == WATER;
    };
    for (int z = 0; z < floor.height; ++z) {
        for (int x = 0; x < floor.width; ++x) {
            const rcCompactCell &cell = floor.cells[x + z * floor.width];
            for (int i = static_cast<int>(cell.index), end = i + static_cast<int>(cell.count); i < end; ++i) {
                for (int side = 0; side < 4; ++side) {
                    if (swimmers) {
                        const int next = rcGetCon(floor.spans[i], side);
                        if (whole[i] != WATER || next == RC_NOT_CONNECTED) continue;
                        const rcCompactCell &land = floor.cells[x + rcGetDirOffsetX(side) + (z + rcGetDirOffsetY(side)) * floor.width];
                        const bool bank = whole[static_cast<int>(land.index) + next] != WATER;
                        if (bank && deep_under(steep.spans[x + z * steep.width], floor.spans[i].y, climb)) spread({x, z, i}, 0);
                        continue;
                    }
                    if (rcGetCon(floor.spans[i], side) != RC_NOT_CONNECTED) continue;
                    const int nx = x + rcGetDirOffsetX(side), nz = z + rcGetDirOffsetY(side);
                    const bool inside = nx >= 0 && nz >= 0 && nx < floor.width && nz < floor.height;
                    const int level = floor.spans[i].y;
                    // A swimmer is under the surface, where a bank and a wall are alike.
                    if (whole[i] == WATER || (inside && wall_in(steep.spans[nx + nz * steep.width], level, height, climb)) ||
                        over_nothing(steep, x, z, side, level, climb, radius)) {
                        spread({x, z, i}, 0);
                    }
                }
            }
        }
    }
    for (size_t distance = 0; distance < rings.size(); ++distance) {
        // A step adds to later rings alone, so this one stays as it is.
        for (const Place at : rings[distance]) {
            if (away[at.span] != static_cast<int>(distance)) continue;
            for (int side = 0; side < 4; ++side) {
                Place next, corner;
                if (!beside(at, side, next)) continue;
                spread(next, static_cast<int>(distance) + STRAIGHT);
                if (beside(next, (side + 1) & 3, corner)) spread(corner, static_cast<int>(distance) + SLANTED);
                if (beside(next, (side + 3) & 3, corner)) spread(corner, static_cast<int>(distance) + SLANTED);
            }
        }
    }
    for (int i = 0; i < floor.spanCount; ++i) {
        if (away[i] < STRAIGHT * reach) floor.areas[i] = RC_NULL_AREA;
    }
}

// Whether something hangs into the room of a body beside its middle: over the step he takes and under his head. What stands on the ground is a
// wall, which clear_of_walls keeps him from, and ground that goes up no steeper than he walks is no hindrance.
bool hangs_in(const rcSpan *column, int floor, int height, int climb, int rise)
{
    for (const rcSpan *span = column; span; span = span->next) {
        const int low = static_cast<int>(span->smin), high = static_cast<int>(span->smax);
        const bool ground = span->area != RC_NULL_AREA && high <= floor + climb + rise;
        if (low > floor + climb && low < floor + height && !ground) return true;
    }
    return false;
}

// Takes the floor on which the head of a fighter meets a lintel or a slanted corner of a door. Recast measures the room over the middle of a
// body alone. On a ramp that leads down through a door he is higher before the door than in it, and his head reaches the lintel first.
void clear_of_lintels(const rcHeightfield &steep, rcCompactHeightfield &floor, int reach, int height, int climb)
{
    struct Offset {
        int x, z, rise;
    };
    std::vector<Offset> body;
    for (int z = -reach; z <= reach; ++z) {
        for (int x = -reach; x <= reach; ++x) {
            if (x * x + z * z >= reach * reach) continue;
            body.push_back({x, z, static_cast<int>(std::ceil(std::sqrt(static_cast<float>(x * x + z * z)) * floor.cs / floor.ch))});
        }
    }
    for (int z = 0; z < floor.height; ++z) {
        for (int x = 0; x < floor.width; ++x) {
            const rcCompactCell &cell = floor.cells[x + z * floor.width];
            for (int i = static_cast<int>(cell.index), end = i + static_cast<int>(cell.count); i < end; ++i) {
                if (floor.areas[i] == RC_NULL_AREA || floor.areas[i] == WATER) continue;
                const bool hit = std::any_of(body.begin(), body.end(), [&](const Offset &o) {
                    const int nx = x + o.x, nz = z + o.z;
                    return nx >= 0 && nz >= 0 && nx < floor.width && nz < floor.height &&
                           hangs_in(steep.spans[nx + nz * steep.width], floor.spans[i].y, height, climb, o.rise);
                });
                if (hit) floor.areas[i] = RC_NULL_AREA;
            }
        }
    }
}

// The walkable polygons of the triangles, with their heights.
Ground build_ground(const RecastInput &in)
{
    rcContext context(false);
    float low[3], high[3];
    rcCalcBounds(in.points, in.point_count, low, high);
    int width, depth;
    rcCalcGridSize(low, high, in.cell, &width, &depth);
    // The settings are whole multiples of the cells, so a rounding error must not add or drop a cell.
    const int height = static_cast<int>(std::ceil(in.height / in.cell_height - 0.001f));
    const int climb = static_cast<int>(std::floor(in.climb / in.cell_height + 0.001f));
    const int radius = static_cast<int>(std::ceil(in.radius / in.cell - 0.001f));
    const int reach = static_cast<int>(std::ceil(in.reach / in.cell - 0.001f));
    const int ledge = static_cast<int>(std::ceil(in.ledge / in.cell - 0.001f));
    Held<rcHeightfield> solid(rcAllocHeightfield());
    need(rcCreateHeightfield(&context, *solid, width, depth, low, high, in.cell, in.cell_height), "heightfield");
    constexpr unsigned char FLAT = 39, RAMP = 40; // over the area of water
    std::vector<unsigned char> areas(in.areas, in.areas + in.triangle_count);
    for (int i = 0; i < in.triangle_count; ++i) {
        const float *a = in.points + 3 * in.triangles[3 * i], *b = in.points + 3 * in.triangles[3 * i + 1], *c = in.points + 3 * in.triangles[3 * i + 2];
        float ab[3], ac[3], up[3];
        rcVsub(ab, b, a);
        rcVsub(ac, c, a);
        rcVcross(up, ab, ac);
        if (areas[i] == 1 && std::fabs(up[1]) < 0.97f * std::sqrt(rcVdot(up, up))) areas[i] = RAMP;
    }
    // A cell that holds a wall, a floor and the water behind it keeps the area of the last triangle, so the highest one comes last.
    std::vector<int> order(in.triangle_count);
    for (int i = 0; i < in.triangle_count; ++i) order[i] = i;
    const auto top = [&](int i) { return std::max({in.points[3 * in.triangles[3 * i] + 1], in.points[3 * in.triangles[3 * i + 1] + 1], in.points[3 * in.triangles[3 * i + 2] + 1]}); };
    std::stable_sort(order.begin(), order.end(), [&](int x, int y) { return top(x) < top(y); });
    std::vector<int> corners(3 * order.size());
    std::vector<unsigned char> kinds(order.size());
    for (size_t i = 0; i < order.size(); ++i) {
        for (int k = 0; k < 3; ++k) corners[3 * i + k] = in.triangles[3 * order[i] + k];
        kinds[i] = areas[order[i]] == 1 ? FLAT : areas[order[i]];
    }
    need(rcRasterizeTriangles(&context, in.points, in.point_count, corners.data(), kinds.data(), in.triangle_count, *solid, climb), "raster");
    rcFilterLowHangingWalkableObstacles(&context, climb, *solid);
    Held<rcHeightfield> steep(rcAllocHeightfield());
    need(rcCreateHeightfield(&context, *steep, width, depth, low, high, in.cell, in.cell_height), "copy of the heightfield");
    for (int i = 0; i < width * depth; ++i) {
        for (const rcSpan *span = solid->spans[i]; span; span = span->next) {
            need(rcAddSpan(&context, *steep, i % width, i / width, static_cast<unsigned short>(span->smin),
                           static_cast<unsigned short>(span->smax), static_cast<unsigned char>(span->area), 0),
                 "copy of the heightfield");
        }
    }
    rcFilterLedgeSpans(&context, height, climb, *solid);
    rcFilterWalkableLowHeightSpans(&context, height, *solid);
    Held<rcCompactHeightfield> compact(rcAllocCompactHeightfield());
    need(rcBuildCompactHeightfield(&context, height, climb, *solid, *compact), "compact heightfield");
    // The erosion takes every edge of the floor for a ledge, also the one that the walls leave, so it comes first.
    const std::vector<unsigned char> whole(compact->areas, compact->areas + compact->spanCount);
    need(rcErodeWalkableArea(&context, ledge, *compact), "erosion");
    clear_of_walls(false, *steep, whole, *compact, reach, radius, height, climb);
    clear_of_walls(true, *steep, whole, *compact, reach, radius, height, climb);
    clear_of_lintels(*steep, *compact, reach, height, climb);
    need(rcBuildDistanceField(&context, *compact), "distance field");
    need(rcBuildRegions(&context, *compact, 0, 100, 400), "regions");
    Held<rcContourSet> contours(rcAllocContourSet());
    need(rcBuildContours(&context, *compact, 0.8f, static_cast<int>(12.0f / in.cell), *contours), "contours");
    Ground out;
    need(rcBuildPolyMesh(&context, *contours, DT_VERTS_PER_POLYGON, *out.mesh), "polygons");
    need(out.mesh->npolys > 0 && out.mesh->nverts < 0xffff, "one tile of walkable polygons");
    need(rcBuildPolyMeshDetail(&context, *out.mesh, *compact, 6 * in.cell, in.cell_height, *out.detail), "detail");
    for (int i = 0; i < out.mesh->npolys; ++i) {
        if (out.mesh->areas[i] == RAMP || out.mesh->areas[i] == FLAT) out.mesh->areas[i] = 1;
        out.mesh->flags[i] = static_cast<unsigned short>(1 << (out.mesh->areas[i] - 1));
    }
    return out;
}

Held<unsigned char> build_tile(const RecastInput &in, int &size)
{
    const Ground ground = build_ground(in);
    const size_t count = static_cast<size_t>(in.link_count);
    std::vector<float> around(count, in.reach);
    std::vector<unsigned char> ways(count);
    std::vector<unsigned short> flags(count);
    std::vector<unsigned int> ids(count);
    for (size_t i = 0; i < count; ++i) {
        ways[i] = in.link_both[i] ? DT_OFFMESH_CON_BIDIR : 0;
        flags[i] = static_cast<unsigned short>(1 << (in.link_kinds[i] - 1));
        ids[i] = static_cast<unsigned int>(i);
    }
    dtNavMeshCreateParams params{};
    params.verts = ground.mesh->verts;
    params.vertCount = ground.mesh->nverts;
    params.polys = ground.mesh->polys;
    params.polyAreas = ground.mesh->areas;
    params.polyFlags = ground.mesh->flags;
    params.polyCount = ground.mesh->npolys;
    params.nvp = ground.mesh->nvp;
    params.detailMeshes = ground.detail->meshes;
    params.detailVerts = ground.detail->verts;
    params.detailVertsCount = ground.detail->nverts;
    params.detailTris = ground.detail->tris;
    params.detailTriCount = ground.detail->ntris;
    params.offMeshConVerts = in.link_ends;
    params.offMeshConRad = around.data();
    params.offMeshConDir = ways.data();
    params.offMeshConAreas = in.link_kinds;
    params.offMeshConFlags = flags.data();
    params.offMeshConUserID = ids.data();
    params.offMeshConCount = in.link_count;
    params.walkableHeight = in.height;
    params.walkableRadius = in.radius;
    params.walkableClimb = in.climb;
    rcVcopy(params.bmin, ground.mesh->bmin);
    rcVcopy(params.bmax, ground.mesh->bmax);
    params.cs = in.cell;
    params.ch = in.cell_height;
    params.buildBvTree = true;
    unsigned char *data = nullptr;
    need(dtCreateNavMeshData(&params, &data, &size), "Detour tile");
    return Held<unsigned char>(data);
}

} // namespace

const char *recast_tile(const RecastInput *input, TileTaker take, void *context)
{
    try {
        int size = 0;
        const Held<unsigned char> tile = build_tile(*input, size);
        take(tile.get(), static_cast<size_t>(size), context);
        return nullptr;
    } catch (const Failure &failure) {
        return failure.step;
    }
}
