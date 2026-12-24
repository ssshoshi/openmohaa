/*
===========================================================================
Copyright (C) 2026 the OpenMoHAA team

This file is part of OpenMoHAA source code.

OpenMoHAA source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

OpenMoHAA source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with OpenMoHAA source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/

// tr_terrain_mesh.c : the terrain as a smooth, fine mesh (Added in OPM)
//
// A map's terrain is patches of 8 by 8 cells of 64 units, a texture each,
// which tr_terrain.c draws as flat triangles, fewer of them far off. Here it
// is made once, when the map loads:
//
// - The ground (r_terrainSmooth) is a curved surface through the map's own
//   heights, 16 units to a cell, and its normals run on over the patches'
//   edges. The game goes on colliding with the flat triangles, so the curve is
//   held within a few units of them, and to them where something was built on
//   the ground: it comes up through no road or floor laid over it, and leaves
//   no gap under a wall that stands on it.
// - Where two textures meet (r_terrainBlend) each runs on into the other's
//   patch and they are blended over a band. What is at a point of the band
//   depends on where it is alone, never on whose patch it is in, so the patch's
//   edge is nowhere to be seen: the cells of the band are drawn with the lowest
//   of their textures, and the others over it by how much of the ground round
//   there is theirs.
//
// It is kept on the card, and drawn in as many triangles as can be told apart
// from where the view is.

#include "tr_local.h"

cvar_t *r_terrainSmooth;
cvar_t *r_terrainBlend;
cvar_t *r_terrainLodError;

#define TM_SUB        4                       // fine cells to a side of a cell
#define TM_CELLS      8                       // cells to a side of a patch
#define TM_FINE       (TM_CELLS * TM_SUB)     // fine cells to a side of a patch
#define TM_SIDE       (TM_FINE + 1)           // and vertexes
#define TM_CELL_SIZE  64.0f
#define TM_STEP       (TM_CELL_SIZE / TM_SUB)
#define TM_PATCH_SIZE 512.0f
#define TM_LODS       3                       // 16, 32 and 64 units
#define TM_MAX_UP     4.0f                    // how far from the triangles the ground may be
#define TM_MAX_DOWN   2.0f
#define TM_SKIRT      8.0f                    // how deep the edges hang, over the cracks between LODs
#define TM_MAX_LAYERS 9
#define TM_MAX_SURFS  24                      // textures in a patch, over and under
#define TM_MAX_VERTS  (TM_SIDE * TM_SIDE + TM_CELLS * TM_CELLS * TM_MAX_LAYERS * 25 + 4 * TM_CELLS * 5)
#define TM_MAX_BATCH  1024

typedef struct {
    vec3_t         xyz;
    int16_t        normal[4];
    int16_t        tangent[4];
    vec2_t         st;
    vec2_t         lm;
    unsigned short color[4];
} tmVert_t;

typedef struct {
    float  h[TM_SIDE * TM_SIDE];     // the ground that is drawn
    float  base[TM_SIDE * TM_SIDE];  // the triangles the game collides with
    vec3_t n[TM_SIDE * TM_SIDE];
    byte   mode[TM_CELLS][TM_CELLS]; // which of a cell's triangles there are, [x][y]
    int    island;
    int    firstSurf, numSurfs;
    int    firstVert;
    float  lodError[TM_LODS];
    vec3_t bounds[2];
    int    viewCount;
} tmPatch_t;

// patches next to each other whose one texture runs on from one to the next
typedef struct {
    shader_t *shader;
    int       rank;
} tmIsland_t;

typedef struct {
    shader_t          *shader;
    srfTerrainMesh_t   lod[TM_LODS];
} tmSurf_t;

static struct {
    qboolean    active;
    int         numPatches;
    tmPatch_t  *patches;
    int         numIslands;
    tmIsland_t *islands;
    int         numSurfs, maxSurfs;
    tmSurf_t   *surfs;
    vao_t       vao;
    int         numVerts, numIndexes;
    int         numBlendCells;

    const srfTerrainMesh_t *batch[TM_MAX_BATCH];
    int                     batchSize;
} tm;

// what a patch is made in
typedef struct {
    shader_t *shader;
    qboolean  blend;
    int       order;
    int       numIndexes[TM_LODS];
    int       maxIndexes[TM_LODS];
    glIndex_t *indexes[TM_LODS];
} tmBuildSurf_t;

static struct {
    tmVert_t     *verts;
    int           numVerts;
    tmBuildSurf_t surfs[TM_MAX_SURFS];
    int           numSurfs;
} tmb;

/*
===============================================================================

THE GROUND

===============================================================================
*/

static int TM_Neighbour(int patch, int dx, int dy)
{
    const cTerraPatchUnpacked_t *p;
    int                          a, b;

    if (patch < 0 || (!dx && !dy)) {
        return patch;
    }
    p = &tr.world->terraPatches[patch];
    if (dx && dy) {
        a = TM_Neighbour(TM_Neighbour(patch, dx, 0), 0, dy);
        b = TM_Neighbour(TM_Neighbour(patch, 0, dy), dx, 0);
        return a >= 0 ? a : b;
    }
    a = dx > 0 ? p->iEast : dx < 0 ? p->iWest : dy > 0 ? p->iNorth : p->iSouth;
    return a >= 0 && a < tr.world->numTerraPatches ? a : -1;
}

static float TM_PatchHeight(int patch, int i, int j)
{
    const cTerraPatchUnpacked_t *p = &tr.world->terraPatches[patch];

    return p->heightmap[j * 9 + i] * 2.0f + p->z0;
}

// The map's height at a corner of a cell, one cell past the patch's edges too:
// from the patch there, or going on as the ground here does
static float TM_MapHeight(int patch, int i, int j)
{
    const int dx = i < 0 ? -1 : i > 8 ? 1 : 0;
    const int dy = j < 0 ? -1 : j > 8 ? 1 : 0;
    const int other = TM_Neighbour(patch, dx, dy);

    if (other >= 0) {
        return TM_PatchHeight(other, i - dx * 8, j - dy * 8);
    }
    if (dx) {
        return 2.0f * TM_MapHeight(patch, i - dx, j) - TM_MapHeight(patch, i - 2 * dx, j);
    }
    return 2.0f * TM_MapHeight(patch, i, j - dy) - TM_MapHeight(patch, i, j - 2 * dy);
}

static float TM_Curve(const float p[4], float t, float *slope)
{
    const float a = 3 * (p[1] - p[2]) + p[3] - p[0];
    const float b = 2 * p[0] - 5 * p[1] + 4 * p[2] - p[3];
    const float c = p[2] - p[0];

    if (slope) {
        *slope = 0.5f * ((3 * a * t + 2 * b) * t + c);
    }
    return p[1] + 0.5f * ((a * t + b) * t + c) * t;
}

// The height of a cell's two triangles, split as the engine splits them
static float TM_FlatHeight(float h00, float h10, float h01, float h11, float u, float v, qboolean odd)
{
    if (odd) {
        return u + v <= 1 ? h00 + (h10 - h00) * u + (h01 - h00) * v : h11 + (h01 - h11) * (1 - u) + (h10 - h11) * (1 - v);
    }
    return u >= v ? h00 + (h10 - h00) * u + (h11 - h10) * v : h00 + (h01 - h00) * v + (h11 - h01) * u;
}

static qboolean TM_HasUpper(int mode)
{
    return mode == 1 || mode == 2 || mode == 3 || mode == 4;
}

static qboolean TM_HasLower(int mode)
{
    return mode == 1 || mode == 2 || mode == 5 || mode == 6;
}

static void TM_MakeCurve(int index, float *low, float *high)
{
    tmPatch_t *patch = &tm.patches[index];
    float      map[11][11];
    int        i, j, a, b, k;

    for (j = 0; j < 11; j++) {
        for (i = 0; i < 11; i++) {
            map[j][i] = TM_MapHeight(index, i - 1, j - 1);
        }
    }
    for (b = 0; b < TM_SIDE; b++) {
        for (a = 0; a < TM_SIDE; a++) {
            const int   v = b * TM_SIDE + a;
            const float fu = (i = Q_min(a / TM_SUB, TM_CELLS - 1), (float)(a - i * TM_SUB) / TM_SUB);
            const float fv = (j = Q_min(b / TM_SUB, TM_CELLS - 1), (float)(b - j * TM_SUB) / TM_SUB);
            float       row[4], slopeRow[4], dzdx, dzdy;

            for (k = 0; k < 4; k++) {
                row[k] = TM_Curve(&map[j + k][i], fu, &slopeRow[k]);
            }
            patch->h[v]    = TM_Curve(row, fv, &dzdy);
            dzdx           = TM_Curve(slopeRow, fv, NULL);
            patch->base[v] = TM_FlatHeight(map[j + 1][i + 1], map[j + 1][i + 2], map[j + 2][i + 1], map[j + 2][i + 2], fu, fv, (i + j) & 1);
            VectorSet(patch->n[v], -dzdx / TM_CELL_SIZE, -dzdy / TM_CELL_SIZE, 1.0f);
            VectorNormalize(patch->n[v]);
            low[v]  = -TM_MAX_DOWN;
            high[v] = TM_MAX_UP;
        }
    }

    // the ground's own edges, round a hole cut for a building and where the
    // terrain ends, stay where the brushwork that meets them expects them
    for (j = 0; j < TM_CELLS; j++) {
        for (i = 0; i < TM_CELLS; i++) {
            const int  mode = patch->mode[i][j];

            for (b = 0; b <= TM_SUB; b++) {
                for (a = 0; a <= TM_SUB; a++) {
                    const int      v     = (j * TM_SUB + b) * TM_SIDE + i * TM_SUB + a;
                    const qboolean upper = (i + j) & 1 ? a + b >= TM_SUB : b >= a;
                    const qboolean lower = (i + j) & 1 ? a + b <= TM_SUB : b <= a;

                    if ((upper && !TM_HasUpper(mode)) || (lower && !TM_HasLower(mode))) {
                        low[v] = high[v] = 0;
                    }
                }
            }
        }
    }
    for (a = 0; a < TM_SIDE; a++) {
        const int side[4]   = { a, (TM_SIDE - 1) * TM_SIDE + a, a * TM_SIDE, a * TM_SIDE + TM_SIDE - 1 };
        const int to[4][2]  = { { 0, -1 }, { 0, 1 }, { -1, 0 }, { 1, 0 } };

        for (k = 0; k < 4; k++) {
            if (TM_Neighbour(index, to[k][0], to[k][1]) < 0) {
                low[side[k]] = high[side[k]] = 0;
            }
        }
    }
}

/*
Something built is at this height over one of the ground's fine cells: ground
that was under it stays under it, and does not sink away from it either, and
ground that hid it goes on hiding it.
*/
static void TM_Hold(const vec3_t at, float *lows, float *highs, const int *grid, const int *next)
{
    const int gx = (int)floor(at[0] / TM_PATCH_SIZE) + 32, gy = (int)floor(at[1] / TM_PATCH_SIZE) + 32;
    int       index, a, b, da, db;

    if (gx < 0 || gx >= 64 || gy < 0 || gy >= 64) {
        return;
    }
    for (index = grid[gy * 64 + gx]; index >= 0; index = next[index]) {
        const cTerraPatchUnpacked_t *p     = &tr.world->terraPatches[index];
        const tmPatch_t             *patch = &tm.patches[index];
        const float                  fx = (at[0] - p->x0) / TM_STEP, fy = (at[1] - p->y0) / TM_STEP;
        float                        gap;

        a = Com_Clamp(0, TM_FINE - 1, floor(fx));
        b = Com_Clamp(0, TM_FINE - 1, floor(fy));
        gap = at[2] - (patch->base[b * TM_SIDE + a] * (1 - (fx - a)) + patch->base[b * TM_SIDE + a + 1] * (fx - a)) * (1 - (fy - b))
            - (patch->base[(b + 1) * TM_SIDE + a] * (1 - (fx - a)) + patch->base[(b + 1) * TM_SIDE + a + 1] * (fx - a)) * (fy - b);
        if (gap > TM_MAX_UP + 1.0f || gap < -(TM_MAX_DOWN + 1.0f)) {
            continue;
        }
        for (db = 0; db < 2; db++) {
            for (da = 0; da < 2; da++) {
                const int v = index * TM_SIDE * TM_SIDE + (b + db) * TM_SIDE + a + da;

                if (gap > -0.5f) {
                    highs[v] = Q_min(highs[v], Q_max(0.0f, gap - 0.5f));
                }
                lows[v] = Q_max(lows[v], Q_min(0.0f, gap + 0.5f));
            }
        }
    }
}

static void TM_HoldTriangle(const vec3_t a, const vec3_t b, const vec3_t c, float *lows, float *highs, const int *grid, const int *next)
{
    const float *p[3] = { a, b, c };
    float        step = TM_STEP * 0.5f, area;
    int          e, k, n, x, y;
    vec3_t       at;

    // its edges: the foot of a wall, a kerb
    for (e = 0; e < 3; e++) {
        const float *from = p[e], *to = p[(e + 1) % 3];

        n = (int)(sqrt(Square(to[0] - from[0]) + Square(to[1] - from[1])) / step) + 1;
        n = Q_min(n, 4096);
        for (k = 0; k <= n; k++) {
            VectorSubtract(to, from, at);
            VectorMA(from, (float)k / n, at, at);
            TM_Hold(at, lows, highs, grid, next);
        }
    }

    // and what lies between them: a road, a floor
    area = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
    if (fabs(area) < 1.0f) {
        return;
    }
    {
        const int x0 = (int)ceil(Q_min(a[0], Q_min(b[0], c[0])) / step), x1 = (int)floor(Q_max(a[0], Q_max(b[0], c[0])) / step);
        const int y0 = (int)ceil(Q_min(a[1], Q_min(b[1], c[1])) / step), y1 = (int)floor(Q_max(a[1], Q_max(b[1], c[1])) / step);

        // (the ground under a sky or a sea a map wide is not worth it)
        if ((float)(x1 - x0) * (y1 - y0) > 1024.0f * 1024.0f) {
            return;
        }
        for (y = y0; y <= y1; y++) {
            for (x = x0; x <= x1; x++) {
                const float px = x * step, py = y * step;
                const float wb = ((px - a[0]) * (c[1] - a[1]) - (py - a[1]) * (c[0] - a[0])) / area;
                const float wc = ((b[0] - a[0]) * (py - a[1]) - (b[1] - a[1]) * (px - a[0])) / area;

                if (wb < 0 || wc < 0 || wb + wc > 1) {
                    continue;
                }
                VectorSet(at, px, py, a[2] + (b[2] - a[2]) * wb + (c[2] - a[2]) * wc);
                TM_Hold(at, lows, highs, grid, next);
            }
        }
    }
}

// Whether a surface's box comes near the terrain at all
static qboolean TM_NearTerrain(const vec3_t mins, const vec3_t maxs, const int *grid, const int *next)
{
    int gx, gy, index;

    for (gy = Q_max(0, (int)floor(mins[1] / TM_PATCH_SIZE) + 32); gy <= Q_min(63, (int)floor(maxs[1] / TM_PATCH_SIZE) + 32); gy++) {
        for (gx = Q_max(0, (int)floor(mins[0] / TM_PATCH_SIZE) + 32); gx <= Q_min(63, (int)floor(maxs[0] / TM_PATCH_SIZE) + 32); gx++) {
            for (index = grid[gy * 64 + gx]; index >= 0; index = next[index]) {
                const cTerraPatchUnpacked_t *p = &tr.world->terraPatches[index];

                if (mins[2] <= p->z0 + p->zmax + 8 && maxs[2] >= p->z0 - 8) {
                    return qtrue;
                }
            }
        }
    }
    return qfalse;
}

// What was built on the ground holds it where the map has it
static void TM_HoldAtWorld(float *lows, float *highs, const int *grid, const int *next)
{
    int i, k;

    for (i = 0; i < tr.world->numWorldSurfaces; i++) {
        const msurface_t     *surf = &tr.world->surfaces[i];
        const srfBspSurface_t *srf = (const srfBspSurface_t *)surf->data;
        vec3_t                mins, maxs;

        if (srf->surfaceType != SF_FACE && srf->surfaceType != SF_GRID && srf->surfaceType != SF_TRIANGLES) {
            continue;
        }
        if (!surf->shader || surf->shader->isSky || surf->shader->isWater || (surf->shader->surfaceFlags & (SURF_NODRAW | SURF_SKY))) {
            continue;
        }
        ClearBounds(mins, maxs);
        for (k = 0; k < srf->numVerts; k++) {
            AddPointToBounds(srf->verts[k].xyz, mins, maxs);
        }
        if (!srf->numVerts || !TM_NearTerrain(mins, maxs, grid, next)) {
            continue;
        }
        for (k = 0; k + 2 < srf->numIndexes; k += 3) {
            TM_HoldTriangle(srf->verts[srf->indexes[k]].xyz, srf->verts[srf->indexes[k + 1]].xyz, srf->verts[srf->indexes[k + 2]].xyz,
                lows, highs, grid, next);
        }
    }

    // nor does it sink from under a barrel or a tree
    for (i = 0; i < tr.world->numStaticModels; i++) {
        const cStaticModelUnpacked_t *model = &tr.world->staticModels[i];
        int                           x, y;

        for (y = -2; y <= 2; y++) {
            for (x = -2; x <= 2; x++) {
                const float px = model->origin[0] + x * TM_STEP, py = model->origin[1] + y * TM_STEP;
                const int   gx = (int)floor(px / TM_PATCH_SIZE) + 32, gy = (int)floor(py / TM_PATCH_SIZE) + 32;
                int         index;

                if (gx < 0 || gx >= 64 || gy < 0 || gy >= 64) {
                    continue;
                }
                for (index = grid[gy * 64 + gx]; index >= 0; index = next[index]) {
                    const cTerraPatchUnpacked_t *p = &tr.world->terraPatches[index];
                    const int a = Com_Clamp(0, TM_FINE, (px - p->x0) / TM_STEP + 0.5f), b = Com_Clamp(0, TM_FINE, (py - p->y0) / TM_STEP + 0.5f);
                    const int v = b * TM_SIDE + a;

                    if (fabs(model->origin[2] - tm.patches[index].base[v]) < 32.0f) {
                        lows[index * TM_SIDE * TM_SIDE + v] = Q_max(lows[index * TM_SIDE * TM_SIDE + v], -0.5f);
                    }
                }
            }
        }
    }
}

// The curve, held to within its limits, gently: it eases up to them
static void TM_Limit(tmPatch_t *patch, const float *low, const float *high)
{
    int v;

    for (v = 0; v < TM_SIDE * TM_SIDE; v++) {
        const float off   = patch->h[v] - patch->base[v];
        const float limit = off < 0 ? low[v] : high[v];

        patch->h[v] = patch->base[v] + (limit ? limit * tanh(off / limit) : 0.0f);
    }
}

// Two patches' shared edge is one line and lit as one: both take the middle of
// what each made of it, which differs where only one has a neighbour further on
static void TM_Weld(const int *grid, const int *next)
{
    int index, k, pass;

    for (index = 0; index < tm.numPatches; index++) {
        const cTerraPatchUnpacked_t *p = &tr.world->terraPatches[index];

        for (k = 0; k < 4 * TM_FINE; k++) {
            const int side = k / TM_FINE, along = k % TM_FINE;
            const int a = side == 0 ? along : side == 1 ? TM_FINE : side == 2 ? TM_FINE - along : 0;
            const int b = side == 0 ? 0 : side == 1 ? along : side == 2 ? TM_FINE : TM_FINE - along;
            const float x = p->x0 + a * TM_STEP, y = p->y0 + b * TM_STEP;
            const float base = tm.patches[index].base[b * TM_SIDE + a];
            float     sum = 0;
            vec3_t    normal;
            int       count = 0, dx, dy;

            VectorClear(normal);
            for (pass = 0; pass < 2; pass++) {
                for (dy = -1; dy <= 0; dy++) {
                    for (dx = -1; dx <= 0; dx++) {
                        // the patches whose box holds the point, by the corners round it
                        const int gx = (int)floor((x + (dx ? -1 : 1)) / TM_PATCH_SIZE) + 32;
                        const int gy = (int)floor((y + (dy ? -1 : 1)) / TM_PATCH_SIZE) + 32;
                        int       other;

                        if (gx < 0 || gx >= 64 || gy < 0 || gy >= 64
                            || (dx && a % TM_FINE) || (dy && b % TM_FINE)) {
                            continue;
                        }
                        for (other = grid[gy * 64 + gx]; other >= 0; other = next[other]) {
                            const cTerraPatchUnpacked_t *q = &tr.world->terraPatches[other];
                            tmPatch_t                   *o = &tm.patches[other];
                            const int oa = (int)((x - q->x0) / TM_STEP), ob = (int)((y - q->y0) / TM_STEP);
                            const int v  = ob * TM_SIDE + oa;

                            if (oa < 0 || oa > TM_FINE || ob < 0 || ob > TM_FINE || fabs(o->base[v] - base) > 0.01f
                                || ((q->flags ^ p->flags) & TERPATCH_FLIP)) {
                                continue;
                            }
                            if (!pass) {
                                sum += o->h[v];
                                VectorAdd(normal, o->n[v], normal);
                                count++;
                            } else {
                                o->h[v] = sum / count;
                                VectorCopy(normal, o->n[v]);
                            }
                        }
                    }
                }
                if (!pass) {
                    VectorNormalize(normal);
                }
            }
        }
    }
}

/*
=============
R_TerrainMeshHeight

The height of the ground that is drawn, at its finest
=============
*/
qboolean R_TerrainMeshHeight(int index, float x, float y, float *z)
{
    const cTerraPatchUnpacked_t *p;
    const float                 *h;
    float                        fx, fy;
    int                          a, b;

    if (!tm.active || index < 0 || index >= tm.numPatches) {
        return qfalse;
    }
    p  = &tr.world->terraPatches[index];
    fx = Com_Clamp(0, TM_FINE, (x - p->x0) / TM_STEP);
    fy = Com_Clamp(0, TM_FINE, (y - p->y0) / TM_STEP);
    a  = Q_min((int)fx, TM_FINE - 1);
    b  = Q_min((int)fy, TM_FINE - 1);
    h  = &tm.patches[index].h[b * TM_SIDE + a];
    *z = TM_FlatHeight(h[0], h[1], h[TM_SIDE], h[TM_SIDE + 1], fx - a, fy - b, (a / TM_SUB + b / TM_SUB) & 1);
    return qtrue;
}

/*
===============================================================================

THE TEXTURES

===============================================================================
*/

// Whether the texture of one runs on into the other, whole tiles apart
static qboolean TM_SameTexture(int from, int to, int dx, int dy)
{
    const cTerraPatchUnpacked_t *p = &tr.world->terraPatches[from], *q = &tr.world->terraPatches[to];
    const float                 *a[2], *b[2];
    int                          e, k;
    float                        off[2];

    if (Q_stricmp(p->shader->name, q->shader->name) || ((p->flags ^ q->flags) & TERPATCH_FLIP)) {
        return qfalse;
    }
    for (e = 0; e < 2; e++) {
        a[e] = dx ? p->texCoord[dx > 0][e] : p->texCoord[e][dy > 0];
        b[e] = dx ? q->texCoord[dx < 0][e] : q->texCoord[e][dy < 0];
    }
    for (k = 0; k < 2; k++) {
        // (across the edge too: a mirrored one meets itself at it)
        const float pa = dx ? p->texCoord[1][0][k] - p->texCoord[0][0][k] : p->texCoord[0][1][k] - p->texCoord[0][0][k];
        const float qa = dx ? q->texCoord[1][0][k] - q->texCoord[0][0][k] : q->texCoord[0][1][k] - q->texCoord[0][0][k];

        off[k] = floor(a[0][k] - b[0][k] + 0.5f);
        if (fabs(a[0][k] - b[0][k] - off[k]) > 0.02f || fabs(a[1][k] - b[1][k] - off[k]) > 0.02f || fabs(pa - qa) > 0.04f) {
            return qfalse;
        }
    }
    return qtrue;
}

static void TM_MakeIslands(void)
{
    int *stack = ri.Malloc(Q_max(1, tm.numPatches) * sizeof(int));
    int  i, k, n;

    for (i = 0; i < tm.numPatches; i++) {
        tm.patches[i].island = -1;
    }
    for (i = 0; i < tm.numPatches; i++) {
        tmIsland_t *island;

        if (tm.patches[i].island >= 0) {
            continue;
        }
        island         = &tm.islands[tm.numIslands];
        island->shader = tr.world->terraPatches[i].shader;
        // islands of one texture come one after another
        island->rank = tm.numIslands;
        for (k = 0; k < tm.numIslands; k++) {
            if (!Q_stricmp(tm.islands[k].shader->name, island->shader->name)) {
                island->rank = tm.islands[k].rank;
                break;
            }
        }
        n                    = 0;
        stack[n++]           = i;
        tm.patches[i].island = tm.numIslands;
        while (n) {
            static const int to[4][2] = { { 1, 0 }, { -1, 0 }, { 0, 1 }, { 0, -1 } };
            const int        at       = stack[--n];

            for (k = 0; k < 4; k++) {
                const int other = TM_Neighbour(at, to[k][0], to[k][1]);

                if (other >= 0 && tm.patches[other].island < 0 && TM_SameTexture(at, other, to[k][0], to[k][1])) {
                    tm.patches[other].island = tm.numIslands;
                    stack[n++]               = other;
                }
            }
        }
        tm.numIslands++;
    }
    ri.Free(stack);
}

// Whether the texture can be laid over another: lit in one pass, as the
// ground's are once the renderer has put their two stages together
static qboolean TM_CanBlend(const shader_t *shader)
{
    return shader && !shader->defaultShader && !shader->isSky && !shader->isWater && shader->sort == SS_OPAQUE && shader->numUnfoggedPasses == 1
        && shader->stages[0] && shader->stages[0]->glslShaderGroup == tr.lightallShader;
}

static int TM_BlendRadius(void)
{
    // in fine cells: half the band's width
    return r_terrainBlend->value > 0 ? (int)Com_Clamp(1, TM_FINE / 2, floor(r_terrainBlend->value / TM_STEP + 0.5f)) : 0;
}

// Paving, planks, bare rock: the loose ground next to it lies over its edge, and
// it does not run out over the ground. (A texture the map says nothing about is
// rock to the compiler, and so are some of grass and rubble: those go by name.)
static qboolean TM_IsHard(const shader_t *shader)
{
    static const char *const loose[] = {"grass", "grss", "rubble", "earth", "snow", "sand"};
    size_t                   i;

    if (shader->groundFlags & (SURF_GRASS | SURF_DIRT | SURF_SAND | SURF_MUD | SURF_GRAVEL | SURF_SNOW)) {
        return qfalse;
    }
    for (i = 0; i < ARRAY_LEN(loose); i++) {
        if (Q_stristr(shader->name, loose[i])) {
            return qfalse;
        }
    }
    return qtrue;
}

typedef struct {
    int   island;
    int   patch;  // of the island, whose texture is laid
    int   dx, dy; // where that is from here
    float dist;
    float weight[25];
} tmLayer_t;

/*
How much of the ground round each vertex of a cell is each island's: a box,
which makes of a straight edge a straight ramp across the band. Returns how
many there are, the lowest first.
*/
static int TM_CellLayers(int index, int ci, int cj, int radius, tmLayer_t *layers)
{
    int num = 0, dx, dy, a, b, i, k;

    if (!radius) {
        layers[0].island = tm.patches[index].island;
        layers[0].patch  = index;
        layers[0].dx = layers[0].dy = 0;
        for (k = 0; k < 25; k++) {
            layers[0].weight[k] = 1;
        }
        return 1;
    }
    for (dy = -1; dy <= 1; dy++) {
        for (dx = -1; dx <= 1; dx++) {
            const int   other = TM_Neighbour(index, dx, dy);
            float       w[25], total = 0;
            float       cx, cy, dist;
            tmLayer_t  *layer;

            if (other < 0 || ((tr.world->terraPatches[other].flags ^ tr.world->terraPatches[index].flags) & TERPATCH_FLIP)) {
                continue;
            }
            for (b = 0; b <= TM_SUB; b++) {
                for (a = 0; a <= TM_SUB; a++) {
                    const int va = ci * TM_SUB + a, vb = cj * TM_SUB + b;
                    const int ox = Q_min(va + radius, (dx + 1) * TM_FINE) - Q_max(va - radius, dx * TM_FINE);
                    const int oy = Q_min(vb + radius, (dy + 1) * TM_FINE) - Q_max(vb - radius, dy * TM_FINE);

                    w[b * 5 + a] = ox > 0 && oy > 0 ? (float)ox * oy : 0;
                    total += w[b * 5 + a];
                }
            }
            if (!total) {
                continue;
            }
            if (other != index && tm.patches[other].island != tm.patches[index].island
                && (!TM_CanBlend(tr.world->terraPatches[other].shader) || !TM_CanBlend(tr.world->terraPatches[index].shader))) {
                continue;
            }
            cx   = (ci + 0.5f) / TM_CELLS - (dx + 0.5f);
            cy   = (cj + 0.5f) / TM_CELLS - (dy + 0.5f);
            dist = Q_max(fabs(cx), fabs(cy));
            for (i = 0; i < num; i++) {
                if (layers[i].island == tm.patches[other].island) {
                    break;
                }
            }
            layer = &layers[i];
            if (i == num) {
                num++;
                Com_Memset(layer, 0, sizeof(*layer));
                layer->island = tm.patches[other].island;
                layer->dist   = 99999.0f;
            }
            if (dist < layer->dist) {
                layer->dist  = dist;
                layer->patch = other;
                layer->dx    = dx;
                layer->dy    = dy;
            }
            for (k = 0; k < 25; k++) {
                layer->weight[k] += w[k];
            }
        }
    }

    // where hard and loose meet the band is all on the hard one's side: its share
    // comes to nothing at its own edge, not past it
    for (k = 0; k < 25; k++) {
        float all = 0, hard = 0, left;

        for (i = 0; i < num; i++) {
            all += layers[i].weight[k];
            if (TM_IsHard(tm.islands[layers[i].island].shader)) {
                hard += layers[i].weight[k];
            }
        }
        if (hard <= 0 || hard >= all) {
            continue;
        }
        left = Q_max(0.0f, 2.0f * hard / all - 1.0f);
        for (i = 0; i < num; i++) {
            if (TM_IsHard(tm.islands[layers[i].island].shader)) {
                layers[i].weight[k] *= left / hard;
            } else {
                layers[i].weight[k] *= (1.0f - left) / (all - hard);
            }
        }
    }
    // (one with no share of this cell after that is not in it)
    for (i = 0; i < num;) {
        for (k = 0; k < 25 && layers[i].weight[k] <= 0; k++) {
        }
        if (k == 25) {
            layers[i] = layers[--num];
        } else {
            i++;
        }
    }

    for (i = 1; i < num; i++) {
        const tmLayer_t layer = layers[i];

        for (k = i - 1; k >= 0; k--) {
            const int order = tm.islands[layers[k].island].rank - tm.islands[layer.island].rank;

            if (order < 0 || (!order && layers[k].island < layer.island)) {
                break;
            }
            layers[k + 1] = layers[k];
        }
        layers[k + 1] = layer;
    }
    return num;
}

/*
Where a patch's texture is laid at a point of it or past its edge, and which way
it runs there. One laid once across the patch, or clamped, was made to end at
the edge: past it, it is mirrored, not begun again.
*/
static void TM_TexCoord(const cTerraPatchUnpacked_t *p, float u, float v, vec2_t st, vec4_t axes)
{
    const float *c00 = p->texCoord[0][0], *c10 = p->texCoord[1][0], *c01 = p->texCoord[0][1];
    float        su = 1, sv = 1;
    int          k;

    if (u < 0 || u > 1 || v < 0 || v > 1) {
        const shaderStage_t *stage   = p->shader->stages[0];
        const image_t       *image   = stage ? stage->bundle[0].image[0] : NULL;
        const qboolean       clamped = image && (image->flags & (IMGFLAG_CLAMPTOEDGE | IMGFLAG_CLAMPTOEDGE_S | IMGFLAG_CLAMPTOEDGE_T));
        const qboolean       onceU   = Q_max(fabs(c10[0] - c00[0]), fabs(c10[1] - c00[1])) < 1.05f;
        const qboolean       onceV   = Q_max(fabs(c01[0] - c00[0]), fabs(c01[1] - c00[1])) < 1.05f;

        if ((clamped || onceU) && (u < 0 || u > 1)) {
            u  = u < 0 ? -u : 2 - u;
            su = -1;
        }
        if ((clamped || onceV) && (v < 0 || v > 1)) {
            v  = v < 0 ? -v : 2 - v;
            sv = -1;
        }
    }
    for (k = 0; k < 2; k++) {
        // from the texture's first tile, which is all there is of a clamped one
        const float first = floor(Q_min(Q_min(c00[k], c10[k]), Q_min(c01[k], p->texCoord[1][1][k])) + 0.002f);

        st[k]       = c00[k] - first + (c10[k] - c00[k]) * u + (c01[k] - c00[k]) * v;
        axes[k]     = su * (c10[k] - c00[k]) / TM_PATCH_SIZE; // along x
        axes[2 + k] = sv * (c01[k] - c00[k]) / TM_PATCH_SIZE; // along y
    }
}

/*
===============================================================================

THE MESH

===============================================================================
*/

static tmBuildSurf_t *TM_BuildSurf(shader_t *shader, qboolean blend)
{
    int i;

    for (i = 0; i < tmb.numSurfs; i++) {
        if (tmb.surfs[i].shader == shader) {
            return &tmb.surfs[i];
        }
    }
    if (tmb.numSurfs == TM_MAX_SURFS) {
        return NULL;
    }
    tmb.surfs[i].shader = shader;
    tmb.surfs[i].blend  = blend;
    for (i = 0; i < TM_LODS; i++) {
        tmb.surfs[tmb.numSurfs].numIndexes[i] = 0;
    }
    return &tmb.surfs[tmb.numSurfs++];
}

static void TM_Triangle(tmBuildSurf_t *surf, int lod, int a, int b, int c, qboolean flip)
{
    glIndex_t *out;

    if (surf->numIndexes[lod] + 3 > surf->maxIndexes[lod]) {
        const int  size = Q_max(1536, surf->maxIndexes[lod] * 2);
        glIndex_t *more = ri.Malloc(size * sizeof(glIndex_t));

        if (surf->indexes[lod]) {
            Com_Memcpy(more, surf->indexes[lod], surf->numIndexes[lod] * sizeof(glIndex_t));
            ri.Free(surf->indexes[lod]);
        }
        surf->indexes[lod]    = more;
        surf->maxIndexes[lod] = size;
    }
    out    = &surf->indexes[lod][surf->numIndexes[lod]];
    out[0] = a;
    out[1] = flip ? c : b;
    out[2] = flip ? b : c;
    surf->numIndexes[lod] += 3;
}

static int TM_Vertex(int index, const cTerraPatchUnpacked_t *tex, int dx, int dy, int a, int b, float alpha, float drop)
{
    const cTerraPatchUnpacked_t *p     = &tr.world->terraPatches[index];
    const tmPatch_t             *patch = &tm.patches[index];
    const int                    v     = b * TM_SIDE + a;
    const float                  u = (float)a / TM_FINE, w = (float)b / TM_FINE;
    const float                  lmSize  = (float)(p->drawinfo.lmapSize - 1) / 128.0f;
    const float                  lmSizeS = tr.fatLightmapCols > 0 ? lmSize / tr.fatLightmapCols : lmSize;
    const float                  lmSizeT = tr.fatLightmapRows > 0 ? lmSize / tr.fatLightmapRows : lmSize;
    tmVert_t                    *out     = &tmb.verts[tmb.numVerts];
    vec4_t                       axes, tangent;
    vec3_t                       normal, sdir, tdir, bitangent;
    float                        det, dzdx, dzdy;

    VectorSet(out->xyz, p->x0 + a * TM_STEP, p->y0 + b * TM_STEP, patch->h[v] + drop);
    VectorCopy(patch->n[v], normal);
    R_VaoPackNormal(out->normal, normal);

    TM_TexCoord(tex, u - dx, w - dy, out->st, axes);
    dzdx = -normal[0] / Q_max(normal[2], 0.01f);
    dzdy = -normal[1] / Q_max(normal[2], 0.01f);
    det  = axes[0] * axes[3] - axes[2] * axes[1];
    if (fabs(det) > 1e-12f) {
        VectorSet(sdir, axes[3] / det, -axes[1] / det, 0);
        VectorSet(tdir, -axes[2] / det, axes[0] / det, 0);
        sdir[2] = dzdx * sdir[0] + dzdy * sdir[1];
        tdir[2] = dzdx * tdir[0] + dzdy * tdir[1];
    } else {
        VectorSet(sdir, 1, 0, dzdx);
        VectorSet(tdir, 0, 1, dzdy);
    }
    tangent[3] = R_CalcTangentSpace(tangent, bitangent, normal, sdir, tdir);
    R_VaoPackTangent(out->tangent, tangent);

    out->lm[0]    = p->s + lmSizeS * u;
    out->lm[1]    = p->t + lmSizeT * w;
    out->color[0] = out->color[1] = out->color[2] = 0xffff;
    out->color[3] = (unsigned short)(Com_Clamp(0, 1, alpha) * 65535.0f + 0.5f);
    return tmb.numVerts++;
}

// A cell's triangles from its 25 vertexes, at every LOD, less the ones the map
// has a hole for
static void TM_CellTriangles(tmBuildSurf_t *surf, const int *v, int ci, int cj, int mode, qboolean flip)
{
    int lod;

    for (lod = 0; lod < TM_LODS; lod++) {
        const int step = 1 << lod;
        int       a, b;

        for (b = 0; b < TM_SUB; b += step) {
            for (a = 0; a < TM_SUB; a += step) {
                const int v00 = v[b * 5 + a], v10 = v[b * 5 + a + step];
                const int v01 = v[(b + step) * 5 + a], v11 = v[(b + step) * 5 + a + step];

                if ((ci + cj) & 1) {
                    // split from the lower right to the upper left
                    // (a square on the cell's own diagonal has one of each)
                    if (a + b + step <= TM_SUB ? TM_HasLower(mode) : TM_HasUpper(mode)) {
                        TM_Triangle(surf, lod, v00, v01, v10, flip);
                    }
                    if (a + b + step >= TM_SUB ? TM_HasUpper(mode) : TM_HasLower(mode)) {
                        TM_Triangle(surf, lod, v11, v10, v01, flip);
                    }
                } else {
                    if (b >= a ? TM_HasUpper(mode) : TM_HasLower(mode)) {
                        TM_Triangle(surf, lod, v00, v01, v11, flip);
                    }
                    if (b <= a ? TM_HasLower(mode) : TM_HasUpper(mode)) {
                        TM_Triangle(surf, lod, v00, v11, v10, flip);
                    }
                }
            }
        }
    }
}

// The patch's edge hangs down a little where another meets it: with that one
// drawn coarser, or finer, there would be cracks to see through between them
static void TM_Skirts(tmBuildSurf_t *surf, int index, const tmLayer_t *layer, const int *v, int ci, int cj, qboolean flip)
{
    static const int to[4][2] = { { 0, -1 }, { 1, 0 }, { 0, 1 }, { -1, 0 } };
    const int        mode     = tm.patches[index].mode[ci][cj];
    int              side, k, lod;

    for (side = 0; side < 4; side++) {
        int top[5], low[5];

        if ((side == 0 && cj > 0) || (side == 1 && ci < TM_CELLS - 1) || (side == 2 && cj < TM_CELLS - 1) || (side == 3 && ci > 0)) {
            continue;
        }
        if (TM_Neighbour(index, to[side][0], to[side][1]) < 0 || !TM_HasUpper(mode) || !TM_HasLower(mode)) {
            continue;
        }
        for (k = 0; k <= TM_SUB; k++) {
            // round the cell against the clock, so that all four face out
            const int a = side == 0 ? k : side == 1 ? TM_SUB : side == 2 ? TM_SUB - k : 0;
            const int b = side == 0 ? 0 : side == 1 ? k : side == 2 ? TM_SUB : TM_SUB - k;

            top[k] = v[b * 5 + a];
            low[k] = TM_Vertex(index, &tr.world->terraPatches[layer->patch], layer->dx, layer->dy, ci * TM_SUB + a, cj * TM_SUB + b, 1,
                flip ? TM_SKIRT : -TM_SKIRT);
        }
        for (lod = 0; lod < TM_LODS; lod++) {
            const int step = 1 << lod;

            for (k = 0; k < TM_SUB; k += step) {
                TM_Triangle(surf, lod, top[k], top[k + step], low[k], flip);
                TM_Triangle(surf, lod, top[k + step], low[k + step], low[k], flip);
            }
        }
    }
}

static shader_t *TM_ShaderOnPage(int texPatch, int lightPatch)
{
    shader_t *shader = tr.world->terraPatches[texPatch].shader;
    const int page   = tr.world->terraPatches[lightPatch].shader->lightmapIndex;

    if (shader->lightmapIndex != page) {
        shader            = R_FindShader(shader->name, page, qtrue);
        shader->isTerrain = qtrue;
    }
    return shader;
}

static void TM_BuildPatch(int index, int radius)
{
    const cTerraPatchUnpacked_t *p     = &tr.world->terraPatches[index];
    const tmPatch_t             *patch = &tm.patches[index];
    const qboolean               flip  = (p->flags & TERPATCH_FLIP) != 0;
    tmLayer_t                    layers[TM_MAX_LAYERS];
    int                          a, b, ci, cj, i, k, num, v[25];

    tmb.numVerts = tmb.numSurfs = 0;

    for (b = 0; b < TM_SIDE; b++) {
        for (a = 0; a < TM_SIDE; a++) {
            TM_Vertex(index, p, 0, 0, a, b, 1, 0);
        }
    }

    for (cj = 0; cj < TM_CELLS; cj++) {
        for (ci = 0; ci < TM_CELLS; ci++) {
            const int mode = patch->mode[ci][cj];
            float     under[25];

            if (!mode) {
                continue;
            }
            num = TM_CellLayers(index, ci, cj, radius, layers);
            if (num > 1) {
                tm.numBlendCells++;
            }
            Com_Memset(under, 0, sizeof(under));

            for (i = 0; i < num; i++) {
                const tmLayer_t *layer  = &layers[i];
                shader_t        *shader = TM_ShaderOnPage(layer->patch, index);
                tmBuildSurf_t   *surf;

                if (i) {
                    shader = R_TerrainBlendShader(shader);
                }
                surf = TM_BuildSurf(shader, i > 0);
                if (!surf) {
                    continue;
                }
                for (k = 0; k < 25; k++) {
                    a = ci * TM_SUB + k % 5;
                    b = cj * TM_SUB + k / 5;
                    under[k] += layer->weight[k];
                    if (!i && layer->patch == index) {
                        v[k] = b * TM_SIDE + a;
                    } else {
                        v[k] = TM_Vertex(index, &tr.world->terraPatches[layer->patch], layer->dx, layer->dy, a, b,
                            !i ? 1.0f : under[k] > 0 ? layer->weight[k] / under[k] : 0.0f, 0);
                    }
                }
                TM_CellTriangles(surf, v, ci, cj, mode, flip);
                if (!i) {
                    TM_Skirts(surf, index, layer, v, ci, cj, flip);
                }
            }
        }
    }
}

// How far a LOD's ground is from the finest, at most
static void TM_LodErrors(int index)
{
    tmPatch_t *patch = &tm.patches[index];
    int        lod, a, b;

    for (lod = 1; lod < TM_LODS; lod++) {
        const int step = 1 << lod;

        patch->lodError[lod] = 0;
        for (b = 0; b < TM_SIDE; b++) {
            for (a = 0; a < TM_SIDE; a++) {
                const int    a0 = Q_min(a / step * step, TM_FINE - step), b0 = Q_min(b / step * step, TM_FINE - step);
                const float *h  = &patch->h[b0 * TM_SIDE + a0];
                const float  at = TM_FlatHeight(h[0], h[step], h[step * TM_SIDE], h[step * TM_SIDE + step],
                    (float)(a - a0) / step, (float)(b - b0) / step, (a0 / TM_SUB + b0 / TM_SUB) & 1);

                patch->lodError[lod] = Q_max(patch->lodError[lod], fabs(at - patch->h[b * TM_SIDE + a]));
            }
        }
    }
}

static void TM_SetAttrib(int index, int count, int type, int normalized, int offset)
{
    vaoAttrib_t *attrib = &tm.vao.attribs[index];

    attrib->enabled    = 1;
    attrib->count      = count;
    attrib->type       = type;
    attrib->normalized = normalized;
    attrib->stride     = sizeof(tmVert_t);
    attrib->offset     = offset;
}

/*
=============
R_TerrainMeshFree
=============
*/
void R_TerrainMeshFree(void)
{
    if (tm.vao.vao) {
        R_IssuePendingRenderCommands();
        if (glState.currentVao == &tm.vao) {
            R_BindNullVao();
        }
        qglDeleteVertexArrays(1, &tm.vao.vao);
        qglDeleteBuffers(1, &tm.vao.vertexesVBO);
        qglDeleteBuffers(1, &tm.vao.indexesIBO);
    }
    if (tm.patches) {
        ri.Free(tm.patches);
    }
    if (tm.islands) {
        ri.Free(tm.islands);
    }
    if (tm.surfs) {
        ri.Free(tm.surfs);
    }
    Com_Memset(&tm, 0, sizeof(tm));
}

/*
=============
R_TerrainMeshBuild

The map's terrain, once its surfaces and static models are there
=============
*/
void R_TerrainMeshBuild(void)
{
    static int grid[64 * 64];
    int       *next;
    float     *lows, *highs;
    double     start = R_MicroSeconds();
    int        i, j, k, pass, lod, radius;
    GLint      prevArray = 0;

    r_terrainSmooth = ri.Cvar_Get("r_terrainSmooth", "1", CVAR_ARCHIVE);
    ri.Cvar_SetDescription(r_terrainSmooth, "The ground is a smooth, curved surface with a fine mesh, not flat triangles of 64 units: 0 off (the original's), 1 on. Takes effect with the next map or ter_restart");
    r_terrainBlend = ri.Cvar_Get("r_terrainBlend", "64", CVAR_ARCHIVE);
    ri.Cvar_SetDescription(r_terrainBlend, "How far to either side of the line where two of the ground's textures meet they are blended, in units, in steps of 16: 0 a hard edge, up to 256. Needs r_terrainSmooth. Takes effect with the next map or ter_restart");
    r_terrainLodError = ri.Cvar_Get("r_terrainLodError", "0.75", CVAR_ARCHIVE);
    ri.Cvar_SetDescription(r_terrainLodError, "How many pixels the smooth ground may be off where it is drawn coarser far away (r_terrainSmooth): lower is finer, 0 always the finest");

    R_TerrainMeshFree();
    if (!r_terrainSmooth->integer || !tr.world || tr.world->numTerraPatches <= 0 || !glRefConfig.vertexArrayObject || !qglDrawElementsBaseVertex) {
        return;
    }

    tm.numPatches = tr.world->numTerraPatches;
    tm.patches    = ri.Malloc(tm.numPatches * sizeof(*tm.patches));
    tm.islands    = ri.Malloc(tm.numPatches * sizeof(*tm.islands));
    Com_Memset(tm.patches, 0, tm.numPatches * sizeof(*tm.patches));
    Com_Memset(tm.islands, 0, tm.numPatches * sizeof(*tm.islands));
    next  = ri.Malloc(tm.numPatches * sizeof(*next));
    lows  = ri.Malloc(tm.numPatches * TM_SIDE * TM_SIDE * sizeof(float));
    highs = ri.Malloc(tm.numPatches * TM_SIDE * TM_SIDE * sizeof(float));

    // the ground
    for (i = 0; i < 64 * 64; i++) {
        grid[i] = -1;
    }
    for (i = 0; i < tm.numPatches; i++) {
        const cTerraPatchUnpacked_t *p  = &tr.world->terraPatches[i];
        const int                    gx = (int)floor(p->x0 / TM_PATCH_SIZE) + 32, gy = (int)floor(p->y0 / TM_PATCH_SIZE) + 32;

        // (a patch lies on whole patches of the map in every map there is;
        // one that does not is found by nothing below, and left as it is)
        next[i] = -1;
        if (gx >= 0 && gx < 64 && gy >= 0 && gy < 64) {
            next[i]            = grid[gy * 64 + gx];
            grid[gy * 64 + gx] = i;
        }
        for (j = 0; j < TM_CELLS; j++) {
            for (k = 0; k < TM_CELLS; k++) {
                tm.patches[i].mode[k][j] = ri.CM_TerrainSquareType(i, k, j);
            }
        }
    }
    for (i = 0; i < tm.numPatches; i++) {
        TM_MakeCurve(i, &lows[i * TM_SIDE * TM_SIDE], &highs[i * TM_SIDE * TM_SIDE]);
    }
    TM_HoldAtWorld(lows, highs, grid, next);
    for (i = 0; i < tm.numPatches; i++) {
        TM_Limit(&tm.patches[i], &lows[i * TM_SIDE * TM_SIDE], &highs[i * TM_SIDE * TM_SIDE]);
    }
    TM_Weld(grid, next);
    ri.Free(next);
    ri.Free(lows);
    ri.Free(highs);

    for (i = 0; i < tm.numPatches; i++) {
        cTerraPatchUnpacked_t *p     = &tr.world->terraPatches[i];
        tmPatch_t             *patch = &tm.patches[i];

        TM_LodErrors(i);
        VectorSet(patch->bounds[0], p->x0, p->y0, 99999.0f);
        VectorSet(patch->bounds[1], p->x0 + TM_PATCH_SIZE, p->y0 + TM_PATCH_SIZE, -99999.0f);
        for (k = 0; k < TM_SIDE * TM_SIDE; k++) {
            patch->bounds[0][2] = Q_min(patch->bounds[0][2], patch->h[k]);
            patch->bounds[1][2] = Q_max(patch->bounds[1][2], patch->h[k]);
        }
        patch->bounds[0][2] -= TM_SKIRT;
        patch->bounds[1][2] += TM_SKIRT;
        patch->viewCount = -1;
        // what is baked for the ground is lit by the same normals
        for (k = 0; k < 81; k++) {
            R_VaoPackNormal(p->normals[k], patch->n[(k / 9) * TM_SUB * TM_SIDE + (k % 9) * TM_SUB]);
        }
    }

    // the textures, and the mesh: counted, then made
    TM_MakeIslands();
    radius       = TM_BlendRadius();
    tmb.verts    = ri.Malloc(TM_MAX_VERTS * sizeof(*tmb.verts));
    qglGetIntegerv(GL_ARRAY_BUFFER_BINDING, &prevArray);
    for (pass = 0; pass < 2; pass++) {
        int numVerts = 0, numIndexes = 0, numSurfs = 0;

        tm.numBlendCells = 0;
        for (i = 0; i < tm.numPatches; i++) {
            tmPatch_t *patch = &tm.patches[i];

            TM_BuildPatch(i, radius);
            if (pass) {
                patch->firstVert = numVerts;
                patch->firstSurf = numSurfs;
                patch->numSurfs  = tmb.numSurfs;
                qglBufferSubData(GL_ARRAY_BUFFER, numVerts * sizeof(tmVert_t), tmb.numVerts * sizeof(tmVert_t), tmb.verts);
            }
            for (k = 0; k < tmb.numSurfs; k++, numSurfs++) {
                for (lod = 0; lod < TM_LODS; lod++) {
                    if (pass) {
                        srfTerrainMesh_t *srf = &tm.surfs[numSurfs].lod[lod];

                        srf->surfaceType = SF_TERRAIN_MESH;
                        srf->firstIndex  = numIndexes;
                        srf->numIndexes  = tmb.surfs[k].numIndexes[lod];
                        srf->baseVertex  = numVerts;
                        srf->numVerts    = tmb.numVerts;
                        qglBufferSubData(GL_ELEMENT_ARRAY_BUFFER, numIndexes * sizeof(glIndex_t),
                            srf->numIndexes * sizeof(glIndex_t), tmb.surfs[k].indexes[lod]);
                    }
                    numIndexes += tmb.surfs[k].numIndexes[lod];
                }
                if (pass) {
                    tm.surfs[numSurfs].shader = tmb.surfs[k].shader;
                }
            }
            numVerts += tmb.numVerts;
        }
        if (!pass) {
            tm.numVerts   = numVerts;
            tm.numIndexes = numIndexes;
            tm.numSurfs   = numSurfs;
            tm.surfs      = ri.Malloc(Q_max(1, numSurfs) * sizeof(*tm.surfs));

            R_IssuePendingRenderCommands();
            Q_strncpyz(tm.vao.name, "terrainMesh_VAO", sizeof(tm.vao.name));
            tm.vao.vertexesSize = numVerts * sizeof(tmVert_t);
            tm.vao.indexesSize  = numIndexes * sizeof(glIndex_t);
            qglGenVertexArrays(1, &tm.vao.vao);
            qglBindVertexArray(tm.vao.vao);
            glState.currentVao = &tm.vao;
            qglGenBuffers(1, &tm.vao.indexesIBO);
            qglBindBuffer(GL_ELEMENT_ARRAY_BUFFER, tm.vao.indexesIBO);
            qglBufferData(GL_ELEMENT_ARRAY_BUFFER, tm.vao.indexesSize, NULL, GL_STATIC_DRAW);
            qglGenBuffers(1, &tm.vao.vertexesVBO);
            qglBindBuffer(GL_ARRAY_BUFFER, tm.vao.vertexesVBO);
            qglBufferData(GL_ARRAY_BUFFER, tm.vao.vertexesSize, NULL, GL_STATIC_DRAW);
        }
    }
    TM_SetAttrib(ATTR_INDEX_POSITION, 3, GL_FLOAT, GL_FALSE, offsetof(tmVert_t, xyz));
    TM_SetAttrib(ATTR_INDEX_NORMAL, 4, GL_SHORT, GL_TRUE, offsetof(tmVert_t, normal));
    TM_SetAttrib(ATTR_INDEX_TANGENT, 4, GL_SHORT, GL_TRUE, offsetof(tmVert_t, tangent));
    TM_SetAttrib(ATTR_INDEX_TEXCOORD, 2, GL_FLOAT, GL_FALSE, offsetof(tmVert_t, st));
    TM_SetAttrib(ATTR_INDEX_LIGHTCOORD, 2, GL_FLOAT, GL_FALSE, offsetof(tmVert_t, lm));
    TM_SetAttrib(ATTR_INDEX_COLOR, 4, GL_UNSIGNED_SHORT, GL_TRUE, offsetof(tmVert_t, color));
    Vao_SetVertexPointers(&tm.vao);
    R_BindNullVao();
    qglBindBuffer(GL_ARRAY_BUFFER, prevArray);
    GL_CheckErrors();

    ri.Free(tmb.verts);
    for (i = 0; i < TM_MAX_SURFS; i++) {
        for (lod = 0; lod < TM_LODS; lod++) {
            if (tmb.surfs[i].indexes[lod]) {
                ri.Free(tmb.surfs[i].indexes[lod]);
            }
        }
    }
    Com_Memset(&tmb, 0, sizeof(tmb));

    tm.active = qtrue;
    ri.Printf(PRINT_DEVELOPER, "Terrain mesh: %d patches, %d textures laid, %d vertexes, %d KB, %d cells blended, %.0f ms\n", tm.numPatches,
        tm.numIslands, tm.numVerts, (tm.vao.vertexesSize + tm.vao.indexesSize) / 1024, tm.numBlendCells, (R_MicroSeconds() - start) / 1000.0);
}

/*
===============================================================================

DRAWING

===============================================================================
*/

qboolean R_TerrainMeshActive(void)
{
    return tm.active;
}

void R_TerrainMeshMark(const cTerraPatchUnpacked_t *p)
{
    tm.patches[p - tr.world->terraPatches].viewCount = tr.viewCount;
}

static int TM_PatchLod(const tmPatch_t *patch)
{
    // (the same in the sun's views as in the view: the ground shadows itself
    // where the two differ. A lamp's shadow is kept from frame to frame, and
    // is drawn from the finest)
    static const float nearest[TM_LODS] = { 0, 1024.0f, 2560.0f };
    float              dist = 0, scale;
    int                k, lod;

    if (tr.viewParms.flags & (VPF_RTSTATIC | VPF_RTDYNAMIC | VPF_RTBAKED | VPF_RTSKY)) {
        return 0;
    }
    for (k = 0; k < 3; k++) {
        const float d = Q_max(Q_max(patch->bounds[0][k] - tr.refdef.vieworg[k], tr.refdef.vieworg[k] - patch->bounds[1][k]), 0.0f);

        dist += d * d;
    }
    dist  = sqrt(dist);
    scale = glConfig.vidHeight * 0.5f / tan(DEG2RAD(Com_Clamp(1, 170, tr.refdef.fov_y)) * 0.5f);
    for (lod = TM_LODS - 1; lod > 0; lod--) {
        if (dist >= nearest[lod] && patch->lodError[lod] * scale <= r_terrainLodError->value * dist) {
            return lod;
        }
    }
    return 0;
}

void R_TerrainMeshAddSurfaces(void)
{
    const qboolean depth = (tr.viewParms.flags & (VPF_DEPTHSHADOW | VPF_SHADOWMAP)) != 0;
    int            i, k;

    for (i = 0; i < tm.numPatches; i++) {
        tmPatch_t *patch = &tm.patches[i];
        int        dlight, lod;

        if (patch->viewCount != tr.viewCount || (!r_nocull->integer && R_CullBox(patch->bounds) == CULL_OUT)) {
            continue;
        }
        dlight = R_CheckDlightTerrain(&tr.world->terraPatches[i], (1 << (tr.refdef.num_dlights)) - 1);
        lod    = TM_PatchLod(patch);
        for (k = 0; k < patch->numSurfs; k++) {
            tmSurf_t *surf = &tm.surfs[patch->firstSurf + k];

            if (!surf->lod[lod].numIndexes || (depth && surf->shader->terrainBlend)) {
                continue;
            }
            surf->lod[lod].dlightBits = tr.world->terraPatches[i].drawinfo.dlightBits[0];
            R_AddDrawSurf((surfaceType_t *)&surf->lod[lod], surf->shader, 0, dlight, 0, 0);
        }
    }
}

void RB_SurfaceTerrainMesh(void *surface)
{
    const srfTerrainMesh_t *srf = (const srfTerrainMesh_t *)surface;

    // what is laid over the ground has the ground's own depth
    if (tess.shader->terrainBlend && backEnd.depthFill) {
        return;
    }
    if (tess.numIndexes && (!tess.terrainMesh || tm.batchSize == TM_MAX_BATCH)) {
        RB_EndSurface();
        RB_BeginSurface(tess.shader, tess.fogNum, tess.cubemapIndex);
    }
    if (!tess.terrainMesh) {
        tess.terrainMesh = qtrue;
        tess.terrain     = qtrue;
        tm.batchSize     = 0;
    }
    tess.dlightBits |= srf->dlightBits;
    tm.batch[tm.batchSize++] = srf;
    tess.numVertexes += srf->numVerts;
    tess.numIndexes += srf->numIndexes;
}

void RB_TerrainMeshBindVao(void)
{
    R_BindVao(&tm.vao);
}

// R_DrawElements for a batch of it: a draw for each patch, nothing set between
void RB_TerrainMeshDrawElements(void)
{
    int i;

    R_BindVao(&tm.vao);
    for (i = 0; i < tm.batchSize; i++) {
        const srfTerrainMesh_t *srf = tm.batch[i];

        qglDrawElementsBaseVertex(GL_TRIANGLES, srf->numIndexes, GL_INDEX_TYPE, BUFFER_OFFSET(srf->firstIndex * sizeof(glIndex_t)), srf->baseVertex);
    }
    backEnd.pc.c_drawCalls += tm.batchSize - 1;
}
