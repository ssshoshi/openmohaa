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
// tr_skyclouds.c - Added in OPM: clouds in the sky, as volumes (r_skyClouds)
//
// A layer of cloud some kilometres up over a round earth, marched for each
// way to look into a dome image (glsl/skyclouds_fp.glsl, SKY_BAKE): where
// there is cloud is the weather, the same noise the clouds' shadows are read
// from (tr_atmos.c), drifting on the map's wind; how tall they grow, how
// thick and how wispy is the weather too. A few rows of the dome are marched
// a frame (r_skyCloudsSpread), so a frame pays for a part of it; clouds a
// kilometre up move slowly, and where the eye looks costs nothing.
//
// Each view then lays the dome over the pixels where only the sky is left
// (at the far plane, after the opaque world): over the map's painted sky, or
// over a sky made of the painted one's own colours by height (r_skyCloudsReplace)
// with the map's sun in it, the painted sky kept under the horizon where its
// hills and trees are. The weather comes from the map's atmos file
// (`sky` line), else is guessed from how the painted sky looks (blue: fair,
// grey: overcast); rain covers the sky over; lightning lights the clouds
// from inside; `skyweather` changes it as the game runs. The sun's flare
// dims behind a cloud, and the clouds' shadows on the ground are these
// clouds' (r_skyCloudShadows).

#include "tr_local.h"
#include "tr_dsa.h"

#define SKY_SHAPE_SIZE  64
#define SKY_DETAIL_SIZE 32
#define SKY_GRADIENT    64
#define SKY_GRAD_AZ     32           // the made sky's colours: round the horizon
#define SKY_GRAD_EL     32           // and up it
#define SKY_DOME_UNDER  0.06f        // how far under the horizon the dome starts (radians)
#define SKY_EARTH       2.5e8f       // the earth's radius, units (an inch each)

static cvar_t *r_skyClouds;
static cvar_t *r_skyCloudsReplace;
static cvar_t *r_skyCloudsSteps;
static cvar_t *r_skyCloudsSpread;
static cvar_t *r_skyCloudsBright;
static cvar_t *r_skyCloudsSun;
static cvar_t *r_skyCoverage;
static cvar_t *r_skyCloudType;
static cvar_t *r_skyCloudShadows;
static cvar_t *r_skyCloudsDebug;
static cvar_t *r_skyCloudsDir;
static cvar_t *r_skyStars;
static cvar_t *r_skyCloudStreaks;
static cvar_t *r_skyCloudsSpeed;
static cvar_t *r_skyCloudsFog;

// what a `sky` line can say (tr_atmos.c), as the map has it
typedef struct {
	float coverage;  // 0 a clear sky, 1 covered over
	float type;      // 0 flat sheets, 1 heaped up (cumulus)
	float base;      // the layer's bottom over the ground, units
	float thick;     // how thick it is
	float speed;     // how fast it drifts on a wind of 1, units a second
	float replace;   // how much of the painted sky gives way to the made one
	float horizon;   // degrees: under it the painted sky stays
	float density;   // how thick a cloud is to see through, x
	float dir;       // where they drift to (yaw, degrees); < 0: with the map's wind
	float streaks;   // how drawn out along the wind (0 not, 3 long streaks)
	float glow;      // how much they are lit in the painted clouds' warmest colour (a dawn's)
	float moon;      // how much the sun (the moon) lights them and shows: 0 a moonless night
} skyWeather_t;

static struct {
	skyWeather_t map;
	qboolean     fromFile;
	qboolean     guessed;   // the coverage came from the painted sky

	// `skyweather`: from what to what, over how long
	qboolean override;
	float    fromCov, fromType, fromDensity;
	float    toCov, toType, toDensity;
	int      startMs, lengthMs;

	// the painted sky, by height (R_SkyCloudsGradient)
	const shader_t *skyShader;
	qboolean        gradientDone;
	image_t        *gradient;
	vec3_t          zenith, horizon;
	float           night;     // 1 a night sky
	float           painted;   // how much of it is painted cloud
	qboolean        grey;      // its clear sky is grey: overcast as painted
	qboolean        cloudSeen; // enough painted cloud to take its colours
	vec3_t          cloudLit, cloudMid, cloudDark; // the painted clouds' bright side, middle, undersides
	vec3_t          cloudGlow; // their warmest (a dawn's pink, a dusk's gold)

	// the dome
	qboolean domeValid;
	int      bakeFrame, bakeBand;
	vec3_t   bakedEye;
	int      drawnFrame;      // a portal's sky drew them already this frame

	// coverage to the weather's cut (R_SkyCloudsCuts)
	float cuts[101];
	qboolean cutsDone;
	float sunShown, sunTarget;
	int   sunMs;

	// how far the clouds have drifted (units), added up a frame at a time so
	// a new direction or speed carries on from where they are
	double drift[2];
	double driftTime;
	vec2_t driftDir;  // the way they go now, turning toward the one asked for

	GLuint shape, detail;
} sky;

/*
================================================================
NOISE
================================================================
*/

static unsigned int R_SkyHash(int x, int y, int z, int seed)
{
	unsigned int h = (unsigned int)x * 73856093u ^ (unsigned int)y * 19349663u ^ (unsigned int)z * 83492791u
		^ (unsigned int)seed * 2654435761u;

	h ^= h >> 13;
	h *= 0x5bd1e995u;
	h ^= h >> 15;
	return h;
}

static float R_SkyRand(int x, int y, int z, int seed)
{
	return (R_SkyHash(x, y, z, seed) & 0xffffff) / 16777216.0f;
}

static int R_SkyWrap(int i, int n)
{
	return ((i % n) + n) % n;
}

// one less the distance to the nearest of a point in each cell, n cells a
// side, meeting itself at the edges (p in 0-1)
static float R_SkyWorley(const vec3_t p, int n, int seed)
{
	const float fx = p[0] * n, fy = p[1] * n, fz = p[2] * n;
	const int   cx = (int)floor(fx), cy = (int)floor(fy), cz = (int)floor(fz);
	float       best = 1e9f;
	int         dx, dy, dz;

	for (dz = -1; dz <= 1; dz++) {
		for (dy = -1; dy <= 1; dy++) {
			for (dx = -1; dx <= 1; dx++) {
				const int ix = cx + dx, iy = cy + dy, iz = cz + dz;
				const int wx = R_SkyWrap(ix, n), wy = R_SkyWrap(iy, n), wz = R_SkyWrap(iz, n);
				const float px = ix + R_SkyRand(wx, wy, wz, seed);
				const float py = iy + R_SkyRand(wx, wy, wz, seed + 1);
				const float pz = iz + R_SkyRand(wx, wy, wz, seed + 2);
				const float d  = (px - fx) * (px - fx) + (py - fy) * (py - fy) + (pz - fz) * (pz - fz);

				if (d < best) {
					best = d;
				}
			}
		}
	}
	return 1.0f - Com_Clamp(0.0f, 1.0f, sqrt(best));
}

static float R_SkyGrad(int x, int y, int z, int n, int seed, float dx, float dy, float dz)
{
	const unsigned int h = R_SkyHash(R_SkyWrap(x, n), R_SkyWrap(y, n), R_SkyWrap(z, n), seed) % 12;
	static const float g[12][3] = {
		{1, 1, 0}, {-1, 1, 0}, {1, -1, 0}, {-1, -1, 0}, {1, 0, 1}, {-1, 0, 1},
		{1, 0, -1}, {-1, 0, -1}, {0, 1, 1}, {0, -1, 1}, {0, 1, -1}, {0, -1, -1}
	};

	return g[h][0] * dx + g[h][1] * dy + g[h][2] * dz;
}

static float R_SkyFade(float t)
{
	return t * t * t * (t * (t * 6.0f - 15.0f) + 10.0f);
}

// gradient noise, about -1 to 1, n cells a side, meeting itself at the edges
static float R_SkyPerlin(const vec3_t p, int n, int seed)
{
	const float fx = p[0] * n, fy = p[1] * n, fz = p[2] * n;
	const int   x = (int)floor(fx), y = (int)floor(fy), z = (int)floor(fz);
	const float tx = fx - x, ty = fy - y, tz = fz - z;
	const float u = R_SkyFade(tx), v = R_SkyFade(ty), w = R_SkyFade(tz);
	float       c[8];
	int         i;

	for (i = 0; i < 8; i++) {
		const int ox = i & 1, oy = (i >> 1) & 1, oz = (i >> 2) & 1;

		c[i] = R_SkyGrad(x + ox, y + oy, z + oz, n, seed, tx - ox, ty - oy, tz - oz);
	}
	{
		const float x00 = c[0] + (c[1] - c[0]) * u, x10 = c[2] + (c[3] - c[2]) * u;
		const float x01 = c[4] + (c[5] - c[4]) * u, x11 = c[6] + (c[7] - c[6]) * u;
		const float y0 = x00 + (x10 - x00) * v, y1 = x01 + (x11 - x01) * v;

		return y0 + (y1 - y0) * w;
	}
}

static void R_SkyNormalize(float *v, int count)
{
	float lo = 1e9f, hi = -1e9f;
	int   i;

	for (i = 0; i < count; i++) {
		lo = Q_min(lo, v[i]);
		hi = Q_max(hi, v[i]);
	}
	for (i = 0; i < count; i++) {
		v[i] = (v[i] - lo) / Q_max(1e-5f, hi - lo);
	}
}

static GLuint R_SkyTexture3D(const float *v, int n)
{
	byte  *pic = ri.Hunk_AllocateTempMemory(n * n * n);
	GLuint tex = 0;
	int    i;

	for (i = 0; i < n * n * n; i++) {
		pic[i] = (byte)Com_Clamp(0.0f, 255.0f, v[i] * 255.0f + 0.5f);
	}
	qglGenTextures(1, &tex);
	GL_TextureImage3D(tex, GL_R8, n, n, n, GL_RED, GL_UNSIGNED_BYTE, pic);
	qglTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
	qglTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
	qglTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_S, GL_REPEAT);
	qglTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_T, GL_REPEAT);
	qglTexParameteri(GL_TEXTURE_3D, GL_TEXTURE_WRAP_R, GL_REPEAT);
	ri.Hunk_FreeTempMemory(pic);
	return tex;
}

/*
The billows (a fold of gradient noise into cells, Schneider's "Perlin-Worley")
and the wisps (cells), made once.
*/
static void R_SkyMakeNoise(void)
{
	float *v;
	int    x, y, z, i;
	vec3_t p;

	if (sky.shape && sky.detail) {
		return;
	}
	v = ri.Hunk_AllocateTempMemory(SKY_SHAPE_SIZE * SKY_SHAPE_SIZE * SKY_SHAPE_SIZE * sizeof(float));
	for (z = 0, i = 0; z < SKY_SHAPE_SIZE; z++) {
		for (y = 0; y < SKY_SHAPE_SIZE; y++) {
			for (x = 0; x < SKY_SHAPE_SIZE; x++, i++) {
				float perlin, worley;

				VectorSet(p, (x + 0.5f) / SKY_SHAPE_SIZE, (y + 0.5f) / SKY_SHAPE_SIZE, (z + 0.5f) / SKY_SHAPE_SIZE);
				perlin = R_SkyPerlin(p, 4, 11) * 0.5f + R_SkyPerlin(p, 8, 12) * 0.25f + R_SkyPerlin(p, 16, 13) * 0.125f;
				perlin = Com_Clamp(0.0f, 1.0f, perlin * 0.6f + 0.5f);
				worley = R_SkyWorley(p, 4, 21) * 0.625f + R_SkyWorley(p, 8, 22) * 0.25f + R_SkyWorley(p, 16, 23) * 0.125f;
				// the gradient noise, cut away where the cells are thin
				v[i] = (perlin - (worley - 1.0f)) / (1.0f - (worley - 1.0f));
			}
		}
	}
	R_SkyNormalize(v, SKY_SHAPE_SIZE * SKY_SHAPE_SIZE * SKY_SHAPE_SIZE);
	sky.shape = R_SkyTexture3D(v, SKY_SHAPE_SIZE);

	for (z = 0, i = 0; z < SKY_DETAIL_SIZE; z++) {
		for (y = 0; y < SKY_DETAIL_SIZE; y++) {
			for (x = 0; x < SKY_DETAIL_SIZE; x++, i++) {
				VectorSet(p, (x + 0.5f) / SKY_DETAIL_SIZE, (y + 0.5f) / SKY_DETAIL_SIZE, (z + 0.5f) / SKY_DETAIL_SIZE);
				v[i] = R_SkyWorley(p, 4, 31) * 0.625f + R_SkyWorley(p, 8, 32) * 0.25f + R_SkyWorley(p, 16, 33) * 0.125f;
			}
		}
	}
	R_SkyNormalize(v, SKY_DETAIL_SIZE * SKY_DETAIL_SIZE * SKY_DETAIL_SIZE);
	sky.detail = R_SkyTexture3D(v, SKY_DETAIL_SIZE);
	ri.Hunk_FreeTempMemory(v);
}

/*
================================================================
THE WEATHER
================================================================
*/

// the weather image at a point (its own measure), as the GPU reads it
static float R_SkyWeatherAt(const byte *pic, float s, float t)
{
	const float fx = (s - floor(s)) * CLOUD_IMAGE_SIZE - 0.5f, fy = (t - floor(t)) * CLOUD_IMAGE_SIZE - 0.5f;
	const int   x0 = (int)floor(fx), y0 = (int)floor(fy);
	const float ax = fx - x0, ay = fy - y0;
	const int   x1 = R_SkyWrap(x0 + 1, CLOUD_IMAGE_SIZE), y1 = R_SkyWrap(y0 + 1, CLOUD_IMAGE_SIZE);
	const int   xa = R_SkyWrap(x0, CLOUD_IMAGE_SIZE), ya = R_SkyWrap(y0, CLOUD_IMAGE_SIZE);
	const float a = pic[ya * CLOUD_IMAGE_SIZE + xa] + (pic[ya * CLOUD_IMAGE_SIZE + x1] - pic[ya * CLOUD_IMAGE_SIZE + xa]) * ax;
	const float b = pic[y1 * CLOUD_IMAGE_SIZE + xa] + (pic[y1 * CLOUD_IMAGE_SIZE + x1] - pic[y1 * CLOUD_IMAGE_SIZE + xa]) * ax;

	return (a + (b - a) * ay) / 255.0f;
}

// the two sizes of it summed, as skyclouds_fp.glsl's Weather and the shadows
static float R_SkyField(const byte *pic, float s, float t, float offS, float offT)
{
	return R_SkyWeatherAt(pic, s + offS, t + offT) * 0.7f
		+ R_SkyWeatherAt(pic, s * 2.6f + offS * 1.7f + 0.37f, t * 2.6f + offT * 1.7f + 0.61f) * 0.3f;
}

static int R_SkyCompareFloat(const void *a, const void *b)
{
	const float x = *(const float *)a, y = *(const float *)b;

	return x < y ? -1 : x > y;
}

/*
How much of the sky is covered, to where the weather is cut: the share of
the image over the cut is the coverage.
*/
static void R_SkyCloudsCuts(void)
{
	const byte *pic = R_AtmosCloudPixels();
	float      *v;
	int         i, n = 0, x, y;

	if (sky.cutsDone || !pic) {
		return;
	}
	v = ri.Hunk_AllocateTempMemory(128 * 128 * sizeof(float));
	for (y = 0; y < 128; y++) {
		for (x = 0; x < 128; x++) {
			v[n++] = R_SkyField(pic, (x + 0.5f) / 128.0f, (y + 0.5f) / 128.0f, 0, 0);
		}
	}
	qsort(v, n, sizeof(float), R_SkyCompareFloat);
	for (i = 0; i <= 100; i++) {
		sky.cuts[i] = v[Q_min(n - 1, (int)((1.0f - i / 100.0f) * (n - 1)))];
	}
	ri.Hunk_FreeTempMemory(v);
	sky.cutsDone = qtrue;
}

static float R_SkyCut(float coverage)
{
	const float f = Com_Clamp(0.0f, 1.0f, coverage) * 100.0f;
	const int   i = Q_min(99, (int)f);

	R_SkyCloudsCuts();
	if (!sky.cutsDone) {
		return 0.5f;
	}
	return sky.cuts[i] + (sky.cuts[i + 1] - sky.cuts[i]) * (f - i);
}

// how much rain and snow there is on the map, 0-1
static float R_SkyRain(void)
{
	return Com_Clamp(0.0f, 1.0f, R_RainSkyAmount());
}

typedef struct {
	float  coverage, type, density;
	float  cut;            // the weather's cut
	float  invSize;        // one over the weather image's size, units
	vec2_t offset;         // its drift, in its own measure
	double drift[2];       // and in units
	float  groundZ;
	float  base, top;
	float  rain;
} skyNow_t;

static void R_SkyWeatherNow(skyNow_t *now)
{
	vec2_t dir;
	float  strength, t;
	const skyWeather_t *w = &sky.map;

	now->coverage = w->coverage;
	now->type     = w->type;
	now->density  = w->density;
	if (sky.override) {
		const int   ms = ri.Milliseconds() - sky.startMs;
		const float f  = sky.lengthMs > 0 ? Com_Clamp(0.0f, 1.0f, ms / (float)sky.lengthMs) : 1.0f;
		const float e  = f * f * (3.0f - 2.0f * f);

		now->coverage = sky.fromCov + (sky.toCov - sky.fromCov) * e;
		now->type     = sky.fromType + (sky.toType - sky.fromType) * e;
		now->density  = sky.fromDensity + (sky.toDensity - sky.fromDensity) * e;
	}
	if (r_skyCoverage->value >= 0.0f) {
		now->coverage = r_skyCoverage->value;
	}
	if (r_skyCloudType->value >= 0.0f) {
		now->type = r_skyCloudType->value;
	}
	// rain: covered over, low and flat, thick and dark
	now->rain     = R_SkyRain();
	now->coverage = now->coverage + (0.92f - now->coverage) * now->rain;
	now->type     = now->type + (0.3f - now->type) * now->rain;
	now->density *= 1.0f + 0.4f * now->rain;

	now->coverage = Com_Clamp(0.0f, 1.0f, now->coverage);
	now->type     = Com_Clamp(0.0f, 1.0f, now->type);
	now->cut      = R_SkyCut(now->coverage);
	now->invSize  = 1.0f / 320000.0f;

	// which way and how fast: the map's wind, or the sky's own direction
	// (r_skyCloudsDir, else the sky line's)
	R_AtmosWind(dir, &strength);
	{
		const float yaw = r_skyCloudsDir->value >= 0.0f ? r_skyCloudsDir->value : w->dir;
		const double time = backEnd.refdef.floatTime;
		float  dt;

		if (yaw >= 0.0f) {
			dir[0] = cos(DEG2RAD(yaw));
			dir[1] = sin(DEG2RAD(yaw));
		}
		dt = (float)(time - sky.driftTime);
		sky.driftTime = time;
		if (dt < 0.0f || dt > 1.0f) {
			// a new map, a load, a pause: carry on from here
			dt = 0.0f;
		}
		// the clouds turn to a new direction over some seconds, not at once
		if (sky.driftDir[0] == 0.0f && sky.driftDir[1] == 0.0f) {
			sky.driftDir[0] = dir[0], sky.driftDir[1] = dir[1];
		} else if (dt > 0.0f) {
			const float k = 1.0f - exp(-dt * 0.4f);
			float       len;

			sky.driftDir[0] += (dir[0] - sky.driftDir[0]) * k;
			sky.driftDir[1] += (dir[1] - sky.driftDir[1]) * k;
			len = sqrt(sky.driftDir[0] * sky.driftDir[0] + sky.driftDir[1] * sky.driftDir[1]);
			if (len > 0.001f) {
				sky.driftDir[0] /= len;
				sky.driftDir[1] /= len;
			} else {
				sky.driftDir[0] = dir[0], sky.driftDir[1] = dir[1];
			}
		}
		t = dt * w->speed * strength * Q_max(0.0f, r_skyCloudsSpeed->value);
		sky.drift[0] += sky.driftDir[0] * t;
		sky.drift[1] += sky.driftDir[1] * t;
	}
	now->drift[0] = sky.drift[0];
	now->drift[1] = sky.drift[1];
	// (the image is read the other way to the drift, wrapped)
	now->offset[0] = (float)(-now->drift[0] * now->invSize - floor(-now->drift[0] * now->invSize));
	now->offset[1] = (float)(-now->drift[1] * now->invSize - floor(-now->drift[1] * now->invSize));

	now->groundZ = tr.world ? tr.world->bmodels[0].bounds[0][2] : 0.0f;
	now->base    = w->base;
	now->top     = w->base + w->thick;
}

static void R_SkySunDir(vec3_t out)
{
	if (s_sun.exists && VectorLength(s_sun.flaredirection) > 0.1f) {
		VectorNormalize2(s_sun.flaredirection, out);
	} else if (s_sun.exists && VectorLength(tr.sunDirection) > 0.1f) {
		VectorCopy(tr.sunDirection, out);
	} else {
		VectorSet(out, 0.45f, 0.3f, 0.84f);
		VectorNormalize(out);
	}
	// a sun under the horizon lights nothing in the layer from below
	if (out[2] < 0.03f) {
		out[2] = 0.03f;
		VectorNormalize(out);
	}
}

static void R_SkySunColor(vec3_t out)
{
	float m;

	if (s_sun.exists) {
		VectorCopy(s_sun.color, out);
	} else {
		VectorSet(out, 1.0f, 0.96f, 0.9f);
	}
	m = Q_max(out[0], Q_max(out[1], out[2]));
	if (m <= 0.0f) {
		VectorSet(out, 1.0f, 0.96f, 0.9f);
	} else {
		VectorScale(out, 1.0f / m, out);
	}
}

/*
================================================================
THE PAINTED SKY
================================================================
*/

/*
How much of the painted sky's light the made one keeps: all of it, but on
a night the sky line has without a moon, where the painted (moonlit) sky's
glow is too bright.
*/
static float R_SkyMoonless(void)
{
	if (sky.night <= 0.5f) {
		return 1.0f;
	}
	return 0.35f + 0.65f * sky.map.moon;
}

static float R_SkyLuma(const vec3_t c)
{
	return c[0] * 0.3f + c[1] * 0.55f + c[2] * 0.15f;
}

/*
The painted sky by height: each texel of its box's faces (above the
horizon) put in with the height it is seen at, and of each height the
bluest third of its colours: the clear sky between the painted clouds (and
over the hills). And from it a guess at the map's weather: how much of the
painted sky is not that clear sky (its clouds), and whether the clear sky
is grey (overcast) or dark (night).
*/
typedef struct {
	short  bin, cell;
	float  key;
	vec3_t c;
} skySample_t;

static int R_SkyCompareSample(const void *a, const void *b)
{
	const float x = ((const skySample_t *)a)->key, y = ((const skySample_t *)b)->key;

	return x < y ? -1 : x > y;
}

static void R_SkyCloudsGradient(const shader_t *sh)
{
	// as tr_sky.c's MakeSkyVec and DrawSkyBox
	static const int st_to_vec[6][3] = {
		{3, -1, 2}, {-3, 1, 2}, {1, 3, 2}, {-1, -3, 2}, {-2, -1, 3}, {2, -1, -3}
	};
	static const int texorder[6] = {0, 2, 1, 3, 4, 5};
	enum { PER_FACE = 96 };
	skySample_t *samples;
	int          numSamples = 0;
	int          binStart[SKY_GRADIENT + 1];
	vec3_t       bins[SKY_GRADIENT];
	qboolean     have[SKY_GRADIENT];
	static vec3_t cells[SKY_GRAD_EL][SKY_GRAD_AZ];
	static byte   pic[SKY_GRAD_EL * SKY_GRAD_AZ * 4];
	static int    cellStart[SKY_GRAD_EL * SKY_GRAD_AZ + 1];
	static qboolean cellHave[SKY_GRAD_EL * SKY_GRAD_AZ];
	float        cloudy = 0.0f, weight = 0.0f;
	skySample_t *all = NULL;
	vec3_t       added;
	int          numAll = 0, numCloud = 0;
	int          face, i, b;

	sky.gradientDone = qtrue;
	if (!qglGetTexImageOPM) {
		return;
	}
	samples = ri.Hunk_AllocateTempMemory(5 * PER_FACE * PER_FACE * sizeof(skySample_t));

	for (face = 0; face < 5; face++) {
		image_t *image = sh->sky.outerbox[texorder[face]];
		int      level = 0, w, h, x, y, sx, sy;
		byte    *pixels;

		if (!image || image == tr.defaultImage) {
			continue;
		}
		if (image->flags & IMGFLAG_MIPMAP) {
			while ((image->uploadWidth >> (level + 1)) >= PER_FACE && (image->uploadHeight >> (level + 1)) >= PER_FACE) {
				level++;
			}
		}
		w      = Q_max(1, image->uploadWidth >> level);
		h      = Q_max(1, image->uploadHeight >> level);
		pixels = ri.Hunk_AllocateTempMemory(w * h * 4);
		GL_BindToTMU(image, TB_COLORMAP);
		qglGetTexImageOPM(GL_TEXTURE_2D, level, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
		// (a big face is read a texel in a few)
		for (sy = 0; sy < PER_FACE; sy++) {
			for (sx = 0; sx < PER_FACE; sx++) {
				const float s = ((sx + 0.5f) / PER_FACE) * 2.0f - 1.0f;
				const float t = 1.0f - ((sy + 0.5f) / PER_FACE) * 2.0f;
				const float bv[3] = { s, t, 1.0f };
				const byte *c;
				skySample_t *o = &samples[numSamples];
				vec3_t      dir;
				float       el;
				int         j;

				x = Q_min(w - 1, sx * w / PER_FACE);
				y = Q_min(h - 1, sy * h / PER_FACE);
				c = pixels + (y * w + x) * 4;
				for (j = 0; j < 3; j++) {
					const int k = st_to_vec[face][j];

					dir[j] = k < 0 ? -bv[-k - 1] : bv[k - 1];
				}
				el = atan2(dir[2], sqrt(dir[0] * dir[0] + dir[1] * dir[1]));
				if (el < 0.0f) {
					continue;
				}
				VectorSet(o->c, c[0] / 255.0f, c[1] / 255.0f, c[2] / 255.0f);
				o->bin = (short)Q_min(SKY_GRADIENT - 1, (int)(el / (M_PI * 0.5f) * SKY_GRADIENT));
				{
					// round the horizon as the shader reads it: atan2(y, x), -pi at 0
					const float az = atan2(dir[1], dir[0]);
					const int   ia = Q_min(SKY_GRAD_AZ - 1, (int)((az / (2.0f * M_PI) + 0.5f) * SKY_GRAD_AZ));
					const int   ie = Q_min(SKY_GRAD_EL - 1, (int)(el / (M_PI * 0.5f) * SKY_GRAD_EL));

					o->cell = (short)(ie * SKY_GRAD_AZ + Q_max(0, ia));
				}
				// by height, and in it by how blue
				o->key = o->bin * 4.0f + 1.5f + o->c[2] - (o->c[0] + o->c[1]) * 0.5f;
				numSamples++;
			}
		}
		ri.Hunk_FreeTempMemory(pixels);
	}
	qsort(samples, numSamples, sizeof(skySample_t), R_SkyCompareSample);
	for (i = 0, b = 0; b <= SKY_GRADIENT; b++) {
		while (i < numSamples && samples[i].bin < b) {
			i++;
		}
		binStart[b] = i;
	}
	binStart[SKY_GRADIENT] = numSamples;

	// of each height, the bluest third
	for (i = 0; i < SKY_GRADIENT; i++) {
		const int n = binStart[i + 1] - binStart[i];
		int       k, from;

		VectorClear(bins[i]);
		have[i] = qfalse;
		if (n <= 0) {
			continue;
		}
		from = binStart[i] + n * 2 / 3;
		for (k = from; k < binStart[i + 1]; k++) {
			VectorAdd(bins[i], samples[k].c, bins[i]);
		}
		VectorScale(bins[i], 1.0f / (binStart[i + 1] - from), bins[i]);
		have[i] = qtrue;
	}
	// the heights no face showed, from those either side
	for (i = 0; i < SKY_GRADIENT; i++) {
		int lo, hi;

		if (have[i]) {
			continue;
		}
		for (lo = i - 1; lo >= 0 && !have[lo]; lo--) {}
		for (hi = i + 1; hi < SKY_GRADIENT && !have[hi]; hi++) {}
		if (lo >= 0 && hi < SKY_GRADIENT) {
			VectorLerp(bins[lo], bins[hi], (float)(i - lo) / (hi - lo), bins[i]);
		} else if (lo >= 0) {
			VectorCopy(bins[lo], bins[i]);
		} else if (hi < SKY_GRADIENT) {
			VectorCopy(bins[hi], bins[i]);
		} else {
			VectorSet(bins[i], 0.62f - 0.3f * i / SKY_GRADIENT, 0.72f - 0.22f * i / SKY_GRADIENT, 0.9f - 0.05f * i / SKY_GRADIENT);
		}
	}
	// a little smoothing up the sky
	for (b = 0; b < 3; b++) {
		vec3_t tmp[SKY_GRADIENT];

		for (i = 0; i < SKY_GRADIENT; i++) {
			const int a = Q_max(0, i - 1), c = Q_min(SKY_GRADIENT - 1, i + 1);

			VectorScale(bins[i], 0.5f, tmp[i]);
			VectorMA(tmp[i], 0.25f, bins[a], tmp[i]);
			VectorMA(tmp[i], 0.25f, bins[c], tmp[i]);
		}
		memcpy(bins, tmp, sizeof(tmp));
	}

	// how much of the painted sky (over the hills, by the room it takes up)
	// is not its clear sky: its clouds
	numAll = numSamples;
	all    = ri.Hunk_AllocateTempMemory(numAll * sizeof(skySample_t) + 1);
	memcpy(all, samples, numAll * sizeof(skySample_t));
	for (i = 0; i < numAll; i++) {
		const skySample_t *o = &all[i];
		const float        el = (o->bin + 0.5f) / SKY_GRADIENT * M_PI * 0.5f;
		vec3_t             d;

		if (el < DEG2RAD(10.0f)) {
			continue;
		}
		VectorSubtract(o->c, bins[o->bin], d);
		if (VectorLength(d) > 0.12f) {
			cloudy += cos(el);
			// (kept for their colours, below: the key no longer sorts them)
			samples[numCloud++] = *o;
		}
		weight += cos(el);
	}
	cloudy = weight > 0.0f ? cloudy / weight : 0.4f;

	// the shader's own layers added over the box (africanight's scrolling
	// clouds): what the sky shows is the box and them, so their mean light
	// is on the clouds as painted
	{
		int st;

		VectorClear(added);
		for (st = 0; st < MAX_SHADER_STAGES && sh->stages[st]; st++) {
			const shaderStage_t *stage = sh->stages[st];
			image_t             *image = stage->bundle[0].image[0];
			const unsigned       blend = stage->stateBits & (GLS_SRCBLEND_BITS | GLS_DSTBLEND_BITS);
			int                  level = 0, w, h, k;
			byte                *pixels;
			vec3_t               sum = { 0, 0, 0 };

			if (!stage->active || !image || blend != (GLS_SRCBLEND_ONE | GLS_DSTBLEND_ONE)) {
				continue;
			}
			if (image->flags & IMGFLAG_MIPMAP) {
				while ((image->uploadWidth >> (level + 1)) >= 8 && (image->uploadHeight >> (level + 1)) >= 8) {
					level++;
				}
			}
			w      = Q_max(1, image->uploadWidth >> level);
			h      = Q_max(1, image->uploadHeight >> level);
			pixels = ri.Hunk_AllocateTempMemory(w * h * 4);
			GL_BindToTMU(image, TB_COLORMAP);
			qglGetTexImageOPM(GL_TEXTURE_2D, level, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
			for (k = 0; k < w * h; k++) {
				sum[0] += pixels[k * 4 + 0] / 255.0f;
				sum[1] += pixels[k * 4 + 1] / 255.0f;
				sum[2] += pixels[k * 4 + 2] / 255.0f;
			}
			ri.Hunk_FreeTempMemory(pixels);
			VectorMA(added, 1.0f / (w * h), sum, added);
		}
	}

	// the painted clouds' colours: their undersides (a darker share), their
	// middle, their lit side (the brightest but the very brightest)
	sky.cloudSeen = numCloud >= 200;
	if (sky.cloudSeen) {
		const float shares[3][2] = { { 0.08f, 0.35f }, { 0.35f, 0.65f }, { 0.8f, 0.97f } };
		vec_t      *outs[3] = { sky.cloudDark, sky.cloudMid, sky.cloudLit };
		int         k, j;

		for (k = 0; k < numCloud; k++) {
			samples[k].key = R_SkyLuma(samples[k].c);
		}
		qsort(samples, numCloud, sizeof(skySample_t), R_SkyCompareSample);
		for (k = 0; k < 3; k++) {
			const int from = (int)(shares[k][0] * numCloud), to = Q_max(from + 1, (int)(shares[k][1] * numCloud));

			VectorClear(outs[k]);
			for (j = from; j < to; j++) {
				VectorAdd(outs[k], samples[j].c, outs[k]);
			}
			VectorScale(outs[k], 1.0f / (to - from), outs[k]);
			// (the added layers' light: most on the lit side)
			VectorMA(outs[k], 0.35f + 0.15f * k, added, outs[k]);
		}
		// the warmest of them, of the brighter half: red over blue
		for (k = 0; k < numCloud; k++) {
			const float l = R_SkyLuma(samples[k].c);

			samples[k].key = samples[k].c[0] - samples[k].c[2] + (l > R_SkyLuma(sky.cloudMid) ? 1.0f : 0.0f);
		}
		qsort(samples, numCloud, sizeof(skySample_t), R_SkyCompareSample);
		{
			const int from = (int)(0.88f * numCloud);

			VectorClear(sky.cloudGlow);
			for (j = from; j < numCloud; j++) {
				VectorAdd(sky.cloudGlow, samples[j].c, sky.cloudGlow);
			}
			VectorScale(sky.cloudGlow, 1.0f / Q_max(1, numCloud - from), sky.cloudGlow);
			VectorMA(sky.cloudGlow, 0.5f, added, sky.cloudGlow);
		}
	}
	// (the samples were sorted over: by height again for the parts below)
	numSamples = numAll;
	for (i = 0; i < numSamples; i++) {
		samples[i] = all[i];
	}

	// round the horizon too: of each part of the sky (so many degrees
	// round, so many up) the bluest third, as by height; where too little of
	// a part was seen, the sky at its height
	{
		const int numCells = SKY_GRAD_EL * SKY_GRAD_AZ;
		int       c, e, a, pass;

		for (i = 0; i < numSamples; i++) {
			const skySample_t *o = &samples[i];

			samples[i].key = o->cell * 4.0f + 1.5f + o->c[2] - (o->c[0] + o->c[1]) * 0.5f;
		}
		qsort(samples, numSamples, sizeof(skySample_t), R_SkyCompareSample);
		for (i = 0, c = 0; c <= numCells; c++) {
			while (i < numSamples && samples[i].cell < c) {
				i++;
			}
			cellStart[c] = i;
		}
		cellStart[numCells] = numSamples;
		for (c = 0; c < numCells; c++) {
			const int n = cellStart[c + 1] - cellStart[c];
			const int from = cellStart[c] + n * 2 / 3;
			vec3_t   *out = &cells[c / SKY_GRAD_AZ][c % SKY_GRAD_AZ];
			int       k;

			VectorClear(*out);
			cellHave[c] = n >= 3;
			if (!cellHave[c]) {
				continue;
			}
			for (k = from; k < cellStart[c + 1]; k++) {
				VectorAdd(*out, samples[k].c, *out);
			}
			VectorScale(*out, 1.0f / (cellStart[c + 1] - from), *out);
		}
		for (e = 0; e < SKY_GRAD_EL; e++) {
			const int bin = Q_min(SKY_GRADIENT - 1, (int)((e + 0.5f) / SKY_GRAD_EL * SKY_GRADIENT));

			for (a = 0; a < SKY_GRAD_AZ; a++) {
				if (!cellHave[e * SKY_GRAD_AZ + a]) {
					VectorCopy(bins[bin], cells[e][a]);
				}
			}
		}
		// smoothed round (wrapping) and up
		for (pass = 0; pass < 3; pass++) {
			static vec3_t tmp[SKY_GRAD_EL][SKY_GRAD_AZ];

			for (e = 0; e < SKY_GRAD_EL; e++) {
				for (a = 0; a < SKY_GRAD_AZ; a++) {
					const int l = (a + SKY_GRAD_AZ - 1) % SKY_GRAD_AZ, r = (a + 1) % SKY_GRAD_AZ;
					const int d = Q_max(0, e - 1), u = Q_min(SKY_GRAD_EL - 1, e + 1);

					VectorScale(cells[e][a], 0.4f, tmp[e][a]);
					VectorMA(tmp[e][a], 0.15f, cells[e][l], tmp[e][a]);
					VectorMA(tmp[e][a], 0.15f, cells[e][r], tmp[e][a]);
					VectorMA(tmp[e][a], 0.15f, cells[d][a], tmp[e][a]);
					VectorMA(tmp[e][a], 0.15f, cells[u][a], tmp[e][a]);
				}
			}
			memcpy(cells, tmp, sizeof(tmp));
		}
		// near straight up every way round is one place
		for (e = SKY_GRAD_EL - 3; e < SKY_GRAD_EL; e++) {
			vec3_t mean = { 0, 0, 0 };
			const float k = (e - (SKY_GRAD_EL - 4)) / 3.0f;

			for (a = 0; a < SKY_GRAD_AZ; a++) {
				VectorMA(mean, 1.0f / SKY_GRAD_AZ, cells[e][a], mean);
			}
			for (a = 0; a < SKY_GRAD_AZ; a++) {
				VectorLerp(cells[e][a], mean, k, cells[e][a]);
			}
		}
		for (e = 0; e < SKY_GRAD_EL; e++) {
			for (a = 0; a < SKY_GRAD_AZ; a++) {
				byte *o = pic + (e * SKY_GRAD_AZ + a) * 4;

				o[0] = (byte)Com_Clamp(0, 255, cells[e][a][0] * 255.0f + 0.5f);
				o[1] = (byte)Com_Clamp(0, 255, cells[e][a][1] * 255.0f + 0.5f);
				o[2] = (byte)Com_Clamp(0, 255, cells[e][a][2] * 255.0f + 0.5f);
				o[3] = 255;
			}
		}
	}
	// (round the horizon it wraps; up it the shader keeps off the edges)
	sky.gradient = R_CreateImage("*skyGradient", pic, SKY_GRAD_AZ, SKY_GRAD_EL, IMGTYPE_COLORALPHA,
		IMGFLAG_NO_COMPRESSION, GL_RGBA8);
	ri.Hunk_FreeTempMemory(all);
	ri.Hunk_FreeTempMemory(samples);

	VectorCopy(bins[2], sky.horizon);
	VectorCopy(bins[SKY_GRADIENT - 4], sky.zenith);
	sky.painted = cloudy;
	{
		const float luma = R_SkyLuma(sky.zenith);
		const float blue = sky.zenith[2] - (sky.zenith[0] + sky.zenith[1]) * 0.5f;

		sky.night = 1.0f - Com_Clamp(0.0f, 1.0f, (luma - 0.06f) / 0.12f);
		sky.grey  = blue < 0.04f && sky.night < 0.5f;
		// what the map's weather looks like, if its file does not say: as
		// much cloud as is painted, heaped up in a blue sky, flat in a grey
		if (!sky.fromFile) {
			sky.map.coverage = Com_Clamp(0.15f, 0.9f, cloudy * 1.1f);
			sky.map.type     = 0.8f;
			if (sky.night > 0.5f) {
				sky.map.coverage = Com_Clamp(0.25f, 0.6f, sky.map.coverage);
			} else if (blue < 0.04f) {
				sky.map.coverage = Q_max(sky.map.coverage, 0.8f);
				sky.map.type     = 0.35f;
			}
			sky.guessed = qtrue;
		}
	}
	if (r_skyCloudsDebug->integer) {
		ri.Printf(PRINT_ALL, "sky clouds: %s zenith %.2f %.2f %.2f horizon %.2f %.2f %.2f night %.2f painted clouds %.2f coverage %.2f%s\n",
			sh->name, sky.zenith[0], sky.zenith[1], sky.zenith[2], sky.horizon[0], sky.horizon[1], sky.horizon[2],
			sky.night, cloudy, sky.map.coverage, sky.guessed ? " (guessed)" : "");
	}
}

/*
=============
RB_SkyCloudsSawSky

The sky shader a view drew (RB_StageIteratorSky): its painted box is where
the colours come from.
=============
*/
void RB_SkyCloudsSawSky(const shader_t *shader)
{
	if (!shader || !shader->sky.outerbox[0] || shader->sky.outerbox[0] == tr.defaultImage) {
		return;
	}
	if (sky.skyShader != shader) {
		sky.skyShader    = shader;
		sky.gradientDone = qfalse;
		sky.domeValid    = qfalse;
	}
}

/*
================================================================
DRAWING
================================================================
*/

static qboolean R_SkyCloudsOn(void)
{
	return r_skyClouds && r_skyClouds->integer && tr.world && tr.skyCloudsShader.program && tr.skyCompositeShader.program
		&& tr.skyDomeFbo && glRefConfig.framebufferObject && qglTexImage3D;
}

static void R_SkyQuad(void)
{
	vec4_t quadVerts[4];
	vec2_t texCoords[4];

	VectorSet4(quadVerts[0], -1, 1, 0, 1);
	VectorSet4(quadVerts[1], 1, 1, 0, 1);
	VectorSet4(quadVerts[2], 1, -1, 0, 1);
	VectorSet4(quadVerts[3], -1, -1, 0, 1);
	texCoords[0][0] = 0; texCoords[0][1] = 1;
	texCoords[1][0] = 1; texCoords[1][1] = 1;
	texCoords[2][0] = 1; texCoords[2][1] = 0;
	texCoords[3][0] = 0; texCoords[3][1] = 0;
	RB_InstantQuad2(quadVerts, texCoords);
}

static void R_SkyDomeUniform(shaderProgram_t *sp)
{
	vec4_t v;

	VectorSet4(v, (float)tr.skyDomeImage->width, (float)tr.skyDomeImage->height, SKY_DOME_UNDER, 1.0f / tr.skyDomeImage->height);
	GLSL_SetUniformVec4(sp, UNIFORM_SKYDOME, v);
}

/*
Some rows of the dome (all of it, the first time, or once the eye has gone
far), marched.
*/
static void RB_SkyCloudsBake(const skyNow_t *now)
{
	shaderProgram_t *sp = &tr.skyCloudsShader;
	FBO_t  *was = glState.currentFBO;
	const int W = tr.skyDomeImage->width, H = tr.skyDomeImage->height;
	const int spread = Com_Clamp(1, 32, r_skyCloudsSpread->integer);
	vec3_t sunDir, sunCol, amb;
	vec4_t v;
	int    rows, y0;
	float  sunI, overcast = R_RainOvercast();
	// a painted sky already grey for the rain is not darkened again for it
	const float rain = now->rain * (sky.grey ? 0.25f : 1.0f);

	if (sky.bakeFrame == tr.frameCount) {
		return;
	}
	sky.bakeFrame = tr.frameCount;
	if (Distance(sky.bakedEye, backEnd.refdef.vieworg) > 30000.0f) {
		sky.domeValid = qfalse;
	}
	if (!sky.domeValid) {
		rows = H;
		y0   = 0;
		sky.domeValid = qtrue;
		sky.bakeBand  = 0;
	} else {
		rows = (H + spread - 1) / spread;
		y0   = (sky.bakeBand % spread) * rows;
		sky.bakeBand++;
	}
	VectorCopy(backEnd.refdef.vieworg, sky.bakedEye);

	R_SkyMakeNoise();
	if (!tr.cloudShadowImage) {
		R_AtmosCloudPixels();
	}

	FBO_Bind(tr.skyDomeFbo);
	qglViewport(0, 0, W, H);
	qglScissor(0, y0, W, Q_min(rows, H - y0));
	GLSL_BindProgram(sp);
	// each march blended with what the texel had (its jitter differs each
	// time): the steps' grain smooths out over a few. All of it new the
	// first time.
	GL_State(GLS_DEPTHTEST_DISABLE | GLS_SRCBLEND_ONE | GLS_DSTBLEND_ZERO);
	if (rows < H) {
		qglBlendColor(0, 0, 0, 0.2f);
		qglBlendFunc(GL_CONSTANT_ALPHA, GL_ONE_MINUS_CONSTANT_ALPHA);
	}
	GL_Cull(CT_TWO_SIDED);

	R_SkyDomeUniform(sp);
	VectorSet4(v, backEnd.refdef.vieworg[0], backEnd.refdef.vieworg[1], backEnd.refdef.vieworg[2], now->groundZ);
	GLSL_SetUniformVec4(sp, UNIFORM_SKYCAM, v);
	VectorSet4(v, now->base, now->top, SKY_EARTH, 900000.0f);
	GLSL_SetUniformVec4(sp, UNIFORM_SKYLAYER, v);
	VectorSet4(v, now->cut, 0.45f + 0.55f * now->type, now->density * 0.0012f, 0.3f + 0.2f * (1.0f - now->type));
	GLSL_SetUniformVec4(sp, UNIFORM_SKYSHAPE, v);
	VectorSet4(v, now->offset[0], now->offset[1], now->invSize, (float)Com_Clamp(16, 192, r_skyCloudsSteps->integer));
	GLSL_SetUniformVec4(sp, UNIFORM_SKYWEATHER, v);
	{
		const float shapeScale = 1.0f / 34000.0f, detailScale = 1.0f / 7000.0f;
		double      d[4];
		float       o[4];
		int         k;

		// the billows drift with the weather, the wisps a little faster
		d[0] = -now->drift[0] * shapeScale;
		d[1] = -now->drift[1] * shapeScale;
		d[2] = -now->drift[0] * detailScale * 1.3;
		d[3] = -now->drift[1] * detailScale * 1.3;
		for (k = 0; k < 4; k++) {
			o[k] = (float)(d[k] - floor(d[k]));
		}
		VectorSet4(v, shapeScale, detailScale,
			r_skyCloudStreaks->value >= 0.0f ? Com_Clamp(0.0f, 8.0f, r_skyCloudStreaks->value) : sky.map.streaks,
			atan2(sky.driftDir[1], sky.driftDir[0]));
		GLSL_SetUniformVec4(sp, UNIFORM_SKYNOISE, v);
		VectorSet4(v, o[0], o[1], o[2], o[3]);
		GLSL_SetUniformVec4(sp, UNIFORM_SKYNOISEOFF, v);
	}

	R_SkySunDir(sunDir);
	R_SkySunColor(sunCol);
	// the sun on a cloud brighter than the sky round it, the moon dimmer
	sunI = Com_Clamp(0.12f, 1.25f, R_SkyLuma(sky.zenith) * 2.6f) * Q_max(0.0f, r_skyCloudsBright->value);
	sunI *= (1.0f - 0.6f * Q_max(rain, overcast)) * sky.map.moon;
	VectorCopy4(sunDir, v);
	v[3] = 1.0f - 0.45f * rain;
	GLSL_SetUniformVec4(sp, UNIFORM_SKYSUNDIR, v);
	VectorScale(sunCol, sunI, v);
	v[3] = 0.7f;
	GLSL_SetUniformVec4(sp, UNIFORM_SKYSUN, v);
	VectorScale(sky.zenith, (1.0f - 0.3f * rain) * Q_max(0.0f, r_skyCloudsBright->value), amb);
	// a grey sky's light is whiter than its blue
	{
		const float l = R_SkyLuma(amb);

		amb[0] += (l - amb[0]) * 0.35f;
		amb[1] += (l - amb[1]) * 0.35f;
		amb[2] += (l - amb[2]) * 0.35f;
	}
	{
		vec4_t bottom;
		const float bright = Q_max(0.0f, r_skyCloudsBright->value);

		// the bottoms: the sky round the horizon and the ground's light back up
		VectorAdd(sky.horizon, sky.zenith, bottom);
		VectorScale(bottom, 0.42f * bright, bottom);
		// where the painted sky has clouds, as they were painted: their
		// middle all round, their undersides under them (the shader takes
		// 0.7 of it there), and the sun the rest of the way to their lit side
		if (sky.cloudSeen) {
			const float dim = 1.0f - 0.15f * rain;
			vec3_t      sun;
			int         k;

			const float glow = sky.map.glow;

			VectorScale(sky.cloudMid, 0.95f * dim * bright, amb);
			VectorScale(sky.cloudDark, dim * bright / 0.7f, bottom);
			for (k = 0; k < 3; k++) {
				// a dawn's: the low sun's light on them its colour, their
				// undersides lit by it too (the afterglow)
				const float lit = sky.cloudLit[k] + (sky.cloudGlow[k] * 1.1f - sky.cloudLit[k]) * glow;

				sun[k] = Q_max(0.02f, lit - sky.cloudMid[k] * 0.6f) * 1.3f;
				bottom[k] += (sky.cloudGlow[k] * 0.85f / 0.7f - bottom[k]) * glow * 0.6f * dim * bright;
			}
			VectorScale(sun, bright * (1.0f - 0.6f * Q_max(rain, overcast)) * sky.map.moon, v);
			v[3] = 0.7f;
			GLSL_SetUniformVec4(sp, UNIFORM_SKYSUN, v);
		}
		VectorCopy(amb, v);
		v[3] = 1600000.0f;
		GLSL_SetUniformVec4(sp, UNIFORM_SKYAMBTOP, v);
		VectorCopy(bottom, v);
		// toward the sun they glow less under a deck (a rain sky's thin edges were lightning)
		v[3] = 1.0f - 0.75f * Com_Clamp(0.0f, 1.0f, (now->coverage - 0.7f) / 0.25f);
		GLSL_SetUniformVec4(sp, UNIFORM_SKYAMBBOTTOM, v);
	}
	// (a moonless night's haze: none of the painted moonlit glow)
	VectorScale(sky.horizon, R_SkyMoonless(), v);
	v[3] = (float)(sky.bakeBand / spread % 64);
	GLSL_SetUniformVec4(sp, UNIFORM_SKYHORIZON, v);

	GL_BindToTMU(tr.cloudShadowImage ? tr.cloudShadowImage : tr.whiteImage, TB_COLORMAP);
	GL_BindMultiTexture(GL_TEXTURE0 + TB_SPECULARMAP, GL_TEXTURE_3D, sky.shape);
	GL_BindMultiTexture(GL_TEXTURE0 + TB_NORMALMAP, GL_TEXTURE_3D, sky.detail);
	R_SkyQuad();
	// (as GL_State has it)
	qglBlendFunc(GL_ONE, GL_ZERO);

	FBO_Bind(was);
}

/*
=============
RB_SkyClouds

The clouds over a view's sky: what is left of it at the far plane, once the
opaque world is drawn. In the view that drew the sky (a portal's sky view
draws it for the view it is in), and in the water's mirror.
=============
*/
void RB_SkyClouds(void)
{
	const viewParms_t *vp = &backEnd.viewParms;
	shaderProgram_t   *sp = &tr.skyCompositeShader;
	const float        flash = R_RainFlash();
	skyNow_t           now;
	vec4_t             v;
	vec3_t             sunDir, sunCol;
	float              replace, horizon;

	if (!R_SkyCloudsOn() || backEnd.depthFill || backEnd.projection2D
		|| (vp->flags & (VPF_DEPTHSHADOW | VPF_SHADOWMAP)) || (backEnd.refdef.rdflags & RDF_NOWORLDMODEL)) {
		return;
	}
	if (tr.renderCubeFbo && vp->targetFbo == tr.renderCubeFbo) {
		return;
	}
	// only where the painted sky was drawn (or lightning has cleared it)
	if (!backEnd.skyRenderedThisView && !(r_fastsky->integer && flash > 0.0f && sky.skyShader)) {
		return;
	}
	if (!sky.skyShader) {
		return;
	}
	if (vp->isPortalSky) {
		sky.drawnFrame = tr.frameCount;
	} else if (sky.drawnFrame == tr.frameCount && !(vp->flags & VPF_WATERREFLECT)) {
		return;
	}
	if (!sky.gradientDone) {
		R_SkyCloudsGradient(sky.skyShader);
	}
	if (!sky.gradient) {
		return;
	}

	R_GpuTimerBegin(GPUTIMER_SKY);
	R_SkyWeatherNow(&now);
	RB_SkyCloudsBake(&now);

	qglViewport(vp->viewportX, vp->viewportY, vp->viewportWidth, vp->viewportHeight);
	qglScissor(vp->viewportX, vp->viewportY, vp->viewportWidth, vp->viewportHeight);
	GLSL_BindProgram(sp);
	// at the far plane: only where the sky is (drawn at depth 1, or cleared)
	GL_State(GLS_DEPTHFUNC_EQUAL | GLS_SRCBLEND_ONE | GLS_DSTBLEND_SRC_ALPHA);
	GL_Cull(CT_TWO_SIDED);
	qglDepthRange(0.0, 1.0);

	{
		const float tanX = tan(vp->fovX * M_PI / 360.0f), tanY = tan(vp->fovY * M_PI / 360.0f);

		GLSL_SetUniformVec3(sp, UNIFORM_VIEWFORWARD, vp->ori.axis[0]);
		VectorScale(vp->ori.axis[1], tanX, v);
		GLSL_SetUniformVec3(sp, UNIFORM_VIEWLEFT, v);
		VectorScale(vp->ori.axis[2], tanY, v);
		GLSL_SetUniformVec3(sp, UNIFORM_VIEWUP, v);
	}
	VectorSet4(v, (float)vp->viewportX, (float)vp->viewportY, 1.0f / vp->viewportWidth, 1.0f / vp->viewportHeight);
	GLSL_SetUniformVec4(sp, UNIFORM_SKYVIEW, v);
	R_SkyDomeUniform(sp);

	replace = Com_Clamp(0.0f, 1.0f, sky.map.replace * Com_Clamp(0.0f, 1.0f, r_skyCloudsReplace->value));
	// a night the sky line has moonless: the painted sky is a moonlit one
	// (its glowing clouds, its stars), which must not show where the cloud
	// thins: the made one behind them, whatever r_skyCloudsReplace says
	if (sky.night > 0.5f) {
		replace = Q_max(replace, 1.0f - sky.map.moon);
	}
	// under lightning (r_fastsky cleared the painted sky) all of it is made
	if (!backEnd.skyRenderedThisView) {
		replace = 1.0f;
	}
	horizon = DEG2RAD(sky.map.horizon);
	VectorSet4(v, replace, horizon * 0.25f, horizon + DEG2RAD(6.0f), flash);
	GLSL_SetUniformVec4(sp, UNIFORM_SKYBLEND, v);

	R_SkySunDir(sunDir);
	R_SkySunColor(sunCol);
	VectorCopy(sunDir, v);
	v[3] = cos(DEG2RAD(0.55f));
	GLSL_SetUniformVec4(sp, UNIFORM_SKYSUNDIR, v);
	VectorScale(sunCol, Com_Clamp(0.0f, 1.0f, 1.0f - sky.night) * sky.map.moon, v);
	// no sun in a sky that has none, nor through the rain
	v[3] = (s_sun.exists ? 1.0f : 0.0f) * Com_Clamp(0.0f, 1.0f, r_skyCloudsSun->value) * (1.0f - now.rain);
	GLSL_SetUniformVec4(sp, UNIFORM_SKYSUN, v);
	// the stars of a night sky (none in the rain)
	// (a moonless night's sky darker than the painted moonlit one, its
	// stars fainter through the haze)
	VectorSet4(v, 0.8f * now.rain * (sky.grey ? 0.25f : 1.0f), (1.0f - 0.3f * now.rain * (sky.grey ? 0.25f : 1.0f)) * R_SkyMoonless(),
		Com_Clamp(0.0f, 1.0f, (sky.night - 0.3f) / 0.5f) * Q_max(0.0f, r_skyStars->value) * (1.0f - now.rain) * 0.6f
			* (0.4f + 0.6f * R_SkyMoonless()),
		(float)fmod(backEnd.refdef.floatTime, 3600.0));
	GLSL_SetUniformVec4(sp, UNIFORM_SKYTINT, v);

	// the map's distance fog over the sky at the horizon (as high as so much
	// of its distance, over the range it thickens through)
	VectorClear4(v);
	if (backEnd.globalFogEnabled && backEnd.globalFogInvRange > 0.0f && r_skyCloudsFog->value > 0.0f) {
		VectorCopy(backEnd.globalFogColor, v);
		v[3] = r_skyCloudsFog->value * vp->farplane_distance * backEnd.globalFogInvRange;
	}
	GLSL_SetUniformVec4(sp, UNIFORM_SKYFOG, v);

	GL_BindToTMU(tr.skyDomeImage, TB_COLORMAP);
	GL_BindToTMU(sky.gradient, TB_NORMALMAP);
	R_SkyQuad();
	R_GpuTimerEnd(GPUTIMER_SKY);
}

/*
=============
R_SkyCloudsShadows

The clouds' shadows (shadowmask_fp.glsl), when they are these clouds': as
R_AtmosCloudShadows has them, and where the weather is cut. False when the
sky has none of its own (the map's `clouds` line, if any, is used).
=============
*/
qboolean R_SkyCloudsShadows(vec4_t out, vec4_t cut)
{
	skyNow_t now;
	vec3_t   L;
	float    zc, lz;

	if (!R_SkyCloudsOn() || !sky.skyShader || r_skyCloudShadows->value <= 0.0f) {
		return qfalse;
	}
	R_SkyWeatherNow(&now);
	VectorNormalize2(tr.sunDirection, L);
	lz = Q_max(L[2], 0.2f);
	// (a third of the way into the layer, about where most of a cloud is)
	zc = now.groundZ + now.base + (now.top - now.base) * 0.2f;
	out[0] = Com_Clamp(0.0f, 1.0f, r_skyCloudShadows->value) * Com_Clamp(0.0f, 1.0f, 0.55f + 0.45f * now.type + 0.3f * now.rain)
		* (1.0f - 0.6f * now.rain);
	out[1] = now.invSize;
	out[2] = now.offset[0] + L[0] * zc / lz * now.invSize;
	out[3] = now.offset[1] + L[1] * zc / lz * now.invSize;
	out[2] -= floor(out[2]);
	out[3] -= floor(out[3]);
	cut[0] = now.cut - 0.1f;
	cut[1] = now.cut + 0.1f;
	cut[2] = cut[3] = 0.0f;
	return qtrue;
}

/*
=============
R_SkyCloudsSunShown

How much of the sun shows past the clouds, for its flare: the weather where
its ray from the eye goes through the layer, eased.
=============
*/
float R_SkyCloudsSunShown(void)
{
	const byte *pic;
	const int   ms = ri.Milliseconds();
	skyNow_t    now;
	vec3_t      L;
	float       dt, target = 1.0f;

	if (R_SkyCloudsOn() && sky.skyShader && (pic = R_AtmosCloudPixels()) != NULL) {
		float z, wm, t;
		int   k;

		R_SkyWeatherNow(&now);
		R_SkySunDir(L);
		// two heights in the layer: a cloud seen at either hides it
		for (k = 0, wm = 0.0f; k < 2; k++) {
			z = now.base + (now.top - now.base) * (0.15f + 0.25f * k);
			t = z / Q_max(L[2], 0.05f);
			{
				const float x = backEnd.refdef.vieworg[0] + L[0] * t, y = backEnd.refdef.vieworg[1] + L[1] * t;
				const float c = R_SkyField(pic, x * now.invSize, y * now.invSize, now.offset[0], now.offset[1]);
				float       s = Com_Clamp(0.0f, 1.0f, (c - (now.cut - 0.1f)) / 0.2f);

				s  = s * s * (3.0f - 2.0f * s);
				wm = Q_max(wm, s);
			}
		}
		target = 1.0f - Com_Clamp(0.0f, 1.0f, wm * 1.4f) * (0.8f + 0.2f * now.type);
		target *= 1.0f - 0.9f * now.rain;
	}
	dt = Com_Clamp(0.0f, 0.25f, (ms - sky.sunMs) * 0.001f);
	sky.sunMs = ms;
	sky.sunShown += (target - sky.sunShown) * (1.0f - exp(-4.0f * dt));
	return Com_Clamp(0.0f, 1.0f, sky.sunShown);
}

/*
================================================================
THE MAP AND COMMANDS
================================================================
*/

/*
=============
R_SkyCloudsLoadWorld

The map's sky (the atmos file's `sky` line, R_AtmosSkyLine), as it loads.
=============
*/
void R_SkyCloudsLoadWorld(void)
{
	float v[12];
	int   n = R_AtmosSkyLine(v, 12);

	sky.map.coverage = 0.45f;
	sky.map.type     = 0.75f;
	sky.map.base     = 55000.0f;
	sky.map.thick    = 60000.0f;
	sky.map.speed    = 650.0f;
	sky.map.replace  = 1.0f;
	sky.map.horizon  = 4.0f;
	sky.map.density  = 1.0f;
	sky.map.dir      = -1.0f;
	sky.map.streaks  = 0.0f;
	sky.map.glow     = 0.0f;
	sky.map.moon     = 1.0f;
	sky.fromFile     = n > 0;
	sky.guessed      = qfalse;
	if (n > 0) sky.map.coverage = Com_Clamp(0.0f, 1.0f, v[0]);
	if (n > 1) sky.map.type     = Com_Clamp(0.0f, 1.0f, v[1]);
	if (n > 2) sky.map.base     = Q_max(4000.0f, v[2]);
	if (n > 3) sky.map.thick    = Q_max(2000.0f, v[3]);
	if (n > 4) sky.map.replace  = Com_Clamp(0.0f, 1.0f, v[4]);
	if (n > 5) sky.map.horizon  = Com_Clamp(-5.0f, 45.0f, v[5]);
	if (n > 6) sky.map.density  = Com_Clamp(0.05f, 8.0f, v[6]);
	if (n > 7) sky.map.speed    = Q_max(0.0f, v[7]);
	if (n > 8) sky.map.dir      = v[8] < 0.0f ? -1.0f : (float)fmod(v[8], 360.0);
	if (n > 9) sky.map.streaks  = Com_Clamp(0.0f, 8.0f, v[9]);
	if (n > 10) sky.map.glow    = Com_Clamp(0.0f, 1.0f, v[10]);
	if (n > 11) sky.map.moon    = Com_Clamp(0.0f, 1.0f, v[11]);
	sky.drift[0] = sky.drift[1] = 0.0;
	sky.driftTime = 0.0;
	sky.driftDir[0] = sky.driftDir[1] = 0.0f;

	sky.override     = qfalse;
	sky.skyShader    = NULL;
	sky.gradientDone = qfalse;
	sky.gradient     = NULL;  // (went with the last map's images)
	sky.domeValid    = qfalse;
	sky.drawnFrame   = -1;
	sky.sunShown     = 1.0f;
	sky.sunMs        = ri.Milliseconds();
	VectorSet(sky.zenith, 0.45f, 0.6f, 0.85f);
	VectorSet(sky.horizon, 0.7f, 0.75f, 0.82f);
	sky.night = 0.0f;
	sky.cloudSeen = qfalse;
}

static const struct {
	const char *name;
	float       coverage, type, density;
} skyPresets[] = {
	{ "clear",    0.08f, 0.85f, 0.8f },
	{ "fair",     0.32f, 0.9f,  1.0f },
	{ "cloudy",   0.6f,  0.65f, 1.1f },
	{ "overcast", 0.92f, 0.3f,  1.3f },
	{ "storm",    1.0f,  0.55f, 2.2f },
};

static void R_SkyWeather_f(void)
{
	skyNow_t now;
	float    cov, type, density, seconds = 20.0f;
	int      i;

	if (ri.Cmd_Argc() < 2) {
		ri.Printf(PRINT_ALL, "usage: skyweather <clear|fair|cloudy|overcast|storm|map|coverage 0-1> [type 0-1 (flat to heaped)] [seconds]\n");
		return;
	}
	if (!tr.world) {
		return;
	}
	R_SkyWeatherNow(&now);
	if (!Q_stricmp(ri.Cmd_Argv(1), "map")) {
		cov     = sky.map.coverage;
		type    = sky.map.type;
		density = sky.map.density;
		if (ri.Cmd_Argc() > 2) {
			seconds = atof(ri.Cmd_Argv(2));
		}
	} else {
		for (i = 0; i < ARRAY_LEN(skyPresets); i++) {
			if (!Q_stricmp(ri.Cmd_Argv(1), skyPresets[i].name)) {
				break;
			}
		}
		if (i < ARRAY_LEN(skyPresets)) {
			cov     = skyPresets[i].coverage;
			type    = skyPresets[i].type;
			density = skyPresets[i].density;
			if (ri.Cmd_Argc() > 2) {
				seconds = atof(ri.Cmd_Argv(2));
			}
		} else {
			cov     = Com_Clamp(0.0f, 1.0f, atof(ri.Cmd_Argv(1)));
			type    = ri.Cmd_Argc() > 2 ? Com_Clamp(0.0f, 1.0f, atof(ri.Cmd_Argv(2))) : now.type;
			density = sky.map.density;
			if (ri.Cmd_Argc() > 3) {
				seconds = atof(ri.Cmd_Argv(3));
			}
		}
	}
	// from the weather as it is now (before the rain's share)
	if (sky.override) {
		const int   ms = ri.Milliseconds() - sky.startMs;
		const float f  = sky.lengthMs > 0 ? Com_Clamp(0.0f, 1.0f, ms / (float)sky.lengthMs) : 1.0f;
		const float e  = f * f * (3.0f - 2.0f * f);

		sky.fromCov     = sky.fromCov + (sky.toCov - sky.fromCov) * e;
		sky.fromType    = sky.fromType + (sky.toType - sky.fromType) * e;
		sky.fromDensity = sky.fromDensity + (sky.toDensity - sky.fromDensity) * e;
	} else {
		sky.fromCov     = sky.map.coverage;
		sky.fromType    = sky.map.type;
		sky.fromDensity = sky.map.density;
	}
	sky.toCov     = cov;
	sky.toType    = type;
	sky.toDensity = density;
	sky.startMs   = ri.Milliseconds();
	sky.lengthMs  = (int)(Q_max(0.0f, seconds) * 1000.0f);
	sky.override  = qtrue;
	ri.Printf(PRINT_ALL, "sky weather: coverage %.2f type %.2f density %.2f over %.0f s\n", cov, type, density, seconds);
}

static void R_SkyWind_f(void)
{
	if (ri.Cmd_Argc() < 2) {
		ri.Printf(PRINT_ALL, "usage: skywind <degrees the clouds drift to (0 +x, 90 +y)|map> [speed x]\n"
			"  now: r_skyCloudsDir %s r_skyCloudsSpeed %s\n", r_skyCloudsDir->string, r_skyCloudsSpeed->string);
		return;
	}
	ri.Cvar_Set("r_skyCloudsDir", !Q_stricmp(ri.Cmd_Argv(1), "map") ? "-1" : ri.Cmd_Argv(1));
	if (ri.Cmd_Argc() > 2) {
		ri.Cvar_Set("r_skyCloudsSpeed", ri.Cmd_Argv(2));
	}
}

static void R_SkyInfo_f(void)
{
	skyNow_t now;

	if (!tr.world) {
		ri.Printf(PRINT_ALL, "no map\n");
		return;
	}
	R_SkyWeatherNow(&now);
	ri.Printf(PRINT_ALL, "sky clouds %s (r_skyClouds %d): sky %s\n", R_SkyCloudsOn() ? "on" : "off", r_skyClouds->integer,
		sky.skyShader ? sky.skyShader->name : "(none seen yet)");
	ri.Printf(PRINT_ALL, "  the map's: coverage %.2f%s type %.2f layer %.0f-%.0f units, replace %.2f, horizon %.1f deg, density %.2f, drift %.0f/s\n",
		sky.map.coverage, sky.fromFile ? " (atmos file)" : (sky.guessed ? " (guessed from the painted sky)" : ""), sky.map.type,
		sky.map.base, sky.map.base + sky.map.thick, sky.map.replace, sky.map.horizon, sky.map.density, sky.map.speed);
	ri.Printf(PRINT_ALL, "  now: coverage %.2f type %.2f density %.2f rain %.2f (cut %.3f)%s\n", now.coverage, now.type, now.density,
		now.rain, now.cut, sky.override ? " (skyweather)" : "");
	ri.Printf(PRINT_ALL, "  drifting to %.0f deg (%s), x%.2f speed\n", RAD2DEG(atan2(sky.driftDir[1], sky.driftDir[0])),
		r_skyCloudsDir->value >= 0.0f ? "r_skyCloudsDir" : (sky.map.dir >= 0.0f ? "the sky line" : "the map's wind"),
		r_skyCloudsSpeed->value);
	ri.Printf(PRINT_ALL, "  painted sky: zenith %.2f %.2f %.2f, horizon %.2f %.2f %.2f, night %.2f, clouds %.2f; ground at %.0f; sun %s\n",
		sky.zenith[0], sky.zenith[1], sky.zenith[2], sky.horizon[0], sky.horizon[1], sky.horizon[2], sky.night, sky.painted, now.groundZ,
		s_sun.exists ? "from the map" : "none (a default for the light)");
	if (sky.cloudSeen) {
		ri.Printf(PRINT_ALL, "  painted clouds: lit %.2f %.2f %.2f, middle %.2f %.2f %.2f, under %.2f %.2f %.2f\n", sky.cloudLit[0],
			sky.cloudLit[1], sky.cloudLit[2], sky.cloudMid[0], sky.cloudMid[1], sky.cloudMid[2], sky.cloudDark[0], sky.cloudDark[1],
			sky.cloudDark[2]);
		ri.Printf(PRINT_ALL, "  painted clouds' warmest %.2f %.2f %.2f, used %.2f (the sky line's glow)\n", sky.cloudGlow[0],
			sky.cloudGlow[1], sky.cloudGlow[2], sky.map.glow);
		ri.Printf(PRINT_ALL, "  the sun (the moon) on them: %.2f (the sky line's moon)\n", sky.map.moon);
	}
	ri.Printf(PRINT_ALL, "  world: %.0f %.0f %.0f to %.0f %.0f %.0f\n", tr.world->bmodels[0].bounds[0][0], tr.world->bmodels[0].bounds[0][1],
		tr.world->bmodels[0].bounds[0][2], tr.world->bmodels[0].bounds[1][0], tr.world->bmodels[0].bounds[1][1], tr.world->bmodels[0].bounds[1][2]);
}

void R_SkyCloudsInit(void)
{
	r_skyClouds = ri.Cvar_Get("r_skyClouds", "1", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_skyClouds, "Clouds in the sky as volumes, lit by the map's sun and drifting on its wind, the weather from the map's atmos file (sky line) or guessed from its painted sky (GL2). 0: the painted sky as it was");
	r_skyCloudsReplace = ri.Cvar_Get("r_skyCloudsReplace", "1", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_skyCloudsReplace, "With r_skyClouds: how much of the painted sky above the horizon gives way to one made of its own colours, with the sun in it (0: the clouds over the painted sky, painted clouds and all)");
	r_skyCloudsSteps = ri.Cvar_Get("r_skyCloudsSteps", "64", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_skyCloudsSteps, "Steps through the clouds for each way to look: more is finer and slower");
	r_skyCloudsSpread = ri.Cvar_Get("r_skyCloudsSpread", "12", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_skyCloudsSpread, "Over how many frames the whole sky's clouds are marched once (each frame a part): fewer is smoother drift and costs more a frame");
	r_skyCloudsBright = ri.Cvar_Get("r_skyCloudsBright", "1", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_skyCloudsBright, "How bright the clouds are lit, x");
	r_skyCloudsSun = ri.Cvar_Get("r_skyCloudsSun", "1", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_skyCloudsSun, "With r_skyCloudsReplace: the sun's disc and glow in the made sky, where the map has a sun (0: none)");
	r_skyCoverage = ri.Cvar_Get("r_skyCoverage", "-1", 0);
	ri.Cvar_SetDescription(r_skyCoverage, "How much of the sky the clouds cover, 0 to 1, over the map's and skyweather's (-1: theirs)");
	r_skyCloudType = ri.Cvar_Get("r_skyCloudType", "-1", 0);
	ri.Cvar_SetDescription(r_skyCloudType, "The clouds' kind, 0 flat sheets to 1 heaped up, over the map's and skyweather's (-1: theirs)");
	r_skyCloudShadows = ri.Cvar_Get("r_skyCloudShadows", "0.7", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_skyCloudShadows, "With r_skyClouds and r_sunShadows: how dark the sky's clouds' shadows are on what the sun lights, 0 to 1 (0: the map's own clouds line, if any)");
	r_skyCloudsDir = ri.Cvar_Get("r_skyCloudsDir", "-1", 0);
	ri.Cvar_SetDescription(r_skyCloudsDir, "Where the sky's clouds drift to, as a yaw in degrees (0 +x, 90 +y); they turn to it over a few seconds. -1: the map's (its sky line, else its wind)");
	r_skyCloudStreaks = ri.Cvar_Get("r_skyCloudStreaks", "-1", 0);
	ri.Cvar_SetDescription(r_skyCloudStreaks, "How drawn out along the wind the sky's clouds are, 0 not to 3 long streaks, over the map's sky line (-1: the map's)");
	r_skyStars = ri.Cvar_Get("r_skyStars", "1", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_skyStars, "With r_skyClouds: how bright the stars are in a night sky, behind the clouds (0: none)");
	r_skyCloudsSpeed = ri.Cvar_Get("r_skyCloudsSpeed", "1", 0);
	ri.Cvar_SetDescription(r_skyCloudsSpeed, "How fast the sky's clouds drift, x the map's (0 still)");
	r_skyCloudsFog = ri.Cvar_Get("r_skyCloudsFog", "0.12", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_skyCloudsFog, "How high over the horizon a map's distance fog (its farplane) covers the sky, as a share of the fog's distance: the world far off fades into it, so the sky round it does (0: the sky is not fogged)");
	r_skyCloudsDebug = ri.Cvar_Get("r_skyCloudsDebug", "0", CVAR_CHEAT);
	ri.Cvar_SetDescription(r_skyCloudsDebug, "1: print what the painted sky was read as");

	ri.Cmd_AddCommand("skyweather", R_SkyWeather_f);
	ri.Cmd_AddCommand("skyinfo", R_SkyInfo_f);
	ri.Cmd_AddCommand("skywind", R_SkyWind_f);
	sky.drawnFrame = -1;
	sky.bakeFrame  = -1;
	sky.sunShown   = 1.0f;
}

void R_SkyCloudsShutdown(void)
{
	ri.Cmd_RemoveCommand("skyweather");
	ri.Cmd_RemoveCommand("skyinfo");
	ri.Cmd_RemoveCommand("skywind");
	if (sky.shape) {
		qglDeleteTextures(1, &sky.shape);
	}
	if (sky.detail) {
		qglDeleteTextures(1, &sky.detail);
	}
	sky.shape = sky.detail = 0;
	sky.gradient     = NULL;
	sky.gradientDone = qfalse;
	sky.skyShader    = NULL;
	sky.domeValid    = qfalse;
}
