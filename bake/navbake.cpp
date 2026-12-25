// navbake <input> <output>: one solo Recast bake to one Detour tile. Python makes the input and judges the output.
//
// Input, little endian: "NVIN", f32 cell, cell height, agent height, climb, radius, u32 vertices, triangles, links,
// f32 xyz of each vertex, i32 abc of each triangle, u8 area of each triangle (0 none, 1 walk, 2 swim), then for each
// link f32 start xyz, end xyz, u32 kind (3 jump, 4 drop, 5 shore, 6 lift, 7 dive) and u32 both ways.
#include <DetourNavMesh.h>
#include <DetourNavMeshBuilder.h>
#include <Recast.h>

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

static void need(bool ok, const char* what) {
    if (!ok) {
        std::fprintf(stderr, "navbake: %s\n", what);
        std::exit(1);
    }
}

template <class T>
static void get(FILE* file, T* out, size_t count) {
    need(std::fread(out, sizeof(T), count, file) == count, "the input ends early");
}

int main(int argc, char** argv) {
    need(argc == 3, "usage: navbake <input> <output>");
    FILE* in = std::fopen(argv[1], "rb");
    need(in != nullptr, "no input");
    char magic[4];
    float cell, cellHeight, height, climb, radius;
    uint32_t counts[3];
    get(in, magic, 4);
    need(std::memcmp(magic, "NVIN", 4) == 0, "the input is not NVIN");
    get(in, &cell, 1), get(in, &cellHeight, 1), get(in, &height, 1), get(in, &climb, 1), get(in, &radius, 1);
    get(in, counts, 3);
    const int nv = counts[0], nt = counts[1], nl = counts[2];
    std::vector<float> verts(3 * nv);
    std::vector<int> tris(3 * nt);
    std::vector<unsigned char> areas(nt);
    get(in, verts.data(), verts.size()), get(in, tris.data(), tris.size()), get(in, areas.data(), areas.size());
    std::vector<float> ends(6 * nl), reach(nl, radius);
    std::vector<unsigned char> kinds(nl), ways(nl);
    std::vector<unsigned short> linkFlags(nl);
    std::vector<unsigned int> ids(nl);
    for (int i = 0; i < nl; ++i) {
        uint32_t kind, both;
        get(in, &ends[6 * i], 6), get(in, &kind, 1), get(in, &both, 1);
        kinds[i] = static_cast<unsigned char>(kind), ways[i] = both ? DT_OFFMESH_CON_BIDIR : 0;
        linkFlags[i] = static_cast<unsigned short>(1 << (kind - 1)), ids[i] = i;
    }
    std::fclose(in);

    rcContext context(false);
    float low[3], high[3];
    rcCalcBounds(verts.data(), nv, low, high);
    int width, depth;
    rcCalcGridSize(low, high, cell, &width, &depth);
    // The settings are whole multiples of the cells, so a rounding error must not add or drop a cell.
    const int heightCells = static_cast<int>(std::ceil(height / cellHeight - 0.001f));
    const int climbCells = static_cast<int>(std::floor(climb / cellHeight + 0.001f));
    const int radiusCells = static_cast<int>(std::ceil(radius / cell - 0.001f));
    rcHeightfield* solid = rcAllocHeightfield();
    need(rcCreateHeightfield(&context, *solid, width, depth, low, high, cell, cellHeight), "heightfield");
    need(rcRasterizeTriangles(&context, verts.data(), nv, tris.data(), areas.data(), nt, *solid, climbCells), "raster");
    rcFilterLowHangingWalkableObstacles(&context, climbCells, *solid);
    rcFilterLedgeSpans(&context, heightCells, climbCells, *solid);
    rcFilterWalkableLowHeightSpans(&context, heightCells, *solid);
    rcCompactHeightfield* compact = rcAllocCompactHeightfield();
    need(rcBuildCompactHeightfield(&context, heightCells, climbCells, *solid, *compact), "compact");
    need(rcErodeWalkableArea(&context, radiusCells, *compact), "erode");
    need(rcBuildDistanceField(&context, *compact), "distance field");
    need(rcBuildRegions(&context, *compact, 0, 100, 400), "regions");
    rcContourSet* contours = rcAllocContourSet();
    need(rcBuildContours(&context, *compact, 1.3f, static_cast<int>(12.0f / cell), *contours), "contours");
    rcPolyMesh* mesh = rcAllocPolyMesh();
    need(rcBuildPolyMesh(&context, *contours, DT_VERTS_PER_POLYGON, *mesh), "polygons");
    need(mesh->npolys > 0 && mesh->nverts < 0xffff, "no walkable polygon, or too many vertices for one tile");
    rcPolyMeshDetail* detail = rcAllocPolyMeshDetail();
    need(rcBuildPolyMeshDetail(&context, *mesh, *compact, 6 * cell, cellHeight, *detail), "detail");
    for (int i = 0; i < mesh->npolys; ++i) mesh->flags[i] = static_cast<unsigned short>(1 << (mesh->areas[i] - 1));

    dtNavMeshCreateParams params{};
    params.verts = mesh->verts, params.vertCount = mesh->nverts, params.polys = mesh->polys;
    params.polyAreas = mesh->areas, params.polyFlags = mesh->flags, params.polyCount = mesh->npolys;
    params.nvp = mesh->nvp, params.detailMeshes = detail->meshes, params.detailVerts = detail->verts;
    params.detailVertsCount = detail->nverts, params.detailTris = detail->tris, params.detailTriCount = detail->ntris;
    params.offMeshConVerts = ends.data(), params.offMeshConRad = reach.data(), params.offMeshConDir = ways.data();
    params.offMeshConAreas = kinds.data(), params.offMeshConFlags = linkFlags.data();
    params.offMeshConUserID = ids.data(), params.offMeshConCount = nl;
    params.walkableHeight = height, params.walkableRadius = radius, params.walkableClimb = climb;
    rcVcopy(params.bmin, mesh->bmin), rcVcopy(params.bmax, mesh->bmax);
    params.cs = cell, params.ch = cellHeight, params.buildBvTree = true;
    unsigned char* data = nullptr;
    int size = 0;
    need(dtCreateNavMeshData(&params, &data, &size), "Detour tile");
    FILE* out = std::fopen(argv[2], "wb");
    need(out != nullptr && std::fwrite(data, 1, size, out) == static_cast<size_t>(size) && std::fclose(out) == 0, "output");
    return 0;
}
