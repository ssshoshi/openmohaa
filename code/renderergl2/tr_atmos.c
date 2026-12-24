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

// tr_atmos.c -- a map's atmosphere, and the grade of the finished picture
//
// Added in OPM. What is a map's own about its air and its light is read from
// atmos/<map>.txt, a line a setting (`atmosreload` reads it again,
// `atmosinfo` prints it). So far that is its grade: the colour of the
// finished picture, after the tone map (r_grade, glsl/tonemap_fp.glsl), as a
// film is graded: cold and blue for the snow, warm for the desert.
//
//     // the darks toward blue, the whole a little less coloured
//     grade lift        0.00 0.01 0.03
//     grade gamma       1 1 1
//     grade gain        0.98 0.99 1.02
//     grade contrast    1.05
//     grade saturation  0.9
//     grade vibrance    0.2
//     grade vignette    0.2
//     grade grain       0.1
//
// lift raises (or tints) the darks and leaves white where it is, gain scales
// everything, gamma bends the middle (over 1: brighter). contrast spreads
// the tones about middle grey, saturation scales the colour, vibrance adds
// colour to what has little and leaves what is vivid. vignette darkens the
// corners, grain is film grain; both 0 to 1.
//
// The player's own grade is the r_grade* cvars, which are applied with the
// map's: r_gradeMap says how much of the map's is taken.
//
// The wind and the clouds:
//
//     // where the wind blows to (degrees, as yaw: 0 is +x, 90 +y), how
//     // hard, and how gusty (0 steady, 1 as any map is, to 2)
//     wind    120 1.2 1
//     // the clouds' shadows: how dark (0 to 1), how big a cloud is (units),
//     // how fast they drift (units a second)
//     clouds  0.5 2600 45
//
// The wind is the one the ground cover leans with and the clouds drift on,
// and the cgame's rain slant and smoke are given it (vss_wind_x, vss_wind_y);
// with no line it blows as it always did. It comes in gusts (r_windGusts,
// glsl/lightall_vp.glsl): fronts of harder wind carried downwind across the
// map, in bursts with lulls between, each from a quarter of its own up to
// some 40 degrees off, under which the grass leans over and flutters. The clouds' shadows drift
// over what the sun lights (glsl/shadowmask_fp.glsl): the sun's light dimmed
// under them, along its rays, so a wall's shadow meets the ground's. A map
// has none until its file says so; r_cloudShadows scales them.
//
// The sky's clouds (r_skyClouds, tr_skyclouds.c):
//
//     // how much of the sky they cover (0 to 1), their kind (0 flat
//     // sheets, 1 heaped up), the layer's bottom over the map's ground and
//     // how thick it is (units), how much of the painted sky gives way to
//     // one made of its colours (0 to 1), the horizon (degrees) under which
//     // the painted sky stays, how thick they are to see through (x), how
//     // fast they drift on a wind of 1 (units a second), where to
//     // (degrees, as the wind's; -1: with the wind), how drawn out
//     // into streaks along it (0 not, 3 long; their shadows stay round),
//     // and how much they glow in the painted clouds' warmest colour (0 to
//     // 1: a dawn's or a dusk's, the sun low under them), and how much
//     // the sun (at night the moon) lights them and shows in the sky (0
//     // to 1: 0 a moonless night, lit only by the sky's own dim light)
//     sky     0.4 0.8 55000 60000 1 4 1 650 90 0 0 1
//
// With no sky line the weather is guessed from the painted sky (blue fair,
// grey overcast); rain covers it over. Their shadows take the place of the
// clouds line's while r_skyClouds is on.
//
// The map's sun (at night its moon), as what is drawn now lights with it:
//
//     // how much of it (0 to 1): 0 none, a moonless night
//     sunlight 0
//
// It scales what the renderer lights with the sun as the map goes: the
// sun's shadows, its light on the models and the realtime lights' sun. The
// lightmaps keep the light the map's compiler baked into them. Read as the
// map loads (atmosreload leaves the realtime lights as they were).
//
// The ground:
//
//     // its patches: how strong (0 none, 0.5 as any map has them), how big
//     // (units); then how much of the far look (0 to 1), how far off it is
//     // whole (units), and how far the texture is pushed out of true (in
//     // tiles)
//     ground  0.5 900 0.5 1500 0.2
//
// A ground texture is one small picture laid out again and again, which
// shows as soon as a field, a yard or a beach is seen whole. The world's
// ground (terrain, and the faces the map has as grass, dirt, sand, mud,
// gravel or snow) is drawn in patches a little lighter and darker, warmer
// and cooler across the map; its texture is pushed a little out of true,
// this way and that over a few tiles' length, so that its repeat is no
// straight row; and far off, where a tile is a few pixels and its repeat a
// grid, it is blended with itself laid several times the size
// (glsl/lightall_fp.glsl, USE_GROUNDVARY: a lightall of the ground's own,
// so nothing else pays for it). The last two are for earth only, lying
// level: the terrain, and brushwork that is grass, dirt, sand, mud or
// gravel and nowhere wood or metal. What snow lies on (roofs, steps,
// bunker walls), a picture made to be laid once (a crater, a path's
// border: R_AtmosImageTiles), what runs one way (furrows, planks) and what
// is no ground to lie on (a cliff, a painted line of trees) keep their
// place and take the patches alone. Every map has it, at the numbers above
// without a line; r_groundVariation scales the patches and the push,
// r_groundFar the far look. `atmosinfo ground` lists what is ground on the
// map and which of it takes the patches alone.
//
// What grows on the ground (r_groundCover, tr_groundcover.c), one line a
// ground: grass, snow, gravel, sand or mud, as the map's shaders name it
// (surfaceparm). How thick, of r_groundCoverDensity, then what grows there
// and how much of it, any of: grass weeds flowers dead scrub reeds dry.
//
//     // the desert: dry scrub and yellowed grass on the stony ground
//     cover gravel 0.25 scrub 0.5 dry 0.5
//     // no flowers in this field, and no reeds by its pond
//     cover grass 1 flowers 0 reeds 0
//
// On grass ground weeds and flowers grow in patches among the grass and the
// grass is what is left over; reeds is the chance a tuft at a water's edge is
// a reed. On the others the shares are of each other. Snow ground grows dead
// grass at 0.5 unless a map says otherwise, gravel and sand nothing; only
// terrain is taken for them, not brushes (the roofs and beams are snow too).
// Mud (and dirt) grows reeds at a water's edge and nothing anywhere else.
// The ground cover reads it as the map loads, so it takes a map reload.

#include "tr_local.h"

cvar_t *r_grade;
static cvar_t *r_gradeMap;
static cvar_t *r_gradeContrast;
static cvar_t *r_gradeSaturation;
static cvar_t *r_gradeVibrance;
static cvar_t *r_gradeLift;
static cvar_t *r_gradeGamma;
static cvar_t *r_gradeGain;
static cvar_t *r_gradeVignette;
static cvar_t *r_gradeGrain;
static cvar_t *r_wind;
static cvar_t *r_windGusts;
static cvar_t *r_cloudShadows;
static cvar_t *r_groundVariation;
static cvar_t *r_groundFar;

#define WIND_YAW_DEFAULT 36.87f // the ground cover's wind as it always was: (0.8, 0.6)
#define CLOUD_SIZE       CLOUD_IMAGE_SIZE
// the ground of a map with no ground line
#define GROUND_PATCHES   0.5f
#define GROUND_SIZE      900.0f
#define GROUND_FAR       0.5f
#define GROUND_FAR_DIST  1500.0f
#define GROUND_WARP      0.2f
// what is ground by its surface flags; what of it is earth, to lay out of
// true (snow is put on every roof, wall and step it lies on); and what is
// built, which never is (a plank floor is mud to walk on in the rain)
#define GROUND_FLAGS     (SURF_GRASS | SURF_DIRT | SURF_SAND | SURF_MUD | SURF_GRAVEL | SURF_SNOW)
#define EARTH_FLAGS      (SURF_GRASS | SURF_DIRT | SURF_SAND | SURF_MUD | SURF_GRAVEL)
#define BUILT_FLAGS      (SURF_WOOD | SURF_METAL | SURF_GLASS | SURF_PAPER | SURF_CARPET | SURF_GRILL)

typedef struct {
	vec3_t lift, gamma, gain;
	float  contrast, saturation, vibrance, vignette, grain;
} grade_t;

static struct {
	char     file[MAX_QPATH];
	qboolean found;
	qboolean graded; // the file has a grade line
	grade_t  grade;
	qboolean windSet; // the file has a wind line
	float    windYaw, windStrength, windGusts;
	float    cloudDark, cloudSize, cloudSpeed;
	float    sky[12];  // the sky line's numbers (tr_skyclouds.c)
	int      numSky;
	qboolean groundSet; // the file has a ground line
	float    groundPatches, groundSize, groundFar, groundFarDist, groundWarp;
	qboolean windGiven; // the cgame's wind cvars are this map's
	atmosCover_t cover[GC_NUM_GROUNDS];
	float    sunlight;  // the sunlight line: how much of the map's sun (moon) lights it
	// the map's sun as worldspawn had it, before the sunlight line
	char      sunMap[MAX_QPATH];
	suninfo_t sunWas;
	qboolean  sunShadowsWas;
} atmos;

const char *gcKindNames[GC_NUM_KINDS]   = { "grass", "grass2", "weeds", "flowers", "dead", "scrub", "reeds", "dry" };
const char *gcGroundNames[GC_NUM_GROUNDS] = { "grass", "snow", "gravel", "sand", "mud" };

static void R_GradeNeutral(grade_t *g)
{
	VectorSet(g->lift, 0.0f, 0.0f, 0.0f);
	VectorSet(g->gamma, 1.0f, 1.0f, 1.0f);
	VectorSet(g->gain, 1.0f, 1.0f, 1.0f);
	g->contrast   = 1.0f;
	g->saturation = 1.0f;
	g->vibrance   = 0.0f;
	g->vignette   = 0.0f;
	g->grain      = 0.0f;
}

// Whether the line has anything more on it. (COM_ParseExt asked for a token
// the line does not have steps onto the next line, which was then passed
// over whole: `grade lift 0.02` took the line after it with it.)
static qboolean R_AtmosMoreOnLine(const char *p)
{
	if (!p) {
		return qfalse;
	}
	while (*p == ' ' || *p == '\t') {
		p++;
	}
	return *p && *p != '\n' && *p != '\r' && !(p[0] == '/' && p[1] == '/');
}

static int R_AtmosNumbers(char **text, float *out, int count)
{
	int i;

	for (i = 0; i < count && R_AtmosMoreOnLine(*text); i++) {
		const char *token = COM_ParseExt(text, qfalse);
		if (!token[0]) {
			break;
		}
		out[i] = atof(token);
	}
	return i;
}

// On to the end of the line. (SkipRestOfLine steps past the end of a file
// with no last newline, and takes no text at all, which is what looking for
// a number at the end of the file leaves.)
static void R_AtmosNextLine(char **text)
{
	char *p = *text;

	if (!p) {
		return;
	}
	while (*p && *p != '\n') {
		p++;
	}
	*text = p;
}

// One number for all three, or three
static qboolean R_AtmosColour(char **text, vec3_t out)
{
	float     v[3];
	const int n = R_AtmosNumbers(text, v, 3);

	if (n == 1) {
		VectorSet(out, v[0], v[0], v[0]);
	} else if (n == 3) {
		VectorCopy(v, out);
	} else {
		return qfalse;
	}
	return qtrue;
}

// cover <ground> <density> [<kind> <share>]...
static void R_AtmosCoverLine(char **text)
{
	const char   *token = R_AtmosMoreOnLine(*text) ? COM_ParseExt(text, qfalse) : "";
	atmosCover_t *c     = NULL;
	float         v;
	int           i;

	for (i = 0; i < GC_NUM_GROUNDS; i++) {
		if (!Q_stricmp(token, gcGroundNames[i])) {
			c = &atmos.cover[i];
		}
	}
	if (!c || R_AtmosNumbers(text, &v, 1) < 1) {
		ri.Printf(PRINT_WARNING, "%s: cover needs a ground (grass, snow, gravel, sand or mud) and how thick\n", atmos.file);
		return;
	}
	c->set     = qtrue;
	c->density = Com_Clamp(0.0f, 4.0f, v);
	while (R_AtmosMoreOnLine(*text)) {
		char key[32];

		Q_strncpyz(key, COM_ParseExt(text, qfalse), sizeof(key));
		if (R_AtmosNumbers(text, &v, 1) < 1) {
			ri.Printf(PRINT_WARNING, "%s: cover %s: '%s' wants how much\n", atmos.file, gcGroundNames[c - atmos.cover], key);
			return;
		}
		for (i = 0; i < GC_NUM_KINDS; i++) {
			if (!Q_stricmp(key, gcKindNames[i])) {
				break;
			}
		}
		if (i == GC_NUM_KINDS) {
			ri.Printf(PRINT_WARNING, "%s: cover: '%s' does not grow here (grass weeds flowers dead scrub reeds dry)\n", atmos.file, key);
			continue;
		}
		c->share[i == GC_KIND_GRASS2 ? GC_KIND_GRASS : i] = Q_max(0.0f, v);
	}
}

/*
=============
R_AtmosCover

What the map's file says grows on a ground (set is qfalse when it says nothing).
=============
*/
const atmosCover_t *R_AtmosCover(int ground)
{
	return &atmos.cover[ground];
}

static void R_AtmosGradeLine(char **text)
{
	const char *token = R_AtmosMoreOnLine(*text) ? COM_ParseExt(text, qfalse) : "";
	grade_t    *g     = &atmos.grade;
	float       v;
	qboolean    ok = qtrue;
	char        key[32];

	Q_strncpyz(key, token, sizeof(key));
	if (!Q_stricmp(key, "lift")) {
		ok = R_AtmosColour(text, g->lift);
	} else if (!Q_stricmp(key, "gamma")) {
		ok = R_AtmosColour(text, g->gamma);
	} else if (!Q_stricmp(key, "gain")) {
		ok = R_AtmosColour(text, g->gain);
	} else if (R_AtmosNumbers(text, &v, 1) != 1) {
		ok = qfalse;
	} else if (!Q_stricmp(key, "contrast")) {
		g->contrast = v;
	} else if (!Q_stricmp(key, "saturation")) {
		g->saturation = v;
	} else if (!Q_stricmp(key, "vibrance")) {
		g->vibrance = v;
	} else if (!Q_stricmp(key, "vignette")) {
		g->vignette = v;
	} else if (!Q_stricmp(key, "grain")) {
		g->grain = v;
	} else {
		ri.Printf(PRINT_WARNING, "%s: unknown grade '%s'\n", atmos.file, key);
		return;
	}
	if (!ok) {
		ri.Printf(PRINT_WARNING, "%s: grade %s needs a number (lift, gamma, gain: one or three)\n", atmos.file, key);
		return;
	}
	atmos.graded = qtrue;
}

static void R_AtmosReadFile(const char *mapName)
{
	union {
		char *c;
		void *v;
	} buffer;
	char *text;
	int   i;

	atmos.found  = qfalse;
	atmos.graded = qfalse;
	R_GradeNeutral(&atmos.grade);
	atmos.windSet      = qfalse;
	atmos.windYaw      = WIND_YAW_DEFAULT;
	atmos.windStrength = 1.0f;
	atmos.windGusts    = 1.0f;
	atmos.cloudDark    = 0.0f;
	atmos.cloudSize    = 2600.0f;
	atmos.cloudSpeed   = 45.0f;
	atmos.numSky       = 0;
	atmos.sunlight     = 1.0f;
	atmos.groundSet     = qfalse;
	atmos.groundPatches = GROUND_PATCHES;
	atmos.groundSize    = GROUND_SIZE;
	atmos.groundFar     = GROUND_FAR;
	atmos.groundFarDist = GROUND_FAR_DIST;
	atmos.groundWarp    = GROUND_WARP;
	for (i = 0; i < GC_NUM_GROUNDS; i++) {
		int k;

		atmos.cover[i].set     = qfalse;
		atmos.cover[i].density = 0.0f;
		for (k = 0; k < GC_NUM_KINDS; k++) {
			atmos.cover[i].share[k] = -1.0f;
		}
	}
	Com_sprintf(atmos.file, sizeof(atmos.file), "atmos/%s.txt", mapName);
	if (ri.FS_ReadFile(atmos.file, &buffer.v) <= 0) {
		return;
	}
	atmos.found = qtrue;

	text = buffer.c;
	for (;;) {
		const char *token = COM_ParseExt(&text, qtrue);

		if (!token[0]) {
			break;
		}
		if (!Q_stricmp(token, "grade")) {
			R_AtmosGradeLine(&text);
		} else if (!Q_stricmp(token, "wind")) {
			float v[3];
			const int n = R_AtmosNumbers(&text, v, 3);

			if (n < 1) {
				ri.Printf(PRINT_WARNING, "%s: wind needs where it blows to, in degrees\n", atmos.file);
			} else {
				atmos.windSet      = qtrue;
				atmos.windYaw      = v[0];
				atmos.windStrength = n > 1 ? Com_Clamp(0.0f, 4.0f, v[1]) : 1.0f;
				atmos.windGusts    = n > 2 ? Com_Clamp(0.0f, 2.0f, v[2]) : 1.0f;
			}
		} else if (!Q_stricmp(token, "cover")) {
			R_AtmosCoverLine(&text);
		} else if (!Q_stricmp(token, "clouds")) {
			float v[3];
			const int n = R_AtmosNumbers(&text, v, 3);

			if (n < 1) {
				ri.Printf(PRINT_WARNING, "%s: clouds needs how dark their shadows are\n", atmos.file);
			} else {
				atmos.cloudDark  = Com_Clamp(0.0f, 1.0f, v[0]);
				atmos.cloudSize  = n > 1 ? Q_max(64.0f, v[1]) : 2600.0f;
				atmos.cloudSpeed = n > 2 ? v[2] : 45.0f;
			}
		} else if (!Q_stricmp(token, "sky")) {
			// the sky's clouds (tr_skyclouds.c): coverage, kind, the layer's
			// bottom and thickness, how much of the painted sky is replaced,
			// the horizon, density, drift, direction, streaks, glow, moon
			atmos.numSky = R_AtmosNumbers(&text, atmos.sky, 12);
			if (atmos.numSky < 1) {
				ri.Printf(PRINT_WARNING, "%s: sky needs how much of it the clouds cover\n", atmos.file);
			}
		} else if (!Q_stricmp(token, "sunlight")) {
			float v;

			if (R_AtmosNumbers(&text, &v, 1) < 1) {
				ri.Printf(PRINT_WARNING, "%s: sunlight needs how much of the map's sun lights it\n", atmos.file);
			} else {
				atmos.sunlight = Com_Clamp(0.0f, 1.0f, v);
			}
		} else if (!Q_stricmp(token, "ground")) {
			float v[5];
			const int n = R_AtmosNumbers(&text, v, 5);

			if (n < 1) {
				ri.Printf(PRINT_WARNING, "%s: ground needs how strong its patches are\n", atmos.file);
			} else {
				atmos.groundSet     = qtrue;
				atmos.groundPatches = Com_Clamp(0.0f, 2.0f, v[0]);
				atmos.groundSize    = n > 1 ? Q_max(64.0f, v[1]) : GROUND_SIZE;
				atmos.groundFar     = n > 2 ? Com_Clamp(0.0f, 1.0f, v[2]) : GROUND_FAR;
				atmos.groundFarDist = n > 3 ? Q_max(128.0f, v[3]) : GROUND_FAR_DIST;
				atmos.groundWarp    = n > 4 ? Com_Clamp(0.0f, 1.0f, v[4]) : GROUND_WARP;
			}
		} else {
			// a newer file's setting: not this build's to read
			ri.Printf(PRINT_DEVELOPER, "%s: '%s' is not known to this build\n", atmos.file, token);
		}
		R_AtmosNextLine(&text);
	}
	ri.FS_FreeFile(buffer.v);
}

static void R_AtmosGroundFlags(void);

/*
=============
R_AtmosLoadWorld

The map's atmosphere, as it loads (or `atmosreload`).
=============
*/
void R_AtmosLoadWorld(const char *mapName)
{
	R_AtmosReadFile(mapName);
	R_AtmosGroundFlags();
	// the map's sun (moon), as the sunlight line has it: from worldspawn's
	// each time, so a reload does not scale it again
	if (Q_stricmp(atmos.sunMap, mapName)) {
		Q_strncpyz(atmos.sunMap, mapName, sizeof(atmos.sunMap));
		atmos.sunWas        = s_sun;
		atmos.sunShadowsWas = tr.sunShadows;
	}
	s_sun          = atmos.sunWas;
	tr.sunShadows  = atmos.sunShadowsWas;
	if (atmos.sunlight <= 0.0f) {
		// none: no shadows from it, nothing lit by it
		s_sun.exists  = qfalse;
		tr.sunShadows = qfalse;
	} else if (atmos.sunlight < 1.0f) {
		VectorScale(atmos.sunWas.color, atmos.sunlight, s_sun.color);
	}
	// the last map's cloud image went with its images
	tr.cloudShadowImage = NULL;
	// the sky's clouds (tr_skyclouds.c)
	R_SkyCloudsLoadWorld();

	// the cgame's wind, which slants the rain and carries the smoke: this
	// map's, or back to what it was when the last map had its own
	if (atmos.windSet) {
		vec2_t dir;
		float  strength;

		R_AtmosWind(dir, &strength);
		ri.Cvar_Set("vss_wind_x", va("%.2f", dir[0] * 9.0f * strength));
		ri.Cvar_Set("vss_wind_y", va("%.2f", dir[1] * 9.0f * strength));
		atmos.windGiven = qtrue;
	} else if (atmos.windGiven) {
		ri.Cvar_Set("vss_wind_x", "8");
		ri.Cvar_Set("vss_wind_y", "4");
		atmos.windGiven = qfalse;
	}
}

/*
=============
R_AtmosGusts

How gusty the wind is: 0 steady, 1 as any map is, to 2 (r_windGusts scales
the map's).
=============
*/
float R_AtmosGusts(void)
{
	return Com_Clamp(0.0f, 2.0f, (tr.world ? atmos.windGusts : 1.0f) * Q_max(0.0f, r_windGusts->value));
}

/*
==================
Blasts

Added in OPM: where something blew up lately (RE_AddBlast, from cgame). What
grows near is thrown back from it and swings to rest: R_BlastSway for a tree
or a bush, R_BlastPushers for the grass, which lies flat round it and stands
up again from the outside in.
==================
*/
#define MAX_BLASTS   8
#define BLAST_SWAY   4.5f // seconds a tree takes to come to rest
#define BLAST_FLAT   7.0f // seconds grass lies

static struct {
	vec3_t origin;
	float  radius, strength;
	float  time; // the scene's (refdef.floatTime): every pass of a frame has the same, so puts a tree in the same place
} blasts[MAX_BLASTS];
static int numBlasts;

int RE_AddBlast(const float *origin, float radius, float strength, float *shaken, int maxShaken)
{
	int i, k, oldest = 0, count = 0;

	if (!origin || radius <= 0.0f) {
		return 0;
	}
	if (numBlasts < MAX_BLASTS) {
		oldest = numBlasts++;
	} else {
		for (i = 1; i < MAX_BLASTS; i++) {
			if (blasts[i].time < blasts[oldest].time) {
				oldest = i;
			}
		}
	}
	VectorCopy(origin, blasts[oldest].origin);
	blasts[oldest].radius   = radius;
	blasts[oldest].strength = strength;
	blasts[oldest].time     = tr.refdef.floatTime;

	// the trees and bushes it shakes hard: within twice its radius, the nearest first
	if (shaken && maxShaken > 0 && tr.world) {
		float dists[16];

		maxShaken = Q_min(maxShaken, 16);
		for (i = 0; i < tr.world->numStaticModels; i++) {
			const cStaticModelUnpacked_t *sm = &tr.world->staticModels[i];
			float                         tall, d;

			if (sm->floraHeight <= 0.0f || !sm->tiki) {
				continue;
			}
			tall = sm->floraHeight * sm->tiki->load_scale * sm->scale;
			d    = (sm->origin[0] - origin[0]) * (sm->origin[0] - origin[0]) + (sm->origin[1] - origin[1]) * (sm->origin[1] - origin[1]);
			if (d > radius * radius * 4.0f || origin[2] < sm->origin[2] - radius || origin[2] > sm->origin[2] + tall + radius) {
				continue;
			}
			for (k = count; k > 0 && dists[k - 1] > d; k--) {
				if (k < maxShaken) {
					dists[k] = dists[k - 1];
					Vector4Copy(&shaken[(k - 1) * 4], &shaken[k * 4]);
				}
			}
			if (k < maxShaken) {
				dists[k] = d;
				VectorSet4(&shaken[k * 4], sm->origin[0], sm->origin[1], sm->origin[2] + tall * 0.62f, tall);
				count = Q_min(count + 1, maxShaken);
			}
		}
	}
	return count;
}

/*
What a tree standing at a point feels: out[0..1] which way it is thrown, as a
part of its height its top goes; out[2] how hard it shakes (0 to 1 and over).
*/
void R_BlastSway(const vec3_t at, vec4_t out)
{
	const float now = backEnd.refdef.floatTime;
	int         i;

	VectorSet4(out, 0, 0, 0, 0);
	for (i = 0; i < numBlasts; i++) {
		const float age   = now - blasts[i].time;
		const float reach = blasts[i].radius * 3.0f;
		float       dx = at[0] - blasts[i].origin[0], dy = at[1] - blasts[i].origin[1];
		float       dist = sqrt(dx * dx + dy * dy);
		float       f, env;

		if (age < 0.0f || age > BLAST_SWAY || dist > reach || fabs(at[2] - blasts[i].origin[2]) > reach) {
			continue;
		}
		// the wave takes a moment to reach it
		if (age < dist / 3000.0f) {
			continue;
		}
		f   = 1.0f - dist / reach;
		f   = f * f * blasts[i].strength;
		env = exp(-age * 1.3f);
		if (dist < 1.0f) {
			dx = 1.0f, dy = 0.0f, dist = 1.0f;
		}
		// thrown away from it, then swinging back and forth to rest
		out[0] += dx / dist * f * env * cos(age * 5.5f) * 0.07f;
		out[1] += dy / dist * f * env * cos(age * 5.5f) * 0.07f;
		out[2] = Q_max(out[2], f * env * 1.6f);
	}
}

/*
blasttest [distance] [radius] [strength]: a blast ahead of the view, as an
explosion there gives (nothing else of one: to see what grows react).
*/
static void R_BlastTest_f(void)
{
	const float dist = ri.Cmd_Argc() > 1 ? atof(ri.Cmd_Argv(1)) : 300.0f;
	vec3_t      at;

	VectorMA(tr.refdef.vieworg, dist, tr.refdef.viewaxis[0], at);
	at[2] = tr.refdef.vieworg[2] - 60.0f;
	RE_AddBlast(at, ri.Cmd_Argc() > 2 ? atof(ri.Cmd_Argv(2)) : 300.0f, ri.Cmd_Argc() > 3 ? atof(ri.Cmd_Argv(3)) : 1.0f, NULL, 0);
}

/*
The grass's: where it lies flat, as its pushers are (x, y, z, how far round).
*/
int R_BlastPushers(vec4_t *out, int max)
{
	const float now = backEnd.refdef.floatTime;
	int         i, n = 0;

	// the newest first
	for (i = numBlasts - 1; i >= 0 && n < max; i--) {
		const float age = now - blasts[i].time;

		if (age < 0.0f || age > BLAST_FLAT) {
			continue;
		}
		VectorCopy(blasts[i].origin, out[n]);
		out[n][3] = blasts[i].radius * 0.8f * (1.0f - (age / BLAST_FLAT) * (age / BLAST_FLAT));
		n++;
	}
	return n;
}

/*
=============
R_AtmosWind

Where the wind blows to, flat and of length one, and how hard: 1 the wind
there always was (r_wind scales it).
=============
*/
void R_AtmosWind(vec2_t dir, float *strength)
{
	const float yaw = DEG2RAD(tr.world ? atmos.windYaw : WIND_YAW_DEFAULT);

	dir[0]    = cos(yaw);
	dir[1]    = sin(yaw);
	*strength = (tr.world ? atmos.windStrength : 1.0f) * Q_max(0.0f, r_wind->value);
}

/*
=============
R_AtmosGroundShader

Whether the shader is ground whose texture is varied across the map: what
terrain is drawn with, and what the map has as grass, dirt, sand, mud,
gravel or snow (R_AtmosGroundFlags). (Not stone, wood or brick: those are
laid in courses, which pushing them out of true would bend.)
=============
*/
qboolean R_AtmosGroundShader(const shader_t *shader)
{
	if (!shader || !tr.world || shader == tr.defaultShader || shader->defaultShader || shader->isSky || shader->isWater) {
		return qfalse;
	}
	// ground laid over other ground is blended there
	if (shader->terrainBlend) {
		return qtrue;
	}
	if (r_groundVariation->value <= 0.0f && r_groundFar->value <= 0.0f) {
		return qfalse;
	}
	if (atmos.groundPatches <= 0.0f && atmos.groundFar <= 0.0f && atmos.groundWarp <= 0.0f) {
		return qfalse;
	}
	return shader->isTerrain || (shader->groundFlags & GROUND_FLAGS) != 0;
}

// Whether a ground texture is a material, which may be laid out of true and
// over itself at another size and still be itself, or a picture made to be
// laid once. A terrain cell's border of grass against earth changes from one
// edge to the other far more than from one texel to the next; a shell
// crater, with sand all round it, has a middle that is nothing like its rim.
static qboolean R_AtmosImageTiles(image_t *image)
{
	int    level = 0, w, h, x, y, c;
	byte  *pic;
	double seamX = 0, seamY = 0, stepX = 0, stepY = 0;
	double rim[3] = {0, 0, 0}, mid[3] = {0, 0, 0}, apart = 0;
	int    rimCount = 0, midCount = 0;

	if (!image || !qglGetTexImageOPM || image->imgName[0] == '*'
		|| (image->flags & (IMGFLAG_CLAMPTOEDGE | IMGFLAG_CLAMPTOEDGE_S | IMGFLAG_CLAMPTOEDGE_T))) {
		return qfalse;
	}
	if (image->flags & IMGFLAG_MIPMAP) {
		while ((image->uploadWidth >> (level + 1)) >= 32 && (image->uploadHeight >> (level + 1)) >= 32) {
			level++;
		}
	}
	w = Q_max(1, image->uploadWidth >> level);
	h = Q_max(1, image->uploadHeight >> level);
	if (w < 8 || h < 8 || w > 1024 || h > 1024) {
		return qfalse;
	}
	pic = ri.Hunk_AllocateTempMemory(w * h * 4);
	GL_BindToTMU(image, TB_COLORMAP);
	qglGetTexImageOPM(GL_TEXTURE_2D, level, GL_RGBA, GL_UNSIGNED_BYTE, pic);
	for (y = 0; y < h; y++) {
		for (x = 0; x < w; x++) {
			const byte *at    = pic + (y * w + x) * 4;
			const byte *right = pic + (y * w + (x + 1) % w) * 4;
			const byte *down  = pic + (((y + 1) % h) * w + x) * 4;
			int         dx = 0, dy = 0;

			for (c = 0; c < 4; c++) {
				dx += abs(at[c] - right[c]);
				dy += abs(at[c] - down[c]);
			}
			if (x == w - 1) {
				seamX += dx;
			} else {
				stepX += dx;
			}
			if (y == h - 1) {
				seamY += dy;
			} else {
				stepY += dy;
			}
			// its outer eighth all round, and its middle half
			if (x < w / 8 || x >= w - w / 8 || y < h / 8 || y >= h - h / 8) {
				for (c = 0; c < 3; c++) {
					rim[c] += at[c];
				}
				rimCount++;
			} else if (x >= w / 4 && x < w - w / 4 && y >= h / 4 && y < h - h / 4) {
				for (c = 0; c < 3; c++) {
					mid[c] += at[c];
				}
				midCount++;
			}
		}
	}
	ri.Hunk_FreeTempMemory(pic);
	for (c = 0; c < 3; c++) {
		apart += fabs(rim[c] / Q_max(1, rimCount) - mid[c] / Q_max(1, midCount)) / 3.0;
	}
	seamX /= h;
	seamY /= w;
	stepX /= h * (w - 1);
	stepY /= w * (h - 1);
	ri.Printf(PRINT_DEVELOPER, "ground %s: seam %.1f %.1f, step %.1f %.1f, middle %.1f from rim\n", image->imgName, seamX, seamY,
		stepX, stepY, apart);
	// (the seam over four channels of 255: 8 is a step nobody sees. The
	// middle from the rim, of 255: the stock craters and rocks are over 30,
	// the roads with their ruts and the banded yards 11 to 19, sand, grass
	// and snow under 9. And what runs one way, planks, furrows, corrugated
	// iron, changes half as much again across as along)
	return seamX <= stepX * 2.0 + 8.0 && seamY <= stepY * 2.0 + 8.0 && apart <= 25.0
		&& Q_max(stepX, stepY) <= Q_min(stepX, stepY) * 1.5 + 1.0;
}

// The same of a shader: of every texture it draws
static qboolean R_AtmosShaderTiles(const shader_t *shader)
{
	int      i;
	qboolean any = qfalse;

	for (i = 0; i < MAX_SHADER_STAGES && shader->stages[i]; i++) {
		const shaderStage_t *stage = shader->stages[i];
		image_t             *image = stage->bundle[0].image[0];

		if (!stage->active || !image || stage->bundle[0].isLightmap || stage->bundle[0].tcGen == TCGEN_LIGHTMAP
			|| image == tr.whiteImage) {
			continue;
		}
		if (!R_AtmosImageTiles(image)) {
			return qfalse;
		}
		any = qtrue;
	}
	return any;
}

/*
=============
R_AtmosGroundFlags

The world's shaders are told whether they are ground by the map (the
renderer reads no surfaceparm grass or snow from a shader script: those are
the map compiler's and the game's). A face's flags are in the map's shader
list: the script's surfaceparm, or what the mapper gave the face (a texture
with no script has only that), so one texture is there several times, as
rock here and gravel there. A shader that is ground on any face is ground.
The flags say what a boot sounds like on it, not what it is: snow is on the
roofs and steps it lies on, mud on a plank floor. So only what is earth and
nowhere built is laid out of true, and the rest takes the patches alone.
=============
*/
static void R_AtmosGroundFlags(void)
{
	int i, j;

	// (the last map's, where its shaders are still there)
	for (j = 0; j < tr.numShaders; j++) {
		tr.shaders[j]->groundFlags = 0;
		tr.shaders[j]->groundTiles = qfalse;
	}
	if (!tr.world) {
		return;
	}
	for (i = 0; i < tr.world->numShaders; i++) {
		const dshader_t *d     = &tr.world->shaders[i];
		const int        flags = d->surfaceFlags & (GROUND_FLAGS | BUILT_FLAGS);

		if (!flags || (d->surfaceFlags & (SURF_NODRAW | SURF_SKY))) {
			continue;
		}
		for (j = 0; j < tr.numShaders; j++) {
			if (!Q_stricmp(tr.shaders[j]->name, d->shader)) {
				tr.shaders[j]->groundFlags |= flags;
			}
		}
	}
	// a material to lay out of true: what the terrain is drawn with, and of
	// the brushwork what is earth and nowhere built
	for (j = 0; j < tr.numShaders; j++) {
		shader_t *sh = tr.shaders[j];

		if (sh == tr.defaultShader || sh->defaultShader) {
			continue;
		}
		if (sh->isTerrain || ((sh->groundFlags & EARTH_FLAGS) && !(sh->groundFlags & BUILT_FLAGS))) {
			sh->groundTiles = R_AtmosShaderTiles(sh);
		}
	}
}

/*
=============
R_AtmosGroundVary

For the ground's lightall: how strong its patches, one over their size, how
much of the far look, one over where that is whole; and how far its texture
is pushed out of true, in tiles, and between what slopes (its normal's
height) that and the far look come in.
=============
*/
void R_AtmosGroundVary(const shader_t *shader, vec4_t out, vec4_t out2)
{
	// (a picture made to be laid once is left as it was laid)
	const qboolean tiles = !shader || shader->groundTiles;

	// how level it must lie for that: the terrain up a fair slope, the
	// brushwork all but flat (a roof's pitch is not ground)
	const qboolean terrain = shader && shader->isTerrain;

	VectorSet4(out2, tiles ? atmos.groundWarp * Com_Clamp(0.0f, 2.0f, r_groundVariation->value) : 0.0f, terrain ? 0.45f : 0.85f,
		terrain ? 0.75f : 0.95f, shader && shader->terrainBlend ? 1.0f : 0.0f);
	out[0] = atmos.groundPatches * Com_Clamp(0.0f, 2.0f, r_groundVariation->value);
	out[1] = 1.0f / atmos.groundSize;
	out[2] = tiles ? Com_Clamp(0.0f, 1.0f, atmos.groundFar * Q_max(0.0f, r_groundFar->value)) : 0.0f;
	out[3] = 1.0f / atmos.groundFarDist;
}

// the cloud image's values, kept for the CPU (tr_skyclouds.c)
static byte atmosCloudPixels[CLOUD_SIZE * CLOUD_SIZE];
static qboolean atmosCloudPixelsMade;

// A noise of clouds that meets itself at its edges: 0 clear sky, 255 the
// thick of a cloud
static void R_AtmosCloudImage(void)
{
	static const int cells[4]  = {4, 8, 16, 32};
	static const float gain[4] = {0.5f, 0.27f, 0.15f, 0.08f};
	byte            *pic = ri.Hunk_AllocateTempMemory(CLOUD_SIZE * CLOUD_SIZE * 4);
	unsigned int     seed = 0x1e5f3a7u;
	byte             knots[4][32 * 32];
	int              o, x, y;

	for (o = 0; o < 4; o++) {
		for (x = 0; x < cells[o] * cells[o]; x++) {
			seed        = seed * 1664525u + 1013904223u;
			knots[o][x] = (byte)(seed >> 24);
		}
	}
	for (y = 0; y < CLOUD_SIZE; y++) {
		for (x = 0; x < CLOUD_SIZE; x++) {
			float sum = 0.0f;

			for (o = 0; o < 4; o++) {
				const int   n  = cells[o];
				const float fx = x * (float)n / CLOUD_SIZE, fy = y * (float)n / CLOUD_SIZE;
				const int   x0 = (int)fx, y0 = (int)fy, x1 = (x0 + 1) % n, y1 = (y0 + 1) % n;
				float       tx = fx - x0, ty = fy - y0;
				float       a, b;

				tx  = tx * tx * (3.0f - 2.0f * tx);
				ty  = ty * ty * (3.0f - 2.0f * ty);
				a   = knots[o][y0 * n + x0] + (knots[o][y0 * n + x1] - knots[o][y0 * n + x0]) * tx;
				b   = knots[o][y1 * n + x0] + (knots[o][y1 * n + x1] - knots[o][y1 * n + x0]) * tx;
				sum += (a + (b - a) * ty) * gain[o];
			}
			pic[(y * CLOUD_SIZE + x) * 4 + 0] = pic[(y * CLOUD_SIZE + x) * 4 + 1] = pic[(y * CLOUD_SIZE + x) * 4 + 2] =
				(byte)Com_Clamp(0.0f, 255.0f, sum);
			pic[(y * CLOUD_SIZE + x) * 4 + 3] = 255;
			atmosCloudPixels[y * CLOUD_SIZE + x] = pic[(y * CLOUD_SIZE + x) * 4];
		}
	}
	atmosCloudPixelsMade = qtrue;
	tr.cloudShadowImage = R_CreateImage("*cloudShadow", pic, CLOUD_SIZE, CLOUD_SIZE, IMGTYPE_COLORALPHA,
		IMGFLAG_MIPMAP | IMGFLAG_NO_COMPRESSION, 0);
	ri.Hunk_FreeTempMemory(pic);
}

/*
=============
R_AtmosCloudPixels

The cloud image, made if it is not yet, as the CPU has it (one byte a texel).
=============
*/
const byte *R_AtmosCloudPixels(void)
{
	if (!tr.cloudShadowImage) {
		R_AtmosCloudImage();
	}
	return atmosCloudPixelsMade ? atmosCloudPixels : NULL;
}

/*
=============
R_AtmosSkyLine

The numbers of the map's sky line, and how many it gave (0: none).
=============
*/
int R_AtmosSkyLine(float *out, int max)
{
	const int n = Q_min(max, atmos.numSky);

	if (!tr.world || n <= 0) {
		return 0;
	}
	memcpy(out, atmos.sky, n * sizeof(float));
	return n;
}

/*
=============
R_AtmosCloudShadows

The clouds' shadows for the sun's shadow mask (glsl/shadowmask_fp.glsl): how
dark (0: none, and nothing is bound), one over a cloud's size, and how far
they have drifted, in the image's own measure. Binds the cloud image.
=============
*/
void R_AtmosCloudShadows(vec4_t out, vec4_t cut, int tmu)
{
	const float dark = (tr.world ? atmos.cloudDark : 0.0f) * Com_Clamp(0.0f, 1.0f, r_cloudShadows->value);
	vec2_t      dir;
	float       strength, drift;

	VectorClear4(out);
	VectorSet4(cut, 0.42f, 0.62f, 0.0f, 0.0f);
	// the sky's own clouds' shadows, where it has them (tr_skyclouds.c)
	if (R_SkyCloudsShadows(out, cut)) {
		if (!tr.cloudShadowImage) {
			R_AtmosCloudImage();
		}
		if (!tr.cloudShadowImage) {
			VectorClear4(out);
			return;
		}
		GL_BindToTMU(tr.cloudShadowImage, tmu);
		return;
	}
	if (dark <= 0.0f) {
		return;
	}
	if (!tr.cloudShadowImage) {
		R_AtmosCloudImage();
	}
	if (!tr.cloudShadowImage) {
		return;
	}
	R_AtmosWind(dir, &strength);
	// (the shadows go the way the wind does: the image is read the other way)
	drift = (float)fmod(backEnd.refdef.floatTime, 36000.0) * atmos.cloudSpeed * strength / atmos.cloudSize;
	VectorSet4(out, dark, 1.0f / atmos.cloudSize, -dir[0] * drift, -dir[1] * drift);
	out[2] -= floor(out[2]);
	out[3] -= floor(out[3]);
	GL_BindToTMU(tr.cloudShadowImage, tmu);
}

static void R_GradeFromCvars(grade_t *g)
{
	R_GradeNeutral(g);
	sscanf(r_gradeLift->string, "%f %f %f", &g->lift[0], &g->lift[1], &g->lift[2]);
	if (sscanf(r_gradeGamma->string, "%f %f %f", &g->gamma[0], &g->gamma[1], &g->gamma[2]) == 1) {
		g->gamma[1] = g->gamma[2] = g->gamma[0];
	}
	if (sscanf(r_gradeGain->string, "%f %f %f", &g->gain[0], &g->gain[1], &g->gain[2]) == 1) {
		g->gain[1] = g->gain[2] = g->gain[0];
	}
	g->contrast   = r_gradeContrast->value;
	g->saturation = r_gradeSaturation->value;
	g->vibrance   = r_gradeVibrance->value;
	g->vignette   = r_gradeVignette->value;
	g->grain      = r_gradeGrain->value;
}

// The player's grade with as much of the map's as r_gradeMap takes
static void R_GradeCombined(grade_t *out)
{
	const float    k = (atmos.graded && tr.world) ? Com_Clamp(0.0f, 1.0f, r_gradeMap->value) : 0.0f;
	const grade_t *m = &atmos.grade;
	int            i;

	R_GradeFromCvars(out);
	for (i = 0; i < 3; i++) {
		out->lift[i]  += m->lift[i] * k;
		out->gamma[i] *= 1.0f + (m->gamma[i] - 1.0f) * k;
		out->gain[i]  *= 1.0f + (m->gain[i] - 1.0f) * k;
		out->lift[i]   = Com_Clamp(-0.5f, 0.5f, out->lift[i]);
		out->gamma[i]  = Com_Clamp(0.2f, 5.0f, out->gamma[i]);
		out->gain[i]   = Com_Clamp(0.0f, 4.0f, out->gain[i]);
	}
	out->contrast   = Com_Clamp(0.0f, 3.0f, out->contrast * (1.0f + (m->contrast - 1.0f) * k));
	out->saturation = Com_Clamp(0.0f, 3.0f, out->saturation * (1.0f + (m->saturation - 1.0f) * k));
	out->vibrance   = Com_Clamp(-1.0f, 2.0f, out->vibrance + m->vibrance * k);
	out->vignette   = Com_Clamp(0.0f, 1.0f, out->vignette + m->vignette * k);
	out->grain      = Com_Clamp(0.0f, 1.0f, out->grain + m->grain * k);
}

static qboolean R_GradeIsNeutral(const grade_t *g)
{
	const float e = 0.0005f;
	int         i;

	for (i = 0; i < 3; i++) {
		if (fabs(g->lift[i]) > e || fabs(g->gamma[i] - 1.0f) > e || fabs(g->gain[i] - 1.0f) > e) {
			return qfalse;
		}
	}
	return fabs(g->contrast - 1.0f) <= e && fabs(g->saturation - 1.0f) <= e && fabs(g->vibrance) <= e
		&& g->vignette <= e && g->grain <= e;
}

/*
=============
R_GradeUniforms

The grade for the tone map's program (glsl/tonemap_fp.glsl): lift with the
saturation, one over the gamma with the vibrance, gain with the contrast,
and the vignette, the grain, a number that changes every frame and whether
there is any grade at all.
=============
*/
void R_GradeUniforms(vec4_t lift, vec4_t gamma, vec4_t gain, vec4_t misc)
{
	grade_t g;

	if (r_grade->integer) {
		R_GradeCombined(&g);
	} else {
		R_GradeNeutral(&g);
	}
	VectorSet4(lift, g.lift[0], g.lift[1], g.lift[2], g.saturation);
	VectorSet4(gamma, 1.0f / g.gamma[0], 1.0f / g.gamma[1], 1.0f / g.gamma[2], g.vibrance);
	VectorSet4(gain, g.gain[0], g.gain[1], g.gain[2], g.contrast);
	VectorSet4(misc, g.vignette, g.grain, (float)(tr.frameCount & 1023), R_GradeIsNeutral(&g) ? 0.0f : 1.0f);
}

static void R_AtmosInfo_f(void)
{
	grade_t g;

	if (!atmos.file[0]) {
		ri.Printf(PRINT_ALL, "No map loaded\n");
	} else if (!atmos.found) {
		ri.Printf(PRINT_ALL, "%s: not there\n", atmos.file);
	} else {
		const grade_t *m = &atmos.grade;

		ri.Printf(PRINT_ALL, "%s:%s\n", atmos.file, atmos.graded ? "" : " no grade");
		if (atmos.graded) {
			ri.Printf(PRINT_ALL, "  grade lift %g %g %g  gamma %g %g %g  gain %g %g %g\n", m->lift[0], m->lift[1], m->lift[2],
				m->gamma[0], m->gamma[1], m->gamma[2], m->gain[0], m->gain[1], m->gain[2]);
			ri.Printf(PRINT_ALL, "  grade contrast %g  saturation %g  vibrance %g  vignette %g  grain %g\n", m->contrast,
				m->saturation, m->vibrance, m->vignette, m->grain);
		}
		for (int i = 0; i < GC_NUM_GROUNDS; i++) {
			const atmosCover_t *c = &atmos.cover[i];
			char                line[256];

			if (!c->set) {
				continue;
			}
			Com_sprintf(line, sizeof(line), "  cover %s %g", gcGroundNames[i], c->density);
			for (int k = 0; k < GC_NUM_KINDS; k++) {
				if (c->share[k] >= 0.0f) {
					Q_strcat(line, sizeof(line), va(" %s %g", gcKindNames[k], c->share[k]));
				}
			}
			ri.Printf(PRINT_ALL, "%s\n", line);
		}
	}
	if (atmos.sunlight < 1.0f) {
		ri.Printf(PRINT_ALL, "The map's sun (moon): %g of it (the sunlight line)%s\n", atmos.sunlight,
			atmos.sunlight <= 0.0f ? ", none: no shadows from it, nothing lit by it" : "");
	}
	{
		vec2_t dir;
		float  strength;

		R_AtmosWind(dir, &strength);
		ri.Printf(PRINT_ALL, "Wind to %g degrees (%.2f %.2f), strength %g, gusts %g%s\n", tr.world ? atmos.windYaw : WIND_YAW_DEFAULT,
			dir[0], dir[1], strength, R_AtmosGusts(), atmos.windSet ? "" : " (no wind line: where it always blew)");
		if (atmos.cloudDark > 0.0f) {
			ri.Printf(PRINT_ALL, "Cloud shadows %g dark (x r_cloudShadows %g), clouds %g units, drifting %g a second\n", atmos.cloudDark,
				r_cloudShadows->value, atmos.cloudSize, atmos.cloudSpeed * strength);
		} else {
			ri.Printf(PRINT_ALL, "No cloud shadows\n");
		}
	}
	{
		vec4_t v, v2;

		R_AtmosGroundVary(NULL, v, v2);
		if (v[0] <= 0.0f && v[2] <= 0.0f && v2[0] <= 0.0f) {
			ri.Printf(PRINT_ALL, "The ground is not varied (r_groundVariation, r_groundFar)\n");
		} else {
			int i, n = 0;

			for (i = 0; i < tr.numShaders; i++) {
				if (R_AtmosGroundShader(tr.shaders[i])) {
					n++;
					if (ri.Cmd_Argc() > 1 && !Q_stricmp(ri.Cmd_Argv(1), "ground")) {
						ri.Printf(PRINT_ALL, "  %s%s%s\n", tr.shaders[i]->name, tr.shaders[i]->isTerrain ? " (terrain)" : "",
							tr.shaders[i]->groundTiles ? "" : ": patches only");
					}
				}
			}
			ri.Printf(PRINT_ALL, "The ground's patches %g strong, %g units; its far look %g, whole at %g units; pushed %g of a tile%s; %d shaders are ground (atmosinfo ground lists them)\n",
				v[0], atmos.groundSize, v[2], atmos.groundFarDist, v2[0], atmos.groundSet ? "" : " (no ground line)", n);
		}
	}
	if (!r_grade->integer) {
		ri.Printf(PRINT_ALL, "r_grade 0: the picture is not graded\n");
		return;
	}
	if (!(r_hdr->integer && r_postProcess->integer && (r_toneMap->integer || r_forceToneMap->integer))) {
		ri.Printf(PRINT_ALL, "No tone map (r_hdr, r_postProcess, r_toneMap): the picture is not graded\n");
		return;
	}
	R_GradeCombined(&g);
	ri.Printf(PRINT_ALL, "The picture's grade%s (the r_grade cvars with %g of the map's):\n",
		R_GradeIsNeutral(&g) ? ", none" : "", (atmos.graded && tr.world) ? Com_Clamp(0.0f, 1.0f, r_gradeMap->value) : 0.0f);
	ri.Printf(PRINT_ALL, "  lift %g %g %g  gamma %g %g %g  gain %g %g %g\n", g.lift[0], g.lift[1], g.lift[2], g.gamma[0],
		g.gamma[1], g.gamma[2], g.gain[0], g.gain[1], g.gain[2]);
	ri.Printf(PRINT_ALL, "  contrast %g  saturation %g  vibrance %g  vignette %g  grain %g\n", g.contrast, g.saturation,
		g.vibrance, g.vignette, g.grain);
}

/*
=============
R_AtmosNewWorld

A map loading: its sun is worldspawn's again, for the sunlight line.
=============
*/
void R_AtmosNewWorld(void)
{
	atmos.sunMap[0] = '\0';
}

static void R_AtmosReload_f(void)
{
	if (!tr.world) {
		ri.Printf(PRINT_ALL, "No map loaded\n");
		return;
	}
	R_AtmosLoadWorld(tr.world->baseName);
	R_AtmosInfo_f();
}

void R_AtmosInit(void)
{
	r_grade = ri.Cvar_Get("r_grade", "1", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_grade, "Grades the colour of the finished picture, after the tone map: the r_grade* cvars and the map's own grade (atmos/<map>.txt). 0: off. Needs r_hdr and r_toneMap");
	r_gradeMap = ri.Cvar_Get("r_gradeMap", "1", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_gradeMap, "How much of the map's own grade is taken (atmos/<map>.txt: cold for the snow, warm for the desert), 0 none to 1 all");
	r_gradeContrast = ri.Cvar_Get("r_gradeContrast", "1", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_gradeContrast, "The picture's contrast about middle grey (1: as it is; 1.1 a little more)");
	r_gradeSaturation = ri.Cvar_Get("r_gradeSaturation", "1", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_gradeSaturation, "How coloured the picture is (0 grey, 1 as it is)");
	r_gradeVibrance = ri.Cvar_Get("r_gradeVibrance", "0", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_gradeVibrance, "Adds colour to what has little of it and leaves what is vivid alone (0: none; 0.3 is plenty)");
	r_gradeLift = ri.Cvar_Get("r_gradeLift", "0 0 0", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_gradeLift, "Red, green and blue added to the picture's darks, white left where it is (\"0 0.01 0.03\": blue shadows)");
	r_gradeGamma = ri.Cvar_Get("r_gradeGamma", "1 1 1", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_gradeGamma, "Bends the picture's middle tones, one number or red, green and blue (over 1: brighter)");
	r_gradeGain = ri.Cvar_Get("r_gradeGain", "1 1 1", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_gradeGain, "Scales the picture, one number or red, green and blue (\"1.03 1 0.96\": warmer)");
	r_gradeVignette = ri.Cvar_Get("r_gradeVignette", "0", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_gradeVignette, "Darkens the picture's corners, 0 to 1");
	r_gradeGrain = ri.Cvar_Get("r_gradeGrain", "0", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_gradeGrain, "Film grain over the picture, 0 to 1");
	r_wind = ri.Cvar_Get("r_wind", "1", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_wind, "How hard the wind blows: the ground cover leans with it and the clouds' shadows drift on it (1: as the map has it, 0 still)");
	r_windGusts = ri.Cvar_Get("r_windGusts", "1", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_windGusts, "The wind comes in gusts: fronts of harder wind crossing the map in bursts, each from its own quarter, under which the grass leans over and flutters. 0: the steady sway there always was, 1: as the map has it (atmos/<map>.txt), up to 2");
	r_cloudShadows = ri.Cvar_Get("r_cloudShadows", "1", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_cloudShadows, "The shadows of clouds drifting over what the sun lights, on maps whose atmos/<map>.txt has clouds: 0 none, 1 as dark as the map has them. Needs r_sunShadows");
	r_groundVariation = ri.Cvar_Get("r_groundVariation", "1", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_groundVariation, "The ground's texture (terrain, grass, dirt, sand, mud, gravel, snow) is a little lighter and darker, warmer and cooler in patches across the map, and laid a little out of true, so that it does not show as one picture laid again and again in rows: 0 off, 1 as the map has it (atmos/<map>.txt), up to 2");
	r_groundFar = ri.Cvar_Get("r_groundFar", "1", CVAR_ARCHIVE);
	ri.Cvar_SetDescription(r_groundFar, "Far off, the ground's texture is blended with itself laid several times the size, in place of a grid of small tiles: 0 off, 1 as the map has it (atmos/<map>.txt)");
	ri.Cmd_AddCommand("atmosinfo", R_AtmosInfo_f);
	ri.Cmd_AddCommand("atmosreload", R_AtmosReload_f);
	ri.Cmd_AddCommand("blasttest", R_BlastTest_f);
}

void R_AtmosShutdown(void)
{
	ri.Cmd_RemoveCommand("atmosinfo");
	ri.Cmd_RemoveCommand("atmosreload");
	ri.Cmd_RemoveCommand("blasttest");
}
