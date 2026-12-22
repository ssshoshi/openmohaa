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


// tr_wires.c -- the maps' overhead wires, as wires
//
// Added in OPM. The wires between telephone poles are strips of a picture with
// two wires on it (ge_wires_para), or a flat card with three hanging ones
// painted on (wires3_barn): from below or from the side they are ribbons. Each
// wire on them is found as the map loads and is drawn in place of the strip as
// a thin line of its own, face on to the eye wherever it is, as the cords of the
// hanging lamps are (cg_physics_props.cpp).
//
// They hang still from their ends and swing about the line between them, the
// slower the deeper they hang, on the map's wind and its gusts (tr_atmos.c);
// a blast near by sets them swinging. Those under a roof do not feel the wind.
//
// Only strips that hang are taken. The same picture is the conduit along walls
// and ceilings: straight, or bent round corners, and left as it is.

#include "tr_local.h"

#define WIRE_MAX_POINTS 128   // along one, over every piece of its strip
#define WIRE_MAX        12    // on one strip
#define WIRE_STEPS      8     // points to a piece of a strip
#define WIRE_RADIUS     0.45f // half its thickness
#define WIRE_MAX_SWING  0.7f  // radians
#define WIRE_GRAVITY    386.0f

typedef struct {
    int     numPoints;
    vec3_t *points;
    vec3_t  start, along; // the line between its ends, which it swings about
    float   length, sag;
    float   phase;
} wire_t;

typedef struct {
    surfaceType_t surfaceType;
    int           numWires;
    wire_t       *wires;
    vec3_t        mid;
    qboolean      looked; // for what is above it, and its light
    qboolean      outdoors;
    float         shade;
} srfWires_t;

typedef struct {
    vec3_t xyz;
    float  st[2];
} wireVert_t;

// being gathered from a strip
static struct {
    int    numWires;
    int    numPoints[WIRE_MAX];
    vec3_t points[WIRE_MAX][WIRE_MAX_POINTS];
} found;

// where the three wires of wires3_barn are, down the picture, at each
// sixteenth of its way along
static const float cardWires[3][17] = {
    {0.307f, 0.371f, 0.428f, 0.477f, 0.516f, 0.549f, 0.572f, 0.588f, 0.596f, 0.596f, 0.588f, 0.568f, 0.541f, 0.500f, 0.449f, 0.383f, 0.305f},
    {0.375f, 0.439f, 0.490f, 0.545f, 0.584f, 0.615f, 0.639f, 0.654f, 0.662f, 0.662f, 0.654f, 0.635f, 0.605f, 0.568f, 0.510f, 0.447f, 0.367f},
    {0.307f, 0.400f, 0.482f, 0.545f, 0.602f, 0.646f, 0.680f, 0.701f, 0.711f, 0.709f, 0.695f, 0.668f, 0.625f, 0.568f, 0.502f, 0.408f, 0.305f},
};

// and the two of ge_wires_para
static const float stripWires[2] = {0.094f, 0.594f};

static cvar_t *r_wires;

void R_WiresRegisterCvars(void)
{
    r_wires = ri.Cvar_Get("r_wires", "1", CVAR_ARCHIVE);
    ri.Cvar_SetDescription(r_wires, "The wires hung between poles and houses as thin wires that sway in the wind (0: the maps' flat strips with a picture of wires). Takes effect as a map loads.");
}

static void R_WirePatchPoint(const drawVert_t *cp, int width, int height, float u, float v, wireVert_t *out)
{
    const int px = Q_min((int)u, (width - 1) / 2 - 1), py = Q_min((int)v, (height - 1) / 2 - 1);
    const float s = u - px, t = v - py;
    const float bs[3] = {(1 - s) * (1 - s), 2 * s * (1 - s), s * s};
    const float bt[3] = {(1 - t) * (1 - t), 2 * t * (1 - t), t * t};
    int         i, j, k;

    Com_Memset(out, 0, sizeof(*out));
    for (j = 0; j < 3; j++) {
        for (i = 0; i < 3; i++) {
            const drawVert_t *c = &cp[(py * 2 + j) * width + px * 2 + i];
            const float       w = bs[i] * bt[j];

            for (k = 0; k < 3; k++) {
                out->xyz[k] += LittleFloat(c->xyz[k]) * w;
            }
            out->st[0] += LittleFloat(c->st[0]) * w;
            out->st[1] += LittleFloat(c->st[1]) * w;
        }
    }
}

/*
A wire from its points: kept if it hangs, and cut in two where something holds
it up (a strip laid over several poles).
*/
static void R_WireTake(vec3_t *p, int num)
{
    int first = 0, i, k;

    for (i = 1; i < num; i++) {
        vec3_t   chord, side;
        float    length, flat, sag = 0.0f;
        qboolean bent = qfalse;

        if (i < num - 1) {
            const float a = Q_max(1.0f, sqrt(Square(p[i][0] - p[i - 1][0]) + Square(p[i][1] - p[i - 1][1])));
            const float b = Q_max(1.0f, sqrt(Square(p[i + 1][0] - p[i][0]) + Square(p[i + 1][1] - p[i][1])));

            // held here only if it goes down from it more than it came up
            if ((p[i + 1][2] - p[i][2]) / b > (p[i][2] - p[i - 1][2]) / a - 0.12f) {
                continue;
            }
        }

        VectorSubtract(p[i], p[first], chord);
        flat   = sqrt(chord[0] * chord[0] + chord[1] * chord[1]);
        length = VectorNormalize(chord);
        if (flat >= 40.0f && found.numWires < WIRE_MAX) {
            VectorSet(side, -chord[1] * length / flat, chord[0] * length / flat, 0.0f);
            for (k = first + 1; k <= i; k++) {
                vec3_t d;
                float  run, off;

                VectorSubtract(p[k], p[first], d);
                off = DotProduct(d, side);
                run = DotProduct(d, chord);
                sag = Q_max(sag, chord[2] * run - d[2]);
                // round a corner, or up a wall
                VectorSubtract(p[k], p[k - 1], d);
                if (fabs(off) > length * 0.12f || fabs(d[2]) > 1.7f * sqrt(d[0] * d[0] + d[1] * d[1])) {
                    bent = qtrue;
                }
            }
            if (!bent && sag >= Q_max(2.0f, length * 0.008f)) {
                const int n = i - first + 1;

                Com_Memcpy(found.points[found.numWires], p[first], n * sizeof(vec3_t));
                found.numPoints[found.numWires++] = n;
            } else {
                // part of it does not hang: the strip stays
                found.numWires = -1;
                return;
            }
        } else {
            found.numWires = -1;
            return;
        }
        first = i;
    }
}

// The wires of a strip: along it, where the picture has them across it
static void R_WiresOfStrip(const drawVert_t *cp, int width, int height)
{
    const float pu = (width - 1) / 2, pv = (height - 1) / 2;
    wireVert_t  a, b;
    vec3_t      p[WIRE_MAX_POINTS];
    qboolean    alongU;
    float       t0, t1, lo, hi, end;
    int         i, n, num;

    R_WirePatchPoint(cp, width, height, 0, pv * 0.5f, &a);
    R_WirePatchPoint(cp, width, height, pu, pv * 0.5f, &b);
    end = Distance(a.xyz, b.xyz);
    R_WirePatchPoint(cp, width, height, pu * 0.5f, 0, &a);
    R_WirePatchPoint(cp, width, height, pu * 0.5f, pv, &b);
    alongU = end > Distance(a.xyz, b.xyz);
    end    = alongU ? pu : pv;
    num    = Q_min((int)end * WIRE_STEPS * (end < 2 ? 2 : 1), WIRE_MAX_POINTS - 1);

    if (!alongU) {
        R_WirePatchPoint(cp, width, height, 0, pv * 0.5f, &a);
        R_WirePatchPoint(cp, width, height, pu, pv * 0.5f, &b);
    }
    t0 = a.st[1];
    t1 = b.st[1];
    lo = Q_min(t0, t1);
    hi = Q_max(t0, t1);
    if (hi - lo > WIRE_MAX) {
        return;
    }

    for (n = (int)floor(lo) * 2; n < ((int)floor(hi) + 1) * 2; n++) {
        const float t = floor(n * 0.5f) + stripWires[n & 1];
        float       across;

        if (t < lo || t > hi) {
            continue;
        }
        across = (t - t0) / (t1 - t0);
        for (i = 0; i <= num; i++) {
            wireVert_t v;

            if (alongU) {
                R_WirePatchPoint(cp, width, height, end * i / num, across * pv, &v);
            } else {
                R_WirePatchPoint(cp, width, height, across * pu, end * i / num, &v);
            }
            VectorCopy(v.xyz, p[i]);
        }
        R_WireTake(p, num + 1);
        if (found.numWires < 0) {
            return;
        }
    }
}

// The place on a triangle, or a little past its edges, where the picture is at s, t
static qboolean R_WireOnTriangle(const wireVert_t *a, const wireVert_t *b, const wireVert_t *c, float s, float t, float slack, vec3_t out)
{
    const float bs = b->st[0] - a->st[0], bt = b->st[1] - a->st[1];
    const float cs = c->st[0] - a->st[0], ct = c->st[1] - a->st[1];
    const float det = bs * ct - bt * cs;
    float       u, v;
    int         k;

    if (fabs(det) < 1e-9f) {
        return qfalse;
    }
    u = ((s - a->st[0]) * ct - (t - a->st[1]) * cs) / det;
    v = ((t - a->st[1]) * bs - (s - a->st[0]) * bt) / det;
    if (u < -slack || v < -slack || u + v > 1.0f + slack) {
        return qfalse;
    }
    for (k = 0; k < 3; k++) {
        out[k] = a->xyz[k] + (b->xyz[k] - a->xyz[k]) * u + (c->xyz[k] - a->xyz[k]) * v;
    }
    return qtrue;
}

// The wires of a card with hanging wires painted on it
static void R_WiresOfCard(const wireVert_t *tris, int numTris)
{
    float s0 = 99999.0f, s1 = -99999.0f, t0 = 99999.0f, t1 = -99999.0f;
    int   i, n, m, w, x;

    for (i = 0; i < numTris * 3; i++) {
        s0 = Q_min(s0, tris[i].st[0]);
        s1 = Q_max(s1, tris[i].st[0]);
        t0 = Q_min(t0, tris[i].st[1]);
        t1 = Q_max(t1, tris[i].st[1]);
    }
    if (s1 - s0 > 8.0f || t1 - t0 > 8.0f) {
        return;
    }
    for (n = (int)floor(s0 + 0.02f); n < s1 - 0.02f; n++) {
        for (m = (int)floor(t0); m < t1; m++) {
            for (w = 0; w < 3; w++) {
                vec3_t p[17];
                int    num = 0;

                // a card may be cut a little short of the picture's edges: its
                // wires end where it does along them, but run on over its top,
                // where they reach what they hang from
                for (x = 0; x <= 16; x++) {
                    const float  s    = Com_Clamp(s0, s1, n + x / 16.0f);
                    const float  at   = Com_Clamp(0.0f, 15.999f, (s - n) * 16.0f);
                    const float *down = &cardWires[w][(int)at];
                    const float  t    = m + down[0] + (down[1] - down[0]) * (at - (int)at);
                    qboolean     on   = qfalse;

                    if (t > t0 - 0.1f && t < t1 + 0.1f) {
                        for (i = 0; i < numTris * 2 && !on; i++) {
                            const wireVert_t *tri = &tris[i % numTris * 3];

                            on = R_WireOnTriangle(tri, tri + 1, tri + 2, s, t, i < numTris ? 0.01f : 0.35f, p[num]);
                        }
                    }
                    if (on) {
                        // one hard by the last takes its place
                        if (num && Distance(p[num], p[num - 1]) < 1.5f) {
                            VectorCopy(p[num], p[num - 1]);
                        } else {
                            num++;
                        }
                    } else if (num) {
                        break;
                    }
                }
                if (num >= 8) {
                    R_WireTake(p, num);
                    if (found.numWires < 0) {
                        return;
                    }
                }
            }
        }
    }
}

/*
================
R_WiresLoadSurface

A surface of the map as it loads, already made: if it is a strip of hanging
wires, it becomes the wires.
================
*/
void R_WiresLoadSurface(const char *shaderName, const dsurface_t *ds, const drawVert_t *verts, const int *indexes, msurface_t *surf)
{
    const qboolean card  = Q_stricmp(shaderName, "textures/general_industrial/wires3_barn") == 0;
    const int      type  = LittleLong(ds->surfaceType);
    const int      width = LittleLong(ds->patchWidth), height = LittleLong(ds->patchHeight);
    srfWires_t    *out;
    vec3_t         bounds[2];
    int            i, j, k;

    if (!r_wires->integer || (!card && Q_stricmp(shaderName, "textures/general_industrial/ge_wires_para"))
        || *surf->data == SF_SKIP) {
        return;
    }
    if (type == MST_PATCH && (width < 3 || height < 3 || !(width & 1) || !(height & 1))) {
        return;
    }

    verts += LittleLong(ds->firstVert);
    found.numWires = 0;
    if (!card) {
        if (type == MST_PATCH) {
            R_WiresOfStrip(verts, width, height);
        }
    } else {
        static wireVert_t tris[512 * 3];
        int               num = 0;

        if (type == MST_PATCH) {
            const int nu = (width - 1) / 2 * 8, nv = (height - 1) / 2 * 2;

            for (j = 0; j < nv; j++) {
                for (i = 0; i < nu && num + 6 <= (int)ARRAY_LEN(tris); i++) {
                    R_WirePatchPoint(verts, width, height, i / 8.0f, j / 2.0f, &tris[num]);
                    R_WirePatchPoint(verts, width, height, (i + 1) / 8.0f, j / 2.0f, &tris[num + 1]);
                    R_WirePatchPoint(verts, width, height, (i + 1) / 8.0f, (j + 1) / 2.0f, &tris[num + 2]);
                    tris[num + 3] = tris[num];
                    tris[num + 4] = tris[num + 2];
                    R_WirePatchPoint(verts, width, height, i / 8.0f, (j + 1) / 2.0f, &tris[num + 5]);
                    num += 6;
                }
            }
        } else if (type == MST_PLANAR || type == MST_TRIANGLE_SOUP) {
            const int numIndexes = LittleLong(ds->numIndexes);

            indexes += LittleLong(ds->firstIndex);
            for (i = 0; i + 2 < numIndexes && num + 3 <= (int)ARRAY_LEN(tris); i += 3) {
                for (k = 0; k < 3; k++, num++) {
                    const drawVert_t *v = &verts[LittleLong(indexes[i + k])];

                    for (j = 0; j < 3; j++) {
                        tris[num].xyz[j] = LittleFloat(v->xyz[j]);
                    }
                    tris[num].st[0] = LittleFloat(v->st[0]);
                    tris[num].st[1] = LittleFloat(v->st[1]);
                }
            }
        }
        R_WiresOfCard(tris, num / 3);
    }
    if (found.numWires <= 0) {
        return;
    }

    out              = ri.Hunk_Alloc(sizeof(*out), h_low);
    out->surfaceType = SF_WIRES;
    out->numWires    = found.numWires;
    out->wires       = ri.Hunk_Alloc(found.numWires * sizeof(wire_t), h_low);
    ClearBounds(bounds[0], bounds[1]);
    for (i = 0; i < found.numWires; i++) {
        wire_t *w = &out->wires[i];

        w->numPoints = found.numPoints[i];
        w->points    = ri.Hunk_Alloc(w->numPoints * sizeof(vec3_t), h_low);
        Com_Memcpy(w->points, found.points[i], w->numPoints * sizeof(vec3_t));
        VectorCopy(w->points[0], w->start);
        VectorSubtract(w->points[w->numPoints - 1], w->start, w->along);
        w->length = VectorNormalize(w->along);
        // those of a strip swing nearly together
        w->phase = (float)fmod(fabs(w->start[0] * 0.0137f + w->start[1] * 0.0071f), 6.2832) + 0.35f * i;
        for (k = 0; k < w->numPoints; k++) {
            vec3_t d, mins, maxs;
            float  hangs;

            VectorSubtract(w->points[k], w->start, d);
            VectorMA(d, -DotProduct(d, w->along), w->along, d);
            hangs  = VectorLength(d);
            w->sag = Q_max(w->sag, hangs);
            // anywhere it swings to
            VectorSet(mins, w->points[k][0] - hangs - 2, w->points[k][1] - hangs - 2, w->points[k][2] - 2);
            VectorSet(maxs, w->points[k][0] + hangs + 2, w->points[k][1] + hangs + 2, w->points[k][2] + hangs + 2);
            AddPointToBounds(mins, bounds[0], bounds[1]);
            AddPointToBounds(maxs, bounds[0], bounds[1]);
        }
    }
    VectorCopy(out->wires[0].points[out->wires[0].numPoints / 2], out->mid);

    surf->data          = &out->surfaceType;
    surf->shader        = R_WiresShader();
    surf->cullinfo.type = CULLINFO_BOX | CULLINFO_SPHERE;
    VectorCopy(bounds[0], surf->cullinfo.bounds[0]);
    VectorCopy(bounds[1], surf->cullinfo.bounds[1]);
    VectorAdd(bounds[0], bounds[1], surf->cullinfo.localOrigin);
    VectorScale(surf->cullinfo.localOrigin, 0.5f, surf->cullinfo.localOrigin);
    surf->cullinfo.radius = Distance(bounds[1], surf->cullinfo.localOrigin);
    ri.Printf(PRINT_DEVELOPER, "R_WiresLoadSurface: %d wires at %.0f %.0f %.0f\n", out->numWires, out->mid[0], out->mid[1], out->mid[2]);
}

// How far it has swung, in radians
static float RB_WireSwing(const srfWires_t *s, const wire_t *w, float time)
{
    // which way it goes when it swings by more than nothing
    const float side[2] = {-w->along[1], w->along[0]};
    const float rate    = Com_Clamp(0.8f, 6.0f, sqrt(WIRE_GRAVITY / Q_max(w->sag, 1.0f)));
    const float sway    = sin(time * rate + w->phase) * 0.65f + sin(time * rate * 0.77f + w->phase * 1.7f) * 0.35f;
    float       swing   = 0.0f;
    vec4_t      blast;

    if (s->outdoors) {
        vec2_t dir;
        float  strength, gust;

        R_WindAt(s->mid, time, dir, &strength, &gust);
        // across the wind it is pushed; along it, it only stirs
        swing = (dir[0] * side[0] + dir[1] * side[1]) * strength * (0.03f + 0.16f * gust)
              + sway * strength * (0.035f + 0.07f * gust);
    }

    R_BlastSway(s->mid, blast);
    swing += (blast[0] * side[0] + blast[1] * side[1]) * 5.0f + blast[2] * 0.15f * sway;
    return Com_Clamp(-WIRE_MAX_SWING, WIRE_MAX_SWING, swing);
}

/*
================
RB_SurfaceWires

Each a strip face on to the eye: solid in its middle and fading out over a
pixel at its edges, and thinner than a pixel, a pixel wide and as much
fainter, so that it neither crawls nor breaks up far off.
================
*/
void RB_SurfaceWires(void *surface)
{
    srfWires_t  *s     = (srfWires_t *)surface;
    const float *eye   = backEnd.viewParms.ori.origin;
    const float  pixel = 2.0f * tan(DEG2RAD(backEnd.viewParms.fovX) * 0.5f) / Q_max(backEnd.viewParms.viewportWidth, 1);
    const float  time  = (float)fmod(backEnd.refdef.floatTime, 3600.0);
    int          i, j, k;

    if (backEnd.viewParms.flags & (VPF_DEPTHSHADOW | VPF_SHADOWMAP | VPF_RTSTATIC | VPF_RTDYNAMIC | VPF_RTBAKED | VPF_RTSKY)) {
        return;
    }

    if (!s->looked) {
        vec3_t  up, ambient, directed, dir;
        trace_t tr1;

        s->looked = qtrue;
        VectorCopy(s->mid, up);
        up[2] += 16384.0f;
        Com_Memset(&tr1, 0, sizeof(tr1));
        ri.CM_BoxTrace(&tr1, s->mid, up, vec3_origin, vec3_origin, 0, CONTENTS_SOLID, qfalse);
        s->outdoors = tr1.fraction >= 1.0f || (tr1.surfaceFlags & SURF_SKY);
        // nearly black, less so by day
        s->shade = 4.0f;
        if (R_LightForPoint(s->mid, ambient, directed, dir)) {
            s->shade = Com_Clamp(0.0f, 9.0f, (ambient[0] + ambient[1] + ambient[2] + directed[0] + directed[1] + directed[2]) * 0.006f);
        }
    }

    RB_CheckVao(tess.vao);

    for (i = 0; i < s->numWires; i++) {
        const wire_t *w      = &s->wires[i];
        const float   swing  = RB_WireSwing(s, w, time);
        const float   c      = cos(swing), sn = sin(swing);
        // and a slower wave along it, a little up and down
        const float   ripple = s->outdoors ? 0.02f * w->sag * sin(time * 1.7f + w->phase) * R_AtmosGusts() : 0.0f;
        vec3_t        p[WIRE_MAX_POINTS];
        int           first;

        for (j = 0; j < w->numPoints; j++) {
            vec3_t d, across;
            float  run;

            VectorSubtract(w->points[j], w->start, d);
            run = DotProduct(d, w->along);
            VectorMA(d, -run, w->along, d);
            CrossProduct(w->along, d, across);
            for (k = 0; k < 3; k++) {
                p[j][k] = w->start[k] + w->along[k] * run + d[k] * c + across[k] * sn;
            }
            p[j][2] += ripple * sin(2.0f * M_PI * run / Q_max(w->length, 1.0f));
        }

        RB_CHECKOVERFLOW(w->numPoints * 4, (w->numPoints - 1) * 18);
        first = tess.numVertexes;

        for (j = 0; j < w->numPoints; j++) {
            vec3_t  tangent, toEye, side, normal;
            int16_t iNormal[4];
            float   px, inner, outer, alpha;

            VectorSubtract(p[Q_min(j + 1, w->numPoints - 1)], p[Q_max(j - 1, 0)], tangent);
            VectorSubtract(eye, p[j], toEye);
            px = Q_max(DotProduct(backEnd.viewParms.ori.axis[0], toEye) * -1.0f, 1.0f) * pixel;
            CrossProduct(tangent, toEye, side);
            if (VectorNormalize(side) < 0.0001f) {
                VectorCopy(backEnd.viewParms.ori.axis[1], side);
            }
            VectorNormalize2(toEye, normal);
            R_VaoPackNormal(iNormal, normal);

            inner = Q_max(WIRE_RADIUS - 0.5f * px, 0.0f);
            outer = Q_max(WIRE_RADIUS + 0.5f * px, px);
            alpha = Q_min(1.0f, 2.0f * WIRE_RADIUS / (inner + outer));

            for (k = 0; k < 4; k++) {
                static const float at[4]   = {-1.0f, -1.0f, 1.0f, 1.0f};
                const qboolean     edge    = k == 0 || k == 3;
                const int          v       = tess.numVertexes++;

                VectorMA(p[j], at[k] * (edge ? outer : inner), side, tess.xyz[v]);
                tess.xyz[v][3] = 1.0f;
                VectorCopy4(iNormal, tess.normal[v]);
                tess.texCoords[v][0] = tess.texCoords[v][1] = 0.5f;
                tess.color[v][0] = tess.color[v][1] = tess.color[v][2] = (uint16_t)(s->shade * 257.0f);
                tess.color[v][3] = edge ? 0 : (uint16_t)(alpha * 65535.0f);
            }
        }

        for (j = 0; j < w->numPoints - 1; j++) {
            for (k = 0; k < 3; k++) {
                const int  a   = first + j * 4 + k;
                glIndex_t *idx = &tess.indexes[tess.numIndexes];

                idx[0] = a;
                idx[1] = a + 1;
                idx[2] = a + 4;
                idx[3] = a + 4;
                idx[4] = a + 1;
                idx[5] = a + 5;
                tess.numIndexes += 6;
            }
        }
    }
}
