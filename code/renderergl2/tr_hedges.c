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

// tr_hedges.c -- leaves along the walls the maps have for hedges
//
// Added in OPM. A hedge in the maps is a curved patch or a brush's side with a
// picture of leaves on it, cut out along its top. This stands models of leaves
// along each (tools/flora/hedges.py, in the opm-trees pak): tall stretches of
// hedge a WIDTH of wall wide, of a few heights, scaled to the wall and turned to
// face as it does. The wall itself stays, the dark inside of the hedge.
//
// A field wall's top painted with leaves (the bocage's) gets leaves lying on it
// and hanging over its edges, low, for it is seen and shot over: caps.
//
// They are static models added after the map's own as it loads, so all that is
// a remade bush's is theirs: the wind, the far models, the shadows, the sun
// through the leaves, giving way to who brushes past, shaking in a blast. Only
// this renderer has them: the server and the client's props read the map's.
//
// models/static/opm_hedges.txt says which shaders are hedges and what models
// there are; without the pak, or with r_hedges 0, the walls are as they were.

#include "tr_local.h"

#define HEDGE_RULES       "models/static/opm_hedges.txt"
#define HEDGE_MAX_RULES   64
#define HEDGE_MAX_HEIGHTS 16
#define HEDGE_MAX         3000
#define HEDGE_MAX_TRIS    4096
#define HEDGE_STEPS       8    // rows of triangles across each 3x3 piece of a patch
#define HEDGE_CUTS        24   // places along a wall its foot and top are measured
#define HEDGE_MIN_LENGTH  40.0f
#define HEDGE_MIN_HEIGHT  72.0f

typedef struct {
    char  shader[MAX_QPATH];
    float share; // how much of the wall's height its picture's leaves fill; < 0: a wall's top
} hedgeRule_t;

typedef struct {
    vec3_t xyz[3];
} hedgeTri_t;

// where a wall is cut across: its foot and its top
typedef struct {
    vec3_t foot, top;
    float  along; // from the wall's start
} hedgeCut_t;

typedef struct {
    char   model[64];
    vec3_t origin, angles, light, out;
    float  scale;
    float  height;
    int    shape;
} hedge_t;

static struct {
    hedgeRule_t rules[HEDGE_MAX_RULES];
    int         numRules;
    int         heights[HEDGE_MAX_HEIGHTS];
    int         numHeights;
    char        shapes[16];
    float       width, capWidth;

    hedgeTri_t *tris;
    int         numTris;
    hedge_t    *found;
    int         numFound;
} hedges;

static cvar_t *r_hedges;

static void R_HedgeLerp(const vec3_t a, float f, const vec3_t b, vec3_t out)
{
    int k;

    for (k = 0; k < 3; k++) {
        out[k] = a[k] + (b[k] - a[k]) * f;
    }
}

void R_HedgesRegisterCvars(void)
{
    r_hedges = ri.Cvar_Get("r_hedges", "1", CVAR_ARCHIVE);
    ri.Cvar_SetDescription(r_hedges, "Leaves standing out from the maps' hedges, which are flat walls with a picture of leaves on them (0: the flat walls). Takes effect as a map loads.");
}

// 0 to 1, the same every load
static float R_HedgeRand(unsigned int *seed)
{
    *seed ^= *seed << 13;
    *seed ^= *seed >> 17;
    *seed ^= *seed << 5;
    return (*seed & 0xffff) / 65536.0f;
}

static qboolean R_HedgesReadRules(void)
{
    char       *text;
    const char *p, *token;

    hedges.numRules   = 0;
    hedges.numHeights = 0;
    hedges.shapes[0]  = 0;
    hedges.width      = 128.0f;
    hedges.capWidth   = 56.0f;

    if (ri.FS_ReadFileEx(HEDGE_RULES, (void **)&text, qtrue) <= 0 || !text) {
        return qfalse;
    }
    p = text;
    for (;;) {
        token = COM_ParseExt((char **)&p, qtrue);
        if (!token[0]) {
            break;
        }
        if (!Q_stricmp(token, "heights")) {
            while ((token = COM_ParseExt((char **)&p, qfalse))[0]) {
                if (hedges.numHeights < HEDGE_MAX_HEIGHTS && atoi(token) > 0) {
                    hedges.heights[hedges.numHeights++] = atoi(token);
                }
            }
        } else if (!Q_stricmp(token, "shapes")) {
            Q_strncpyz(hedges.shapes, COM_ParseExt((char **)&p, qfalse), sizeof(hedges.shapes));
        } else if (!Q_stricmp(token, "width")) {
            hedges.width = atof(COM_ParseExt((char **)&p, qfalse));
            hedges.width = Q_max(16.0f, hedges.width);
        } else if (!Q_stricmp(token, "capwidth")) {
            hedges.capWidth = atof(COM_ParseExt((char **)&p, qfalse));
            hedges.capWidth = Q_max(16.0f, hedges.capWidth);
        } else if (!Q_stricmp(token, "cap")) {
            token = COM_ParseExt((char **)&p, qfalse);
            if (hedges.numRules < HEDGE_MAX_RULES && token[0]) {
                Q_strncpyz(hedges.rules[hedges.numRules].shader, token, sizeof(hedges.rules[0].shader));
                hedges.rules[hedges.numRules++].share = -1.0f;
            }
        } else if (!Q_stricmp(token, "hedge")) {
            char  shader[MAX_QPATH];
            float share;

            Q_strncpyz(shader, COM_ParseExt((char **)&p, qfalse), sizeof(shader));
            share = atof(COM_ParseExt((char **)&p, qfalse));
            if (hedges.numRules < HEDGE_MAX_RULES && shader[0]) {
                hedgeRule_t *r = &hedges.rules[hedges.numRules++];

                Q_strncpyz(r->shader, shader, sizeof(r->shader));
                r->share = share > 0.0f ? Q_min(share, 1.5f) : 1.0f;
            }
        } else {
            ri.Printf(PRINT_WARNING, "%s: '%s' is not known\n", HEDGE_RULES, token);
            SkipRestOfLine((char **)&p);
        }
    }
    ri.FS_FreeFile(text);
    return hedges.numRules && hedges.numHeights && hedges.shapes[0];
}

// How much of its height the hedge's leaves fill, less than 0 for a wall's top, or 0:
// the shader is no hedge
static float R_HedgeShare(const char *shader)
{
    int i;

    for (i = 0; i < hedges.numRules; i++) {
        const char *name = hedges.rules[i].shader;
        const int   n    = strlen(name);

        if (n && name[n - 1] == '*' ? !Q_stricmpn(shader, name, n - 1) : !Q_stricmp(shader, name)) {
            return hedges.rules[i].share;
        }
    }
    return 0.0f;
}

static void R_HedgeTri(const vec3_t a, const vec3_t b, const vec3_t c)
{
    if (hedges.numTris < HEDGE_MAX_TRIS) {
        hedgeTri_t *t = &hedges.tris[hedges.numTris++];

        VectorCopy(a, t->xyz[0]);
        VectorCopy(b, t->xyz[1]);
        VectorCopy(c, t->xyz[2]);
    }
}

static void R_HedgeVert(const drawVert_t *in, vec3_t xyz)
{
    int k;

    for (k = 0; k < 3; k++) {
        xyz[k] = LittleFloat(in->xyz[k]);
    }
}

// a curved patch, its 3x3 pieces evaluated as the renderer does
static void R_HedgePatch(const drawVert_t *cp, int width, int height)
{
    vec3_t grid[HEDGE_STEPS + 1][HEDGE_STEPS + 1];
    int    px, py, a, b, i, j;

    for (py = 0; py + 2 < height; py += 2) {
        for (px = 0; px + 2 < width; px += 2) {
            for (b = 0; b <= HEDGE_STEPS; b++) {
                const float t = b / (float)HEDGE_STEPS;
                const float wt[3] = { (1 - t) * (1 - t), 2 * t * (1 - t), t * t };

                for (a = 0; a <= HEDGE_STEPS; a++) {
                    const float s = a / (float)HEDGE_STEPS;
                    const float ws[3] = { (1 - s) * (1 - s), 2 * s * (1 - s), s * s };

                    VectorClear(grid[b][a]);
                    for (j = 0; j < 3; j++) {
                        for (i = 0; i < 3; i++) {
                            vec3_t c;

                            R_HedgeVert(&cp[(py + j) * width + px + i], c);
                            VectorMA(grid[b][a], ws[i] * wt[j], c, grid[b][a]);
                        }
                    }
                }
            }
            for (b = 0; b < HEDGE_STEPS; b++) {
                for (a = 0; a < HEDGE_STEPS; a++) {
                    R_HedgeTri(grid[b][a], grid[b][a + 1], grid[b + 1][a + 1]);
                    R_HedgeTri(grid[b][a], grid[b + 1][a + 1], grid[b + 1][a]);
                }
            }
        }
    }
}

// The wall cut by the upright plane at `at` along `dir`: its least and most along
// `axis` (up: its foot and its top)
static qboolean R_HedgeCut(const vec3_t dir, float at, const vec3_t axis, hedgeCut_t *cut)
{
    qboolean any = qfalse;
    int      i, k;

    for (i = 0; i < hedges.numTris; i++) {
        const hedgeTri_t *t = &hedges.tris[i];
        float             d[3];

        for (k = 0; k < 3; k++) {
            d[k] = DotProduct(t->xyz[k], dir) - at;
        }
        for (k = 0; k < 3; k++) {
            const int n = (k + 1) % 3;
            vec3_t    p;
            float     f;

            if ((d[k] < 0.0f) == (d[n] < 0.0f)) {
                continue;
            }
            f = d[k] / (d[k] - d[n]);
            R_HedgeLerp(t->xyz[k], f, t->xyz[n], p);
            if (!any || DotProduct(p, axis) < DotProduct(cut->foot, axis)) {
                VectorCopy(p, cut->foot);
            }
            if (!any || DotProduct(p, axis) > DotProduct(cut->top, axis)) {
                VectorCopy(p, cut->top);
            }
            any = qtrue;
        }
    }
    return any;
}

// One stretch of hedge: from foot to top of the wall there, facing `out`
static void R_HedgeAdd(const vec3_t foot, const vec3_t top, const vec3_t out, float width, float share, int room)
{
    hedge_t *h;
    vec3_t   start, end, up;
    trace_t  trace;
    float    height, lean, best = 0.0f, ground;
    int      i, model = 0, shape;
    unsigned int seed;

    if (hedges.numFound >= HEDGE_MAX || hedges.numFound >= room) {
        return;
    }

    // out in front of it, at two heights: a side that nobody sees, against the
    // ground or another wall, has none
    height = top[2] - foot[2];
    R_HedgeLerp(foot, 0.75f, top, start);
    VectorMA(start, 28.0f, out, start);
    VectorCopy(start, end);
    end[2] = foot[2];
    ri.CM_BoxTrace(&trace, start, end, vec3_origin, vec3_origin, 0, CONTENTS_SOLID, qfalse);
    if (trace.startsolid || trace.allsolid) {
        return;
    }
    // the ground before it, which many a wall goes down into
    ground = trace.fraction < 1.0f ? trace.endpos[2] - 4.0f : foot[2];
    ground = Q_max(ground, foot[2]);
    height = (top[2] - ground) * share;
    if (height < HEDGE_MIN_HEIGHT) {
        return;
    }

    // one there already, facing the same way (a wall drawn twice, or cut in two)
    for (i = 0; i < hedges.numFound; i++) {
        const hedge_t *o = &hedges.found[i];

        if (Square(o->origin[0] - foot[0]) + Square(o->origin[1] - foot[1]) < Square(width * 0.35f)
            && DotProduct(o->out, out) > 0.5f && ground < o->origin[2] + o->height && ground + height > o->origin[2]) {
            return;
        }
    }

    h    = &hedges.found[hedges.numFound];
    seed = (unsigned int)((int)foot[0] * 73856093) ^ (unsigned int)((int)foot[1] * 19349663) ^ (unsigned int)(hedges.numFound + 1) * 83492791u;

    // No two alike side by side, or a long hedge reads as a pattern from afar.
    // Its height: the whole hedge rising and falling, and each stretch its own
    {
        const float wave = sin(foot[0] * 0.0083f + foot[1] * 0.0061f) + sin(foot[0] * 0.0031f - foot[1] * 0.0127f + 1.7f);

        height *= 1.02f + 0.035f * wave + 0.07f * (R_HedgeRand(&seed) - 0.35f);
    }
    // of the models that would do, scaled, any (so its lumps are larger or
    // smaller than the next one's), and a shape none of the last few has
    for (i = 0; i < hedges.numHeights; i++) {
        const float ratio = height / hedges.heights[i];
        const float off   = fabs(log(ratio)) - (ratio > 0.76f && ratio < 1.36f ? 0.5f * R_HedgeRand(&seed) : 0.0f);

        if (!i || off < best) {
            best  = off;
            model = i;
        }
    }
    {
        const int numShapes = strlen(hedges.shapes);
        int       tries;

        shape = (int)(R_HedgeRand(&seed) * numShapes) % numShapes;
        for (tries = 0; tries < numShapes; tries++, shape = (shape + 1) % numShapes) {
            for (i = Q_max(0, hedges.numFound - 3); i < hedges.numFound && hedges.found[i].shape != shape; i++) {
            }
            if (i == hedges.numFound) {
                break;
            }
        }
    }
    hedges.numFound++;
    h->shape = shape;

    // the wall goes on under the ground: the foot is where it comes out
    R_HedgeLerp(foot, Com_Clamp(0.0f, 1.0f, (ground - foot[2]) / Q_max(top[2] - foot[2], 1.0f)), top, h->origin);
    h->origin[2] = ground;
    // a little farther out or in
    VectorMA(h->origin, 12.0f * R_HedgeRand(&seed) - 5.0f, out, h->origin);
    // (low walls are as wide a stretch as the tall: never thinner than what it covers)
    h->scale  = Com_Clamp(width / hedges.width * 0.9f, 2.0f, height / hedges.heights[model]);
    h->height = hedges.heights[model] * h->scale;
    VectorCopy(out, h->out);

    VectorSubtract(top, foot, up);
    VectorNormalize(up);
    lean = Com_Clamp(-0.35f, 0.35f, DotProduct(up, out));
    // along the wall is its forward, out of it its left (AngleVectorsLeft)
    h->angles[PITCH] = 0.0f;
    h->angles[YAW]   = RAD2DEG(atan2(-out[0], out[1])) + 14.0f * (R_HedgeRand(&seed) - 0.5f);
    h->angles[ROLL]  = -RAD2DEG(asin(lean));

    VectorMA(h->origin, 56.0f, out, h->light);
    h->light[2] += Q_min(height * 0.5f, 120.0f);

    Com_sprintf(h->model, sizeof(h->model), "static/bush_hedge_%d%c.tik", hedges.heights[model],
        hedges.shapes[shape]);
}

// A wall's triangles, gathered: stretches of hedge stood along it
static void R_HedgeWall(const vec3_t facing, float share, qboolean bothSides, int room)
{
    hedgeCut_t cuts[HEDGE_CUTS];
    const vec3_t up = { 0.0f, 0.0f, 1.0f };
    vec3_t     out, dir;
    float      lo = 0.0f, hi = 0.0f, width;
    int        i, k, n, side, numCuts = 0;

    VectorCopy(facing, out);
    out[2] = 0.0f;
    if (!hedges.numTris || fabs(facing[2]) > 0.75f || VectorNormalize(out) < 0.1f) {
        return; // (a hedge's top)
    }
    VectorSet(dir, out[1], -out[0], 0.0f);

    for (i = 0; i < hedges.numTris; i++) {
        for (k = 0; k < 3; k++) {
            const float d = DotProduct(hedges.tris[i].xyz[k], dir);

            lo = (!i && !k) ? d : Q_min(lo, d);
            hi = (!i && !k) ? d : Q_max(hi, d);
        }
    }
    if (hi - lo < HEDGE_MIN_LENGTH) {
        return;
    }

    for (i = 0; i < HEDGE_CUTS; i++) {
        if (!R_HedgeCut(dir, lo + (hi - lo) * (0.004f + 0.992f * i / (HEDGE_CUTS - 1)), up, &cuts[numCuts])) {
            continue;
        }
        cuts[numCuts].along = 0.0f;
        if (numCuts) {
            const float dx = cuts[numCuts].foot[0] - cuts[numCuts - 1].foot[0];
            const float dy = cuts[numCuts].foot[1] - cuts[numCuts - 1].foot[1];

            cuts[numCuts].along = cuts[numCuts - 1].along + sqrt(dx * dx + dy * dy);
        }
        numCuts++;
    }
    if (numCuts < 2 || cuts[numCuts - 1].along < HEDGE_MIN_LENGTH) {
        return;
    }

    n     = Q_max(1, (int)(cuts[numCuts - 1].along / hedges.width + 0.5f));
    width = cuts[numCuts - 1].along / n;
    for (i = 0; i < n; i++) {
        // (off the even beat, by up to a sixth of a stretch)
        const float at = (i + 0.5f + (sin(cuts[0].foot[0] + cuts[0].foot[1] * 1.7f + i * 2.399f) * 0.16f)) * width;
        vec3_t      foot, top, face;
        float       f;

        for (k = 0; k < numCuts - 2 && cuts[k + 1].along < at; k++) {
        }
        f = Com_Clamp(0.0f, 1.0f, (at - cuts[k].along) / Q_max(cuts[k + 1].along - cuts[k].along, 0.01f));
        R_HedgeLerp(cuts[k].foot, f, cuts[k + 1].foot, foot);
        R_HedgeLerp(cuts[k].top, f, cuts[k + 1].top, top);
        if (top[2] - foot[2] < HEDGE_MIN_HEIGHT) {
            continue;
        }

        // square to the wall there: between the cuts half a stretch to either side
        {
            const int from = Q_max(0, k - 2), to = Q_min(numCuts - 1, k + 3);
            vec3_t    run;

            VectorSubtract(cuts[to].foot, cuts[from].foot, run);
            VectorSet(face, -run[1], run[0], 0.0f);
            if (VectorNormalize(face) < 0.1f) {
                VectorCopy(out, face);
            }
        }
        for (side = 0; side < (bothSides ? 2 : 1); side++) {
            R_HedgeAdd(foot, top, face, width, share, room);
            VectorNegate(face, face);
        }
    }
}

// A wall's top, a long narrow strip of triangles: caps laid along its middle
static void R_HedgeCap(int room)
{
    vec3_t dir = { 0, 0, 0 }, side, e;
    float  longest = 0.0f, lo = 0.0f, hi = 0.0f;
    int    i, k, n;

    // the way it runs: its longest edge's (a quad's diagonal is near enough, for
    // what lies on it follows the middle of each cut)
    for (i = 0; i < hedges.numTris; i++) {
        for (k = 0; k < 3; k++) {
            const float *a = hedges.tris[i].xyz[k], *b = hedges.tris[i].xyz[(k + 1) % 3];
            float        len;

            VectorSet(e, b[0] - a[0], b[1] - a[1], 0.0f);
            len = VectorNormalize(e);
            if (len > longest) {
                longest = len;
                VectorCopy(e, dir);
            }
        }
    }
    if (longest < 12.0f) {
        return;
    }
    VectorSet(side, -dir[1], dir[0], 0.0f);
    for (i = 0; i < hedges.numTris; i++) {
        for (k = 0; k < 3; k++) {
            const float d = DotProduct(hedges.tris[i].xyz[k], dir);

            lo = (!i && !k) ? d : Q_min(lo, d);
            hi = (!i && !k) ? d : Q_max(hi, d);
        }
    }

    n = Q_max(1, (int)((hi - lo) / hedges.capWidth + 0.5f));
    for (i = 0; i < n && hedges.numFound < HEDGE_MAX && hedges.numFound < room; i++) {
        const float  step = (hi - lo) / n;
        hedge_t     *h = &hedges.found[hedges.numFound];
        hedgeCut_t   at, from, to;
        vec3_t       run, start, end;
        trace_t      trace;
        unsigned int seed;

        if (!R_HedgeCut(dir, lo + (i + 0.5f) * step, side, &at) || !R_HedgeCut(dir, lo + (i + 0.2f) * step, side, &from)
            || !R_HedgeCut(dir, lo + (i + 0.8f) * step, side, &to)) {
            continue;
        }
        R_HedgeLerp(at.foot, 0.5f, at.top, h->origin);
        // the other half of a strip in two triangles lays none on the first's
        for (k = 0; k < hedges.numFound; k++) {
            if (DistanceSquared(hedges.found[k].origin, h->origin) < Square(15.0f)) {
                break;
            }
        }
        if (k < hedges.numFound) {
            continue;
        }
        // under something solid: not seen
        VectorCopy(h->origin, start);
        VectorCopy(h->origin, end);
        start[2] += 12.0f;
        end[2] += 13.0f;
        ri.CM_BoxTrace(&trace, start, end, vec3_origin, vec3_origin, 0, CONTENTS_SOLID, qfalse);
        if (trace.startsolid || trace.allsolid) {
            continue;
        }

        seed = (unsigned int)((int)h->origin[0] * 73856093) ^ (unsigned int)((int)h->origin[1] * 19349663) ^ (unsigned int)(hedges.numFound + 1) * 83492791u;
        R_HedgeRand(&seed);
        for (k = 0; k < 3; k++) {
            run[k] = (to.foot[k] + to.top[k] - from.foot[k] - from.top[k]) * 0.5f;
        }
        if (VectorNormalize(run) < 1.0f) {
            continue;
        }
        if (R_HedgeRand(&seed) < 0.5f) { // (either way round)
            VectorNegate(run, run);
        }
        h->angles[PITCH] = -RAD2DEG(asin(Com_Clamp(-1.0f, 1.0f, run[2])));
        h->angles[YAW]   = RAD2DEG(atan2(run[1], run[0]));
        h->angles[ROLL]  = 0.0f;
        h->scale         = 0.88f + 0.27f * R_HedgeRand(&seed);
        h->height        = 14.0f;
        h->shape         = (int)(R_HedgeRand(&seed) * strlen(hedges.shapes)) % (int)strlen(hedges.shapes);
        VectorSet(h->out, 0.0f, 0.0f, 1.0f);
        VectorCopy(h->origin, h->light);
        h->light[2] += 24.0f;
        Com_sprintf(h->model, sizeof(h->model), "static/bush_hedgecap_%c.tik", hedges.shapes[h->shape]);
        hedges.numFound++;
    }
}

/*
================
R_HedgesFind

The hedges of a map being loaded, kept for R_HedgesTake: how many static models
they are, no more than room.
================
*/
int R_HedgesFind(const byte *fileBase, dheader_t *header, int room)
{
    const lump_t     *shaderLump = Q_GetLumpByVersion(header, LUMP_SHADERS);
    const lump_t     *surfLump   = Q_GetLumpByVersion(header, LUMP_SURFACES);
    const lump_t     *vertLump   = Q_GetLumpByVersion(header, LUMP_DRAWVERTS);
    const lump_t     *indexLump  = Q_GetLumpByVersion(header, LUMP_DRAWINDEXES);
    const dshader_t  *dshaders   = (const dshader_t *)(fileBase + shaderLump->fileofs);
    const dsurface_t *dsurfs     = (const dsurface_t *)(fileBase + surfLump->fileofs);
    const drawVert_t *dverts     = (const drawVert_t *)(fileBase + vertLump->fileofs);
    const int        *dindexes   = (const int *)(fileBase + indexLump->fileofs);
    const int         numShaders = shaderLump->filelen / sizeof(dshader_t);
    const int         numSurfs   = surfLump->filelen / sizeof(dsurface_t);
    const int         numVerts   = vertLump->filelen / sizeof(drawVert_t);
    const int         numIndexes = indexLump->filelen / sizeof(int);
    int               i, j, k, walls = 0;

    if (hedges.found) {
        ri.Free(hedges.found);
        hedges.found = NULL;
    }
    hedges.numFound = 0;
    // (they are drawn from the card, as the remade bushes are)
    if (!r_hedges->integer || room <= 0 || !glRefConfig.vertexArrayObject || !R_HedgesReadRules()) {
        return 0;
    }

    hedges.found = ri.Malloc(HEDGE_MAX * sizeof(hedge_t));
    hedges.tris  = ri.Malloc(HEDGE_MAX_TRIS * sizeof(hedgeTri_t));

    for (i = 0; i < numSurfs; i++) {
        const dsurface_t *ds         = &dsurfs[i];
        const int         type       = LittleLong(ds->surfaceType);
        const int         shaderNum  = LittleLong(ds->shaderNum);
        const int         firstVert  = LittleLong(ds->firstVert);
        const int         nVerts     = LittleLong(ds->numVerts);
        const int         firstIndex = LittleLong(ds->firstIndex);
        const int         nIndexes   = LittleLong(ds->numIndexes);
        const drawVert_t *v          = &dverts[firstVert];
        vec3_t            facing;
        float             share;

        if (shaderNum < 0 || shaderNum >= numShaders || firstVert < 0 || nVerts < 3 || firstVert + nVerts > numVerts
            || (type != MST_PLANAR && type != MST_PATCH && type != MST_TRIANGLE_SOUP)) {
            continue;
        }
        share = R_HedgeShare(dshaders[shaderNum].shader);
        if (share == 0.0f) {
            continue;
        }

        hedges.numTris = 0;
        VectorClear(facing);
        for (j = 0; j < nVerts; j++) {
            for (k = 0; k < 3; k++) {
                facing[k] += LittleFloat(v[j].normal[k]);
            }
        }
        if (VectorNormalize(facing) < 0.01f) {
            continue;
        }
        if (type == MST_PATCH) {
            const int w = LittleLong(ds->patchWidth), h = LittleLong(ds->patchHeight);

            if (w < 3 || h < 3 || !(w & 1) || !(h & 1) || w * h > nVerts) {
                continue;
            }
            R_HedgePatch(v, w, h);
        } else {
            if (firstIndex < 0 || firstIndex + nIndexes > numIndexes) {
                continue;
            }
            for (j = 0; j + 2 < nIndexes; j += 3) {
                vec3_t p[3];

                for (k = 0; k < 3; k++) {
                    const int idx = LittleLong(dindexes[firstIndex + j + k]);

                    if (idx < 0 || idx >= nVerts) {
                        break;
                    }
                    R_HedgeVert(&v[idx], p[k]);
                }
                if (k == 3) {
                    R_HedgeTri(p[0], p[1], p[2]);
                }
            }
        }
        walls++;
        if (share < 0.0f) {
            if (facing[2] > 0.6f) {
                R_HedgeCap(room);
            }
            continue;
        }
        // (one drawn from both sides has leaves on both)
        R_HedgeWall(facing, share, R_FindShader(dshaders[shaderNum].shader, LIGHTMAP_NONE, qtrue)->cullType == CT_TWO_SIDED, room);
    }

    ri.Free(hedges.tris);
    hedges.tris = NULL;

    if (walls) {
        ri.Printf(PRINT_DEVELOPER, "R_HedgesFind: %d hedge walls, %d stretches of leaves\n", walls, hedges.numFound);
    }
    return hedges.numFound;
}

// The hedges found, as static models
void R_HedgesTake(cStaticModelUnpacked_t *out)
{
    int i;

    for (i = 0; i < hedges.numFound; i++, out++) {
        const hedge_t *h = &hedges.found[i];

        Com_Memset(out, 0, sizeof(*out));
        Q_strncpyz(out->model, h->model, sizeof(out->model));
        VectorCopy(h->origin, out->origin);
        VectorCopy(h->angles, out->angles);
        VectorCopy(h->light, out->hedgeLight);
        out->scale = h->scale;
        out->hedge = qtrue; // (no colours of the map's for its vertexes: the light grid's)
    }
    if (hedges.found) {
        ri.Free(hedges.found);
        hedges.found = NULL;
    }
    hedges.numFound = 0;
}
