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
    rcFilterLedgeSpans(&context, height, climb, *solid);
    rcFilterWalkableLowHeightSpans(&context, height, *solid);
    Held<rcCompactHeightfield> compact(rcAllocCompactHeightfield());
    need(rcBuildCompactHeightfield(&context, height, climb, *solid, *compact), "compact heightfield");
    need(rcErodeWalkableArea(&context, radius, *compact), "erosion");
    for (int i = 0; i < in.column_count; ++i) {
        const RecastColumn &column = in.columns[i];
        rcMarkConvexPolyArea(&context, column.outline, column.count, column.low, column.high, RC_NULL_AREA, *compact);
    }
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
    std::vector<float> reach(count, in.radius);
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
    params.offMeshConRad = reach.data();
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
