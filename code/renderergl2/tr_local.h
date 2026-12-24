/*
===========================================================================
Copyright (C) 1999-2005 Id Software, Inc.

This file is part of Quake III Arena source code.

Quake III Arena source code is free software; you can redistribute it
and/or modify it under the terms of the GNU General Public License as
published by the Free Software Foundation; either version 2 of the License,
or (at your option) any later version.

Quake III Arena source code is distributed in the hope that it will be
useful, but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with Quake III Arena source code; if not, write to the Free Software
Foundation, Inc., 51 Franklin St, Fifth Floor, Boston, MA  02110-1301  USA
===========================================================================
*/


#ifndef TR_LOCAL_H
#define TR_LOCAL_H

#include "../qcommon/q_shared.h"
#include "../qcommon/qfiles.h"
#include "../qcommon/qcommon.h"
#include "../renderercommon/tr_public.h"
#include "../renderercommon/tr_common.h"
#include "tr_extratypes.h"
#include "tr_extramath.h"
#include "tr_fbo.h"
#include "tr_postprocess.h"
#include "../renderercommon/iqm.h"
#include "../renderercommon/qgl.h"

#ifdef __cplusplus
#define GLE(ret, name, ...) extern "C" name##proc * qgl##name;
#else
#define GLE(ret, name, ...) extern name##proc * qgl##name;
#endif
QGL_1_1_PROCS;
QGL_DESKTOP_1_1_PROCS;
QGL_1_3_PROCS;
QGL_TEXTURE3D_PROCS;
QGL_1_5_PROCS;
QGL_2_0_PROCS;
QGL_3_0_PROCS;
QGL_ARB_occlusion_query_PROCS;
QGL_ARB_timer_query_PROCS;
QGL_ARB_buffer_storage_PROCS;
QGL_ARB_framebuffer_object_PROCS;
QGL_ARB_vertex_array_object_PROCS;
QGL_EXT_direct_state_access_PROCS;
#undef GLE

#ifdef __cplusplus
extern "C" {
#endif

#define GL_INDEX_TYPE		GL_UNSIGNED_SHORT
typedef unsigned short glIndex_t;

typedef unsigned int vaoCacheGlIndex_t;

#define BUFFER_OFFSET(i) ((char *)NULL + (i))

// 14 bits
// can't be increased without changing bit packing for drawsurfs
// see QSORT_SHADERNUM_SHIFT
#define SHADERNUM_BITS	14
#define MAX_SHADERS		(1<<SHADERNUM_BITS)

#define	MAX_FBOS      96 // Added in OPM: 64 was full with r_motionBlur's
#define MAX_VISCOUNTS 5
#define MAX_VAOS      4096

#define MAX_CALC_PSHADOWS    64
#define MAX_DRAWN_PSHADOWS    16 // do not increase past 32, because bit flags are used on surfaces
#define PSHADOW_MAP_SIZE      512

//
// OPENMOHAA-specific stuff
//=========================

#define MAX_SPHERE_LIGHTS		512
#define	MAX_SPRITESURFS			0x8000

#define MAX_SPRITE_DIST				16384.0f
#define MAX_SPRITE_DIST_SQUARED		(MAX_SPRITE_DIST * MAX_SPRITE_DIST)

typedef enum {
    USE_S_COORDS,
    USE_T_COORDS
} texDirection_t;

#define BUNDLE_ANIMATE_ONCE		1

//=========================

typedef struct cubemap_s {
	char name[MAX_QPATH];
	vec3_t origin;
	float parallaxRadius;
	image_t *image;
	int area;    // Added in OPM: the BSP area it is in, -1 not known (R_CubemapForPoint)
	int cluster; // and its PVS cluster
} cubemap_t;

typedef struct dlight_s {
	vec3_t	origin;
	vec3_t	color;				// range from 0.0 to 1.0, should be color normalized
	float	radius;

	vec3_t	transformed;		// origin in local coordinate system
	int		additive;			// texture detail is lost tho when the lightmap is dark

	//
	// OPENMOHAA-specific stuff
	//

    dlighttype_t type;
} dlight_t;


// a trRefEntity_t has all the information passed in by
// the client game, as well as some locally derived info
typedef struct {
	refEntity_t	e;

	float		axisLength;		// compensate for non-normalized axis

	qboolean	needDlights;	// true for bmodels that touch a dlight
	qboolean	lightingCalculated;
	qboolean	mirrored;		// mirrored matrix, needs reversed culling
	vec3_t		lightDir;		// normalized direction towards light, in world space
	vec3_t      modelLightDir;  // normalized direction towards light, in model space
	vec3_t		ambientLight;	// color normalized to 0-255
	int			ambientLightInt;	// 32 bit rgba packed
	vec3_t		directedLight;

	//
	// OPENMOHAA-specific stuff
	//

    int			iGridLighting;
    float		lodpercentage[2];
    qboolean	bLightGridCalculated;
    // Spherical lighting is expensive, so it is solved once per entity per
    // frame and the resulting sphere is reused by every surface of it.
    qboolean	sphereCalculated;
    int			lightingSphere;

    // Added in OPM
    //  In which of the realtime lights' shadows it is drawn this frame
    //  (RT_CASTS_*, tr_rtlight.c).
    int			rtCaster;
    //  Moving, the lights it can shadow anything for: a bit each of this
    //  frame's candidates (R_RtRenderShadows), the rest pass it over.
    uint64_t	rtLights;
    //  Not drawn this frame: a vehicle's fake headlight flare where its live
    //  headlight shines (R_RtEntityLamps).
    qboolean	rtHidden;

    // Added in OPM
    //  The scene a skeletal model was posed for (tr.sceneCount) and which pose
    //  that is. Every view of a scene draws it with the bones it was given last,
    //  so it is posed once (R_AddSkelSurfaces) and skinned once (RB_SkelMesh)
    //  for all of them: the main view, the prepass and each shadow view.
    int			posedScene;
    int			poseId;
    vec3_t		boneCentre; // the bounds of its bones, in its own space
    float		boneRadius;

    // Added in OPM
    //  Too small in the main view to be worth the depth prepass
    //  (r_prepassFarModels): drawn by the main pass alone.
    qboolean	prepassSkip;
} trRefEntity_t;

#define RT_CASTS_MOVING   1 // with what moves, every frame
#define RT_CASTS_STANDING 2 // with what stands still, kept


typedef struct {
	vec3_t		origin;			// in world coordinates
	vec3_t		axis[3];		// orientation in world
	vec3_t		viewOrigin;		// viewParms->or.origin in local coordinates
	float		modelMatrix[16];
	float		transformMatrix[16];
} orientationr_t;

// Ensure this is >= the ATTR_INDEX_COUNT enum below
#define VAO_MAX_ATTRIBS 16

typedef enum
{
	VAO_USAGE_STATIC,
	VAO_USAGE_DYNAMIC
} vaoUsage_t;

typedef struct vaoAttrib_s
{
	uint32_t enabled;
	uint32_t count;
	uint32_t type;
	uint32_t normalized;
	uint32_t stride;
	uint32_t offset;
}
vaoAttrib_t;

typedef struct vao_s
{
	char            name[MAX_QPATH];

	uint32_t        vao;

	uint32_t        vertexesVBO;
	int             vertexesSize;	// amount of memory data allocated for all vertices in bytes
	vaoAttrib_t     attribs[VAO_MAX_ATTRIBS];

	uint32_t        frameSize;      // bytes to skip per frame when doing vertex animation

	uint32_t        indexesIBO;
	int             indexesSize;	// amount of memory data allocated for all triangles in bytes
} vao_t;

//===============================================================================

typedef enum {
	SS_BAD,
	SS_PORTAL,			// mirrors, portals, viewscreens
	SS_PORTALSKY,
	SS_ENVIRONMENT,		// sky box
	SS_OPAQUE,			// opaque

	SS_DECAL,			// scorch marks, etc.
	SS_SEE_THROUGH,		// ladders, grates, grills that may have small blended edges
						// in addition to alpha test
	SS_BANNER,

	SS_FOG,

	SS_UNDERWATER,		// for items that should be drawn in front of the water plane

	SS_BLEND0,			// regular transparency and filters
	SS_BLEND1,			// generally only used for additive type effects
	SS_BLEND2,
	SS_BLEND3,

	SS_BLEND6,
	SS_STENCIL_SHADOW,
	SS_ALMOST_NEAREST,	// gun smoke puffs

	SS_NEAREST			// blood blobs
} shaderSort_t;


#define MAX_SHADER_STAGES 8

typedef enum {
	GF_NONE,

	GF_SIN,
	GF_SQUARE,
	GF_TRIANGLE,
	GF_SAWTOOTH, 
	GF_INVERSE_SAWTOOTH, 

	GF_NOISE

} genFunc_t;


typedef enum {
	DEFORM_NONE,
	DEFORM_WAVE,
	DEFORM_NORMALS,
	DEFORM_BULGE,
	DEFORM_MOVE,
	DEFORM_PROJECTION_SHADOW,
	DEFORM_AUTOSPRITE,
	DEFORM_AUTOSPRITE2,
	DEFORM_TEXT0,
	DEFORM_TEXT1,
	DEFORM_TEXT2,
	DEFORM_TEXT3,
	DEFORM_TEXT4,
	DEFORM_TEXT5,
	DEFORM_TEXT6,
	DEFORM_TEXT7,
	//
	// OPENMOHAA-specific stuff
	//=========================
	DEFORM_LIGHTGLOW,
	DEFORM_FLAP_S,
	DEFORM_FLAP_T,
	//=========================
} deform_t;

// deformVertexes types that can be handled by the GPU
typedef enum
{
	// do not edit: same as genFunc_t

	DGEN_NONE,
	DGEN_WAVE_SIN,
	DGEN_WAVE_SQUARE,
	DGEN_WAVE_TRIANGLE,
	DGEN_WAVE_SAWTOOTH,
	DGEN_WAVE_INVERSE_SAWTOOTH,
	DGEN_WAVE_NOISE,

	// do not edit until this line

	DGEN_BULGE,
	DGEN_MOVE
} deformGen_t;

typedef enum {
	AGEN_IDENTITY,
	AGEN_SKIP,
	AGEN_ENTITY,
	AGEN_ONE_MINUS_ENTITY,
	AGEN_VERTEX,
	AGEN_ONE_MINUS_VERTEX,
	AGEN_LIGHTING_SPECULAR,
	AGEN_WAVEFORM,
	AGEN_PORTAL,
    AGEN_CONST,

    //
    // OPENMOHAA-specific stuff
    //
	
	AGEN_NOISE,
	AGEN_DOT,
	AGEN_ONE_MINUS_DOT,
	AGEN_CONSTANT,
	AGEN_GLOBAL_ALPHA,
	AGEN_SKYALPHA,
	AGEN_ONE_MINUS_SKYALPHA,
	AGEN_SCOORD,
	AGEN_TCOORD,
	AGEN_DIST_FADE,
    AGEN_ONE_MINUS_DIST_FADE,
    AGEN_TIKI_DIST_FADE,
    AGEN_ONE_MINUS_TIKI_DIST_FADE,
	AGEN_DOT_VIEW,
	AGEN_ONE_MINUS_DOT_VIEW,
	AGEN_HEIGHT_FADE,
} alphaGen_t;

typedef enum {
	CGEN_BAD,
	CGEN_IDENTITY_LIGHTING,	// tr.identityLight
	CGEN_IDENTITY,			// always (1,1,1,1)
	CGEN_ENTITY,			// grabbed from entity's modulate field
	CGEN_ONE_MINUS_ENTITY,	// grabbed from 1 - entity.modulate
	CGEN_EXACT_VERTEX,		// tess.vertexColors
	CGEN_VERTEX,			// tess.vertexColors * tr.identityLight
	CGEN_EXACT_VERTEX_LIT,	// like CGEN_EXACT_VERTEX but takes a light direction from the lightgrid
	CGEN_VERTEX_LIT,		// like CGEN_VERTEX but takes a light direction from the lightgrid
	CGEN_ONE_MINUS_VERTEX,
	CGEN_WAVEFORM,			// programmatically generated
	CGEN_LIGHTING_DIFFUSE,
	CGEN_FOG,				// standard fog
	CGEN_CONST,				// fixed color

	//
	// OPENMOHAA-specific stuff
	//
	
    CGEN_MULTIPLY_BY_WAVEFORM,
    CGEN_LIGHTING_GRID,
    CGEN_LIGHTING_SPHERICAL,
    CGEN_NOISE,
    CGEN_GLOBAL_COLOR,
    CGEN_STATIC,
    CGEN_SCOORD,
    CGEN_TCOORD,
    CGEN_DOT,
    CGEN_ONE_MINUS_DOT,
} colorGen_t;

typedef enum {
	TCGEN_BAD,
	TCGEN_IDENTITY,			// clear to 0,0
	TCGEN_LIGHTMAP,
	TCGEN_TEXTURE,
	TCGEN_ENVIRONMENT_MAPPED,
	TCGEN_FOG,
	TCGEN_VECTOR,			// S and T from world coordinates
	TCGEN_ENVIRONMENT_MAPPED2	// MOH:AA's environmentmodel
} texCoordGen_t;

typedef enum {
	ACFF_NONE,
	ACFF_MODULATE_RGB,
	ACFF_MODULATE_RGBA,
	ACFF_MODULATE_ALPHA
} acff_t;

typedef struct {
	genFunc_t	func;

	float base;
	float amplitude;
	float phase;
	float frequency;
} waveForm_t;

#define TR_MAX_TEXMODS 4

typedef enum {
	TMOD_NONE,
	TMOD_TRANSFORM,
	TMOD_TURBULENT,
	TMOD_SCROLL,
	TMOD_SCALE,
	TMOD_STRETCH,
	TMOD_ROTATE,
	TMOD_ENTITY_TRANSLATE,
	// MOH:AA's own, appended so nothing above renumbers
	TMOD_WAVETRANS,
	TMOD_WAVETRANT,
	TMOD_OFFSET,
	TMOD_PARALLAX,
	TMOD_BULGETRANS
} texMod_t;

#define	MAX_SHADER_DEFORMS	3
typedef struct {
	deform_t	deformation;			// vertex coordinate modification type

	vec3_t		moveVector;
	waveForm_t	deformationWave;
	float		deformationSpread;

	float		bulgeWidth;
	float		bulgeHeight;
	float		bulgeSpeed;
} deformStage_t;


typedef struct {
	texMod_t		type;

	// used for TMOD_TURBULENT and TMOD_STRETCH
	waveForm_t		wave;

	// used for TMOD_TRANSFORM
	float			matrix[2][2];		// s' = s * m[0][0] + t * m[1][0] + trans[0]
	float			translate[2];		// t' = s * m[0][1] + t * m[0][1] + trans[1]

	// used for TMOD_SCALE
	float			scale[2];			// s *= scale[0]
	                                    // t *= scale[1]

	// used for TMOD_SCROLL
	float			scroll[2];			// s' = s + scroll[0] * time
										// t' = t + scroll[1] * time

	// + = clockwise
	// - = counterclockwise
	float			rotateSpeed;

} texModInfo_t;


//#define	MAX_IMAGE_ANIMATIONS	8
//
// OPENMOHAA-specific stuff
//=========================
#define	MAX_IMAGE_ANIMATIONS	64
//=========================

typedef struct {
	image_t			*image[MAX_IMAGE_ANIMATIONS];
	int				numImageAnimations;
	float			imageAnimationSpeed;

	texCoordGen_t	tcGen;
	vec3_t			tcGenVectors[2];

	int				numTexMods;
	texModInfo_t	*texMods;

	int				videoMapHandle;
	qboolean		isLightmap;
	qboolean		isVideoMap;

	//
	// OPENMOHAA-specific stuff
    //=========================
    float imageAnimationPhase;
    int flags;
    // isLightmap is also set for deluxe maps, this tells the two apart
    qboolean isDeluxemap;
    //=========================
} textureBundle_t;

enum
{
	TB_COLORMAP    = 0,
	TB_DIFFUSEMAP  = 0,
	TB_LIGHTMAP    = 1,
	TB_LEVELSMAP   = 1,
	TB_SHADOWMAP3  = 1,
	TB_NORMALMAP   = 2,
	TB_DELUXEMAP   = 3,
	TB_SHADOWMAP2  = 3,
	TB_SPECULARMAP = 4,
	TB_SHADOWMAP   = 5,
	TB_CUBEMAP     = 6,
	TB_SHADOWMAP4  = 6,
	NUM_TEXTURE_BUNDLES = 7
};

// Added in OPM
//  Texture units past the stage bundles, for the realtime lights
//  (tr_rtlight.c): their shadow atlases and the sun's screen shadow.
#define TMU_RTSHADOW_STATIC  7
#define TMU_RTSHADOW_DYNAMIC 8
#define TMU_RTSUNSHADOW      9
#define TMU_RTSHADOW_BAKED   10
#define TMU_RTDIRECT         19 // Added in OPM: the baked lamps' light (R_RtBakeLamps)
#define TMU_RTDIRECTDIR      20 // and the way it comes from
#define TMU_RTBOUNCELAMP     21 // the lamps' light bounced (R_RtBounce)
#define TMU_RTLIVE           22 // the baked lamps lit live, taken out of their bake (R_RtLiveIn)
#define TMU_RTLIVEDIR        23 // and the way it came from
#define TMU_RTAO             24 // Added in OPM: the view's ambient occlusion (r_gtao)
#define GTAO_DEPTH_MIPS      4  // and the smaller copies of the depth it reads (gtao_fp.glsl's)
#define TMU_SSRCOLOR         25 // Added in OPM: r_ssr, the last frame before its tone map
#define TMU_SSRDEPTH         26 // and this frame's depth
#define TMU_FROXELFOG        27 // Added in OPM: r_volumetric 2, the air summed from the eye, for what is drawn after it (tr_froxel.c)
#define TMU_RAINCOVER        28 // Added in OPM: what keeps the rain off, its height from above (tr_water.c)
#define TMU_RAINREFLECT      29 // and the view the puddles mirror (R_WaterReflectView)
#define TMU_RAINREFLECTDEPTH 30 // and its depth, to tell what is under a higher puddle
#define TMU_PARTICLESCENE    31 // Added in OPM: the view behind its dust and smoke, to blend them as shown (r_linearParticleBlend)
#define NUM_TEXTURE_UNITS    32

// Added in OPM: r_volumetric 2's grid of the air (froxel_fp.glsl): a cell
// FROXEL_PIXELS of the view a side, FROXEL_SLICES slices of its depth, laid
// out FROXEL_TILES slices a row of a 2D image
#define FROXEL_PIXELS  16
#define FROXEL_SLICES  64
#define FROXEL_TILES   8
#define RT_MAX_LIGHTS   64 // a multiple of 4 (the lists of them, u_RtList), and no more than 64 (rtMask)
#define RT_LIGHT_VEC4S  4
#define RT_MASK_ALL     (~(uint64_t)0) // a surface no light was culled for
#define RT_CULL_MARGIN  8.0f // past a surface's bounds a light is still counted in, for vertexes they miss
#define RT_ATLAS_TILES  16 // a side, so 256 faces
#define RT_SLOTS_BIG    32 // lights with whole tiles for faces; the tiles past theirs are cut in four,
                          // a quarter tile a face for the lights further off (R_RtFaceRect)
#define RT_SMALL_FIRST  (RT_SLOTS_BIG * 6) // the first tile cut in four: a row's first
#define RT_BAKED_TILE   128 // r_realtimeLighting 2: the faces of the world alone, for the baked lamps (R_RtBakeLamps)
#define RT_SMALL_CODE   4096 // a light's first tile, sent to the shaders, at or past this: quarter tiles
#define RT_ZNEAR        1.0f // the near plane of a light's shadow faces
#define RT_FACE_GUARD   4 // r_rtShadowGuard's default: texels a face's tile is drawn past its 90 degrees on
                          // each side, so the taps of a point at the face's edge read what is there, not
                          // a clamp (r_rtShadowSoft 4 reaches 3: two half texels and the filter's own)
#define RT_MAX_CAPSULES 2048 // bodies and their parts, as the lights see them (duplicated per light)
#define RT_MAX_RUN      1023 // of those, for one light
#define TMU_RTCAPSULES  11
#define TMU_SOFTDEPTH   12 // Added in OPM: the view's depth, for soft particles
#define TMU_SKELBONES   13 // Added in OPM: the frame's bones, for the models the vertex program poses
#define TMU_RTSKY       14 // Added in OPM: the sky's depth from each of its directions (tr_rtlight.c)
#define RT_SKY_DIRS     16 // Added in OPM: the directions the sky lights from, RT_SKY_TILES squared
#define RT_SKY_TILES    4
#define RT_SKY_REGION_TILE 1024 // Added in OPM: a tile of the sky's depth over one part of the world (tr.rtSkyRegionImage)
#define TMU_RTSKYLM     15 // Added in OPM: the sky each lightmap texel sees (tr_rtlight.c)
#define TMU_SKELMORPHS  16 // Added in OPM: the models' morphs, for the same
#define TMU_RTSUNCASCADE 17 // Added in OPM: the sun's widest shadow cascade, which particles take their shadow from (tr_rtlight.c)
#define TMU_RTBOUNCE    18 // Added in OPM: the light bounced onto each lightmap texel (tr_rtlight.c)
#define SKEL_GPU_MAX_LIGHTS 16 // Added in OPM: the lights a posed model takes in the vertex program
#define SKEL_GPU_BONE_ROW 1024 // Added in OPM: texels in a row of tr.skelBoneImage
#define SKEL_GPU_MAX_DENTS MAX_GORE_DENTS // Added in OPM: the gore dents a posed model takes in the vertex program
#define SKEL_GPU_MAX_MORPHS 64 // Added in OPM: the morph targets (a face) a posed model takes in the vertex program
#define SKEL_GPU_MORPH_ROWS 512 // Added in OPM: rows of tr.skelMorphImage, SKEL_GPU_BONE_ROW texels each

typedef enum
{
	// material shader stage types
	ST_COLORMAP = 0,			// vanilla Q3A style shader treatening
	ST_DIFFUSEMAP = 0,          // treat color and diffusemap the same
	ST_NORMALMAP,
	ST_NORMALPARALLAXMAP,
	ST_SPECULARMAP,
	ST_GLSL
} stageType_t;

typedef struct {
	qboolean		active;
	
	textureBundle_t	bundle[NUM_TEXTURE_BUNDLES];

	waveForm_t		rgbWave;
	colorGen_t		rgbGen;

	waveForm_t		alphaWave;
	alphaGen_t		alphaGen;

	byte			constantColor[4];			// for CGEN_CONST and AGEN_CONST

	unsigned		stateBits;					// GLS_xxxx mask

	acff_t			adjustColorsForFog;

	qboolean		isDetail;

	stageType_t     type;
	struct shaderProgram_s *glslShaderGroup;
	int glslShaderIndex;

	vec4_t normalScale;
	vec4_t specularScale;

	//
	// OPENMOHAA-SPECIFIC stuff
	//

	float			alphaMin;
	float			alphaMax;
	vec3_t			specOrigin;

    byte			colorConst[4];			// for CGEN_CONST and AGEN_CONST
	byte			alphaConst;
	byte			alphaConstMin;

	// How nextBundle's second texture combines with the first: GL_MODULATE,
	// GL_ADD, or 0 when the stage has only one
	int				multitextureEnv;
} shaderStage_t;

struct shaderCommands_s;

typedef enum {
	CT_FRONT_SIDED,
	CT_BACK_SIDED,
	CT_TWO_SIDED
} cullType_t;

typedef enum {
	FP_NONE,		// surface is translucent and will just be adjusted properly
	FP_EQUAL,		// surface is opaque but possibly alpha tested
	FP_LE			// surface is trnaslucent, but still needs a fog pass (fog surface)
} fogPass_t;

typedef struct {
	float		cloudHeight;
	image_t		*outerbox[6], *innerbox[6];
} skyParms_t;

typedef struct {
	vec3_t	color;
	float	depthForOpaque;
} fogParms_t;

//
// OPENMOHAA-specific stuff
//
//=============================

typedef enum {
	SPRITE_PARALLEL,
	SPRITE_PARALLEL_ORIENTED,
	SPRITE_ORIENTED,
	SPRITE_PARALLEL_UPRIGHT
} spriteType_t;

typedef struct {
  spriteType_t type;
  float scale;
} spriteParms_t;

//=============================

typedef struct shader_s {
	char		name[MAX_QPATH];		// game path, including extension
	int			lightmapIndex;			// for a shader to match, both name and lightmapIndex must match

	int			index;					// this shader == tr.shaders[index]
	int			sortedIndex;			// this shader == tr.sortedShaders[sortedIndex]

	float		sort;					// lower numbered shaders draw before higher numbered

	qboolean	defaultShader;			// we want to return index 0 if the shader failed to
										// load for some reason, but R_FindShader should
										// still keep a name allocated for it, so if
										// something calls RE_RegisterShader again with
										// the same name, we don't try looking for it again

	qboolean	explicitlyDefined;		// found in a .shader file

	int			surfaceFlags;			// if explicitlyDefined, this will have SURF_* flags
	int			contentFlags;

	qboolean	entityMergable;			// merge across entites optimizable (smoke, blood)

	qboolean	isSky;
	qboolean	emissive;	// Added in OPM: a lamp's bulb, flame or glass, which glows (r_bloomEmissive)
	skyParms_t	sky;
	fogParms_t	fogParms;

	float		portalRange;			// distance to fog out at
	qboolean	isPortal;

	cullType_t	cullType;				// CT_FRONT_SIDED, CT_BACK_SIDED, or CT_TWO_SIDED
	qboolean	polygonOffset;			// set for decals and other items that must be offset 
	qboolean	noMipMaps;				// for console fonts, 2D elements, etc.
	qboolean	noPicMip;				// for images that must always be full resolution

	fogPass_t	fogPass;				// draw a blended pass, possibly with depth test equals

	int         vertexAttribs;          // not all shaders will need all data to be gathered

	int			numDeforms;
	deformStage_t	deforms[MAX_SHADER_DEFORMS];

	int			numUnfoggedPasses;
	shaderStage_t	*stages[MAX_SHADER_STAGES];		

	void		(*optimalStageIteratorFunc)( void );

  double clampTime;                                  // time this shader is clamped to
  double timeOffset;                                 // current time offset for this shader

  struct shader_s *remappedShader;                  // current shader this one is remapped too

	struct	shader_s	*next;

	//
	// OPENMOHAA-specific stuff
	//
	qboolean force32bit;
    qboolean isPortalSky;
    float fDistRange;
    float fDistNear;
    spriteParms_t sprite;
    // Added in OPM: drawn as sprites (spriteGen, or a .spr model's), which the
    // realtime lights light at the corners (RT_STAGE_PARTICLE)
    qboolean rtParticle;
    // Added in OPM: gives light of its own (q3map_surfacelight: a lit window),
    // which the compiler put in its lightmap: kept there by the realtime lights
    qboolean rtEmissive;
    float    emissiveScale; // Added in OPM: how much brighter than a lamp's bulb (r_bloomEmissive) it blooms
    qboolean emissiveAdd;   // Added in OPM: only its added stages bloom (q3map_opmglow: a lit window's glass)
    // Set when any stage uses rgbGen lightinggrid or lightingspherical, so the
    // backend knows which of MOH:AA's two entity lighting models to set up.
    int needsLGrid;
    int needsLSpherical;
    // Set when a stage's alpha is worked out per vertex on the CPU each frame
    qboolean needsCPUVertexAlpha;
    // Added in OPM: 1 a skeletal model with it can be posed by the vertex
    // program, -1 not, 0 not looked at yet (tr_skelgpu.c)
    int skelGpu;
    // Set when any stage uses animMap. As in GL1, such a shader's animation
    // on a sprite starts when the sprite was spawned, not at an arbitrary
    // point in the level's clock.
    qboolean animMapFromSpawn;
    // Added in OPM: water drawn by the water program (tr_water.c), and the
    // texture of its first stage, which the program takes its ripples from
    qboolean isWater;
    image_t *waterImage;
    // Added in OPM: the terrain is drawn with it (R_LoadTerrain): ground the
    // rain wets, even with an alpha test, where a cut-out takes none of it
    qboolean isTerrain;
    // Added in OPM: what the map's faces have it as, of the ground's flags
    // (grass, dirt, sand, mud, gravel, snow) and of what is built (wood,
    // metal...), by the map's own shader list (R_AtmosGroundFlags):
    // r_groundVariation
    int groundFlags;
    // and its texture is a material, which may be laid out of true and
    // over itself at another size, not a picture laid once (R_AtmosImageTiles)
    qboolean groundTiles;
    // Added in OPM: laid over other ground, by its vertexes' alpha, where the
    // two meet (R_TerrainBlendShader); and the shader that is it so laid
    qboolean terrainBlend;
    struct shader_s *terrainBlendShader;
    struct shader_s *terrainLayShader; // and over what is built on the ground
} shader_t;

enum
{
	ATTR_INDEX_POSITION       = 0,
	ATTR_INDEX_TEXCOORD       = 1,
	ATTR_INDEX_LIGHTCOORD     = 2,
	ATTR_INDEX_TANGENT        = 3,
	ATTR_INDEX_NORMAL         = 4,
	ATTR_INDEX_COLOR          = 5,
	ATTR_INDEX_PAINTCOLOR     = 6,
	ATTR_INDEX_LIGHTDIRECTION = 7,
	ATTR_INDEX_BONE_INDEXES   = 8,
	ATTR_INDEX_BONE_WEIGHTS   = 9,

	// GPU vertex animations
	ATTR_INDEX_POSITION2      = 10,
	ATTR_INDEX_TANGENT2       = 11,
	ATTR_INDEX_NORMAL2        = 12,
	
	ATTR_INDEX_COUNT          = 13
};

enum
{
	ATTR_POSITION =       1 << ATTR_INDEX_POSITION,
	ATTR_TEXCOORD =       1 << ATTR_INDEX_TEXCOORD,
	ATTR_LIGHTCOORD =     1 << ATTR_INDEX_LIGHTCOORD,
	ATTR_TANGENT =        1 << ATTR_INDEX_TANGENT,
	ATTR_NORMAL =         1 << ATTR_INDEX_NORMAL,
	ATTR_COLOR =          1 << ATTR_INDEX_COLOR,
	ATTR_PAINTCOLOR =     1 << ATTR_INDEX_PAINTCOLOR,
	ATTR_LIGHTDIRECTION = 1 << ATTR_INDEX_LIGHTDIRECTION,
	ATTR_BONE_INDEXES =   1 << ATTR_INDEX_BONE_INDEXES,
	ATTR_BONE_WEIGHTS =   1 << ATTR_INDEX_BONE_WEIGHTS,

	// for .md3 interpolation
	ATTR_POSITION2 =      1 << ATTR_INDEX_POSITION2,
	ATTR_TANGENT2 =       1 << ATTR_INDEX_TANGENT2,
	ATTR_NORMAL2 =        1 << ATTR_INDEX_NORMAL2,

	ATTR_DEFAULT = ATTR_POSITION,
	ATTR_BITS =	ATTR_POSITION |
				ATTR_TEXCOORD |
				ATTR_LIGHTCOORD |
				ATTR_TANGENT |
				ATTR_NORMAL |
				ATTR_COLOR |
				ATTR_PAINTCOLOR |
				ATTR_LIGHTDIRECTION |
				ATTR_BONE_INDEXES |
				ATTR_BONE_WEIGHTS |
				ATTR_POSITION2 |
				ATTR_TANGENT2 |
				ATTR_NORMAL2
};

enum
{
	GENERICDEF_USE_DEFORM_VERTEXES  = 0x0001,
	GENERICDEF_USE_TCGEN_AND_TCMOD  = 0x0002,
	GENERICDEF_USE_VERTEX_ANIMATION = 0x0004,
	GENERICDEF_USE_FOG              = 0x0008,
	GENERICDEF_USE_RGBAGEN          = 0x0010,
	GENERICDEF_USE_BONE_ANIMATION   = 0x0020,
	GENERICDEF_ALL                  = 0x003F,
	GENERICDEF_COUNT                = 0x0040,
};

enum
{
	FOGDEF_USE_DEFORM_VERTEXES  = 0x0001,
	FOGDEF_USE_VERTEX_ANIMATION = 0x0002,
	FOGDEF_USE_BONE_ANIMATION   = 0x0004,
	FOGDEF_ALL                  = 0x0007,
	FOGDEF_COUNT                = 0x0008,
};

enum
{
	DLIGHTDEF_USE_DEFORM_VERTEXES  = 0x0001,
	DLIGHTDEF_ALL                  = 0x0001,
	DLIGHTDEF_COUNT                = 0x0002,
};

enum
{
	LIGHTDEF_USE_LIGHTMAP        = 0x0001,
	LIGHTDEF_USE_LIGHT_VECTOR    = 0x0002,
	LIGHTDEF_USE_LIGHT_VERTEX    = 0x0003,
	LIGHTDEF_LIGHTTYPE_MASK      = 0x0003,
	LIGHTDEF_ENTITY_VERTEX_ANIMATION = 0x0004,
	LIGHTDEF_USE_TCGEN_AND_TCMOD = 0x0008,
	LIGHTDEF_USE_PARALLAXMAP     = 0x0010,
	LIGHTDEF_USE_SHADOWMAP       = 0x0020,
	LIGHTDEF_ENTITY_BONE_ANIMATION = 0x0040,
	// Whether the stage actually carries each material map. Without these the
	// shader samples a flat normal / white specular / white deluxe and throws
	// the result away, which costs three texture fetches and the tangent frame
	// on every lit pixel of stock content that has none of them.
	LIGHTDEF_USE_NORMALMAP       = 0x0080,
	LIGHTDEF_USE_SPECULARMAP     = 0x0100,
	LIGHTDEF_USE_DELUXEMAP       = 0x0200,
	// Added in OPM: ground cover tufts, swayed and sunk in the vertex program
	// (tr_groundcover.c); built the first time it is asked for
	LIGHTDEF_GROUNDCOVER         = 0x0400,
	// Added in OPM: a skeletal model posed by the vertex program from the
	// frame's bones (tr_skelgpu.c); built the first time it is asked for
	LIGHTDEF_SKEL_GPU            = 0x0800,
	// Added in OPM: a tree or bush drawn from the card, swayed by the wind in
	// the vertex program (RB_StaticMeshVao); built the first time it is asked for
	LIGHTDEF_FLORA               = 0x1000,
	// Added in OPM: the world's ground, whose texture is varied across the
	// map (r_groundVariation, tr_atmos.c); built the first time it is asked for
	LIGHTDEF_GROUNDVARY          = 0x2000,
	LIGHTDEF_ALL                 = 0x3FFF,
	LIGHTDEF_COUNT               = 0x4000
};

enum
{
	SHADOWMAPDEF_USE_VERTEX_ANIMATION = 0x0001,
	SHADOWMAPDEF_USE_BONE_ANIMATION   = 0x0002,
	SHADOWMAPDEF_ALL                  = 0x0003,
	SHADOWMAPDEF_COUNT                = 0x0004
};

enum
{
	GLSL_INT,
	GLSL_FLOAT,
	GLSL_FLOAT5,
	GLSL_VEC2,
	GLSL_VEC3,
	GLSL_VEC4,
	GLSL_MAT16,
	GLSL_MAT16_BONEMATRIX,
	GLSL_VEC4_RTLIGHTS, // Added in OPM: the realtime lights, RT_MAX_LIGHTS * RT_LIGHT_VEC4S vec4s
	GLSL_VEC4_RTLIST,   // Added in OPM: the ones a draw may take, by index, RT_MAX_LIGHTS / 4 vec4s
	GLSL_VEC4_RTSKY,    // Added in OPM: the sky's directions, RT_SKY_DIRS * 4 vec4s (tr.rtSkyRows)
	GLSL_VEC4_SKELLIGHTS, // Added in OPM: a posed model's lights, SKEL_GPU_MAX_LIGHTS * 3 vec4s
	GLSL_VEC4_SKELDENTS,  // Added in OPM: its gore dents, SKEL_GPU_MAX_DENTS * 2 vec4s
	GLSL_VEC4_SKELMORPHS, // Added in OPM: its morph targets' weights, SKEL_GPU_MAX_MORPHS / 4 vec4s
	GLSL_VEC4_WATERSPOTS, // Added in OPM: blood in the water round bodies, WATER_MAX_SPOTS vec4s
	GLSL_VEC4_SMOKE       // Added in OPM: the puffs of smoke in the air's grid, SMOKE_MAX_BLOBS * 3 vec4s (tr_froxel.c)
};

#define SMOKE_MAX_BLOBS 96 // Added in OPM: the most puffs of smoke the air's grid takes a frame (tr_froxel.c)

#define WATER_MAX_SPOTS 32 // Added in OPM: the most clouds of blood round bodies in water (tr_water.c)
#define WATER_RIPPLE_SIZE 1024 // Added in OPM: the water's ripples, a grid this many texels across (tr_water.c)

typedef enum
{
	UNIFORM_DIFFUSEMAP = 0,
	UNIFORM_LIGHTMAP,
	UNIFORM_NORMALMAP,
	UNIFORM_DELUXEMAP,
	UNIFORM_SPECULARMAP,

	UNIFORM_TEXTUREMAP,
	UNIFORM_LEVELSMAP,
	UNIFORM_CUBEMAP,

	UNIFORM_SCREENIMAGEMAP,
	UNIFORM_SCREENDEPTHMAP,

	UNIFORM_SHADOWMAP,
	UNIFORM_SHADOWMAP2,
	UNIFORM_SHADOWMAP3,
	UNIFORM_SHADOWMAP4,

	UNIFORM_SHADOWMVP,
	UNIFORM_SHADOWMVP2,
	UNIFORM_SHADOWMVP3,
	UNIFORM_SHADOWMVP4,

	UNIFORM_ENABLETEXTURES,

	UNIFORM_DIFFUSETEXMATRIX0,
	UNIFORM_DIFFUSETEXMATRIX1,
	UNIFORM_DIFFUSETEXMATRIX2,
	UNIFORM_DIFFUSETEXMATRIX3,
	UNIFORM_DIFFUSETEXMATRIX4,
	UNIFORM_DIFFUSETEXMATRIX5,
	UNIFORM_DIFFUSETEXMATRIX6,
	UNIFORM_DIFFUSETEXMATRIX7,

	UNIFORM_TCGEN0,
	UNIFORM_TCGEN0VECTOR0,
	UNIFORM_TCGEN0VECTOR1,

	UNIFORM_DEFORMGEN,
	UNIFORM_DEFORMPARAMS,

	UNIFORM_COLORGEN,
	UNIFORM_ALPHAGEN,
	UNIFORM_COLOR,
	UNIFORM_BASECOLOR,
	UNIFORM_VERTCOLOR,

	UNIFORM_DLIGHTINFO,
	UNIFORM_LIGHTFORWARD,
	UNIFORM_LIGHTUP,
	UNIFORM_LIGHTRIGHT,
	UNIFORM_LIGHTORIGIN,
	UNIFORM_MODELLIGHTDIR,
	UNIFORM_LIGHTRADIUS,
	UNIFORM_AMBIENTLIGHT,
	UNIFORM_DIRECTEDLIGHT,

	UNIFORM_PORTALRANGE,

	UNIFORM_FOGDISTANCE,
	UNIFORM_FOGDEPTH,
	UNIFORM_FOGEYET,
	UNIFORM_FOGCOLORMASK,

	// MOH:AA global distance fog
	UNIFORM_GLOBALFOGCOLOR,
	UNIFORM_GLOBALFOGPARAMS,

	// MOH:AA's per vertex ramps, alphaGen sCoord / tCoord and the dot gens:
	// min, max, and for sCoord / tCoord the lower and upper cap
	UNIFORM_ALPHAGENPARAMS,

	// MOH:AA's nextBundle: a second texture in the same stage
	UNIFORM_TEXTURE1ENV,
	UNIFORM_TCGEN1,
	UNIFORM_TEXTURE1MATRIX0,
	UNIFORM_TEXTURE1MATRIX1,
	UNIFORM_TEXTURE1MATRIX2,
	UNIFORM_TEXTURE1MATRIX3,
	UNIFORM_TEXTURE1MATRIX4,
	UNIFORM_TEXTURE1MATRIX5,
	UNIFORM_TEXTURE1MATRIX6,
	UNIFORM_TEXTURE1MATRIX7,

	UNIFORM_MODELMATRIX,
	UNIFORM_MODELVIEWPROJECTIONMATRIX,

	UNIFORM_TIME,
	UNIFORM_VERTEXLERP,
	UNIFORM_NORMALSCALE,
	UNIFORM_SPECULARSCALE,

	UNIFORM_VIEWINFO, // znear, zfar, width/2, height/2
	UNIFORM_VIEWORIGIN,
	UNIFORM_LOCALVIEWORIGIN,
	UNIFORM_VIEWFORWARD,
	UNIFORM_VIEWLEFT,
	UNIFORM_VIEWUP,

	UNIFORM_INVTEXRES,
	UNIFORM_AUTOEXPOSUREMINMAX,
	UNIFORM_TONEMINAVGMAXLINEAR,

	UNIFORM_PRIMARYLIGHTORIGIN,
	UNIFORM_PRIMARYLIGHTCOLOR,
	UNIFORM_PRIMARYLIGHTAMBIENT,
	UNIFORM_PRIMARYLIGHTRADIUS,

	UNIFORM_CUBEMAPINFO,

	UNIFORM_ALPHATEST,

	UNIFORM_BONEMATRIX,

	UNIFORM_GREYSCALE,

	// Added in OPM: the realtime lights (tr_rtlight.c)
	UNIFORM_RTLIGHTS,
	UNIFORM_RTPARAMS,
	UNIFORM_LINEAR, // Added in OPM: r_linearLighting, read the colours as light (GLSL_BindProgram)
	UNIFORM_RTSUNDIR,
	UNIFORM_RTSUNCOLOR,
	UNIFORM_RTAMBIENT,
	UNIFORM_RTSTAGE,
	UNIFORM_RTSHADOWSTATIC,
	UNIFORM_RTSHADOWDYNAMIC,
	UNIFORM_RTSUNSHADOW,
	UNIFORM_RTSUNCASCADE,
	UNIFORM_RTSUNCASCADEMVP,
	UNIFORM_RTSHADOWBAKED,
	UNIFORM_RTCAPSULES,
	UNIFORM_RTLIST,
	UNIFORM_RTSKY,
	UNIFORM_RTSKYCOLOR,
	UNIFORM_SUNPROXYPUSH, // Added in OPM: how far the world's solid brushes are pushed from the sun, xyz (RB_DrawSunProxy)
	UNIFORM_RTSKYREGION,  // Added in OPM: the part of the world a bake of the sky draws, x y the least, z w past the most
	UNIFORM_RTSKYMAP,
	UNIFORM_RTSURFACE,
	UNIFORM_RTSKYLIGHTMAP,
	UNIFORM_RTBOUNCE,     // Added in OPM: the bounce of the light lit live (R_RtBounce): its scale, w on
	UNIFORM_RTBOUNCEMAP,
	UNIFORM_RTAO,     // Added in OPM: r_gtao: x on, the view's ambient occlusion in u_RtAOMap
	UNIFORM_RTAOMAP,
	UNIFORM_AOPARAMS, // the occlusion pass's radius and strength (gtao_fp.glsl)
	UNIFORM_VOLPARAMS,    // Added in OPM: r_volumetric (volumetric_fp.glsl): density, anisotropy, the sun's share, the lamps'
	UNIFORM_VOLRANGE,     // how far the sun's steps go, its cascades there
	UNIFORM_FROXEL,       // Added in OPM: r_volumetric 2 (froxel_fp.glsl): the grid's cells across, up, slices, its depth curve
	UNIFORM_FOGVOLUMES,   // the map's fog banks, three vec4s each (tr_froxel.c)
	UNIFORM_FOGPARAMS,    // how many
	UNIFORM_FOGAMBIENT,   // their own light
	UNIFORM_FROXELPREVORIGIN,  // last frame's eye, w how much of last frame each cell keeps
	UNIFORM_FROXELPREVFORWARD, // its axes, left and up over the view's half width and height
	UNIFORM_FROXELPREVLEFT,
	UNIFORM_FROXELPREVUP,
	UNIFORM_FROXELJITTER, // where in each cell the light is taken this frame
	UNIFORM_SMOKEBLOBS,   // the puffs of smoke: middle and radius, albedo and density, the light their sprites had
	UNIFORM_SMOKEPARAMS,  // how many, the noise's scale, its drift (time), how much it eats into them
	UNIFORM_SMOKENOISE,   // the smoke's 3D noise
	UNIFORM_FROXELFOG,     // Added in OPM: the air for what is drawn after it (USE_FROXEL_FOG): how, slices, depth curve
	UNIFORM_FROXELFOGVIEW, // zfar / znear, zfar, one over the view's size
	UNIFORM_FROXELFOGGRID, // cells across, up, the view's corner
	UNIFORM_FROXELFOGMAP,
	UNIFORM_RTBOUNCELAMPMAP,
	UNIFORM_RTDIRECT,     // Added in OPM: the baked lamps' light on a lightmap (R_RtBakeLamps): its scale, eased in
	UNIFORM_RTDIRECTMAP,
	UNIFORM_RTDIRECTDIR,
	UNIFORM_RTLIVEMAP,    // Added in OPM: the baked light of the lamps lit live, taken back out of it (R_RtLiveIn)
	UNIFORM_RTLIVEDIR,
	UNIFORM_RTPROBER,     // Added in OPM: the bounce at a model, for each colour: the way it is brightest, its mean
	UNIFORM_RTPROBEG,
	UNIFORM_RTPROBEB,
	UNIFORM_SOFTPARTICLE, // Added in OPM: fade distance (0: none), 1 to fade the colour, zNear, zFar
	UNIFORM_PARTICLESCENEMAP, // Added in OPM: the view behind dust and smoke (r_linearParticleBlend)
	UNIFORM_PARTICLEBLEND,    // and 1 to blend them as shown, from it
	UNIFORM_GROUNDCOVER,  // Added in OPM: time, draw distance, wind (tr_groundcover.c)
	UNIFORM_FLORACROWN,   // Added in OPM: a tree's crown, its middle and how dark its heart (r_floraShade)
	UNIFORM_FLORARADII,   // and how far it reaches each way
	UNIFORM_SKELBONES,    // Added in OPM: a skeletal model posed by the vertex program (tr_skelgpu.c)
	UNIFORM_SKELPARAMS,
	UNIFORM_SKELAMBIENT,
	UNIFORM_SKELLIGHTS,
	UNIFORM_SKELNUMDENTS,
	UNIFORM_SKELDENTS,
	UNIFORM_SKELMORPHMAP,  // Added in OPM: the morphs of the models the vertex program poses
	UNIFORM_SKELNUMMORPHS,
	UNIFORM_SKELMORPHS,
	UNIFORM_WATERCOLOR,   // Added in OPM: the water program (tr_water.c)
	UNIFORM_WATERBLOOD,
	UNIFORM_WATERWAVES,
	UNIFORM_WATERSHORE,
	UNIFORM_WATERSKY,
	UNIFORM_WATERLOOK,
	UNIFORM_WATEROCEAN,    // the open sea's waves (tr_water.c, ocean): one over their scale, height, drag, octaves
	UNIFORM_WATERBLOODZONE,
	UNIFORM_WATERSPOTS,
	UNIFORM_BEACHWET,
	UNIFORM_SANDSTAINS,
	UNIFORM_WORLDVIEWPROJECTION, // what the world is projected by, for a ray to be followed through the view
	UNIFORM_WATERVIEW,           // the view's box on the screen: x, y, the far x, the far y
	UNIFORM_BEACHSWASH,
	UNIFORM_BEACHGROUND,   // where the beach's ground lies (tr_water.c, R_WaterBuildBeach): its corner, one over its size, whether
	UNIFORM_RIPPLESIM,     // the water's ripples (tr_water.c, glsl/ripple_fp.glsl)
	UNIFORM_RIPPLEDECAY,
	UNIFORM_RIPPLESOURCES,
	UNIFORM_RIPPLEFOAM,
	UNIFORM_WATERRIPPLES,  // where the ripples' grid lies, for the water
	UNIFORM_WATERREFLECT,  // the view the water mirrors: whether, -, its share of the image
	UNIFORM_WATERREFLECTPLANE, // the plane of the water it was seen from
	UNIFORM_WATERREFLECTMVP,
	UNIFORM_WATERREFLECTMAP,
	UNIFORM_LENSINFO,      // what is on the lens (tr_lens.c, glsl/lens_fp.glsl)
	UNIFORM_LENSSPOTS,
	UNIFORM_LENSLOOK,
	UNIFORM_LENSRAIN,      // the rain on the glass: how wet, the time
	UNIFORM_BLOOMPARAMS,   // Added in OPM: the bloom (RB_Bloom, glsl/bloom_fp.glsl)
	UNIFORM_BLOOMTEXEL,
	UNIFORM_WET,           // the wet layer on what stands in the water (lightall, tr_water.c)
	UNIFORM_WETSKY,
	UNIFORM_SSRCOLORMAP,    // Added in OPM: r_ssr (lightall's SsrTrace)
	UNIFORM_SSRDEPTHMAP,
	UNIFORM_SSRVIEWPROJ,    // the world to this frame's clip space
	UNIFORM_SSRPREVVIEWPROJ, // and to the last frame's
	UNIFORM_SSRPARAMS,      // strength (0: off), reach, near, far
	UNIFORM_WETSUN,
	UNIFORM_RAINCOVER,      // Added in OPM: the rain's cover grid: its corner, one over its size
	UNIFORM_RAINPARAMS,     // the time, the grid's texel, how much ground holds puddles, how much the beads show
	UNIFORM_RAINCOVERMAP,
	UNIFORM_RAINREFLECT,    // whether the puddles' mirror was drawn, its height, its share of the image across and up
	UNIFORM_RAINREFLECTMVP, // how it was seen
	UNIFORM_RAINREFLECTMAP,
	UNIFORM_RAINREFLECTDEPTHMAP,
	UNIFORM_RAINFLASH,      // a lightning flash: its light, how strong
	UNIFORM_RAINMIST,       // the rain's mist (froxel_fp.glsl): its density low down, how high it thins, the time, the haze's density
	UNIFORM_GRADELIFT,      // Added in OPM: the picture's grade (tr_atmos.c, tonemap_fp.glsl): lift, saturation
	UNIFORM_GRADEGAMMA,     // one over the gamma, vibrance
	UNIFORM_GRADEGAIN,      // gain, contrast
	UNIFORM_GRADEMISC,      // vignette, grain, a number a frame, whether there is a grade
	UNIFORM_CLOUDSHADOW,    // Added in OPM: the clouds' shadows (shadowmask_fp.glsl): how dark, one over their size, their drift
	UNIFORM_CLOUDSHADOWMAP,
	UNIFORM_GROUNDVARY,     // Added in OPM: the ground's variation (lightall, USE_GROUNDVARY): how strong its patches, one over their size, how much of the far look, one over where that is whole
	UNIFORM_GROUNDVARY2,    // how far its texture is pushed out of true, in tiles
	UNIFORM_TAAHISTORYMAP,  // Added in OPM: r_taa (taa_fp.glsl): the blend of the frames before
	UNIFORM_TAAREPROJECT,   // this view's clip space to the last frame's
	UNIFORM_TAAPARAMS,
	UNIFORM_TAABOX,
	UNIFORM_MBCURRENT,      // Added in OPM: r_motionBlur's moving models (mbobject_vp.glsl): the model to this frame's clip space
	UNIFORM_MBPREVIOUS,     // and as it was to the last frame's
	UNIFORM_MBPARAMS,
	UNIFORM_MBDEPTH,        // the projection's [10] and [14], to tell distances by
	UNIFORM_MBPREVBONES,    // the last frame's bones
	UNIFORM_MBVELOCITYMAP,  // each pixel's smear
	UNIFORM_MBTILEMAP,      // the longest about each tile

	UNIFORM_PYROMAP,        // Added in OPM: simulated explosions (pyro_fp.glsl): the frames, a 3D texture
	UNIFORM_PYROBOX,        // the box's lowest corner, extinction per unit
	UNIFORM_PYROSIZE,       // its size, how much of it is left (fade)
	UNIFORM_PYROFRAMES,     // the two frames' tiles: x y, x y
	UNIFORM_PYROPARAMS,     // from the first frame to the second, tiles across, up, steps
	UNIFORM_PYROCELLS,      // cells across, up, deep in a frame; draw the box (debug)
	UNIFORM_PYROAMBIENT,    // the light all round it, the fire's brightness
	UNIFORM_PYROSUN,        // the directed light
	UNIFORM_PYRODIR,        // toward it
	UNIFORM_PYROVIEW,       // the viewport's corner, one over its size
	UNIFORM_PYRODEPTH,      // one over the depth image's size

	UNIFORM_SKYWEATHERMAP,  // Added in OPM: the sky's clouds (skyclouds_fp.glsl, tr_skyclouds.c): where there is cloud
	UNIFORM_SKYSHAPEMAP,    // billows (3D)
	UNIFORM_SKYDETAILMAP,   // wisps (3D)
	UNIFORM_SKYDOMEMAP,     // the clouds by the way to look
	UNIFORM_SKYGRADIENTMAP, // the painted sky by height
	UNIFORM_SKYDOME,
	UNIFORM_SKYCAM,
	UNIFORM_SKYLAYER,
	UNIFORM_SKYSHAPE,
	UNIFORM_SKYWEATHER,
	UNIFORM_SKYNOISE,
	UNIFORM_SKYNOISEOFF,
	UNIFORM_SKYSUNDIR,
	UNIFORM_SKYSUN,
	UNIFORM_SKYAMBTOP,
	UNIFORM_SKYAMBBOTTOM,
	UNIFORM_SKYHORIZON,
	UNIFORM_SKYVIEW,
	UNIFORM_SKYBLEND,
	UNIFORM_SKYTINT,
	UNIFORM_SKYFOG,         // the map's distance fog over the sky: its colour, how high it reaches
	UNIFORM_CLOUDSHADOW2,   // the clouds' shadows: where the weather is cut (shadowmask_fp.glsl)

	UNIFORM_COUNT
} uniform_t;

// shaderProgram_t represents a pair of one
// GLSL vertex and one GLSL fragment shader
typedef struct shaderProgram_s
{
	char            name[MAX_QPATH];

	GLuint          program;
	GLuint          vertexShader;
	GLuint          fragmentShader;
	uint32_t        attribs;	// vertex array attributes

	// uniform parameters
	GLint uniforms[UNIFORM_COUNT];
	short uniformBufferOffsets[UNIFORM_COUNT]; // max 32767/64=511 uniforms
	char  *uniformBuffer;

	int   rtLightsGeneration; // Added in OPM: the realtime lights it was last sent (tr.rtLightGeneration)
	int   rtLightsCount;
	int   rtSkyGeneration; // Added in OPM: the sky's directions it was last sent (tr.rtSkyGeneration)
} shaderProgram_t;

// trRefdef_t holds everything that comes in refdef_t,
// as well as the locally generated scene information
typedef struct {
	int			x, y, width, height;
	float		fov_x, fov_y;
	vec3_t		vieworg;
	vec3_t		viewaxis[3];		// transformation matrix

	stereoFrame_t	stereoFrame;

	int			time;				// time in milliseconds for shader effects and other time dependent rendering issues
	int			rdflags;			// RDF_NOWORLDMODEL, etc

	// 1 bits will prevent the associated area from rendering at all
	byte		areamask[MAX_MAP_AREA_BYTES];
	qboolean	areamaskModified;	// qtrue if areamask changed since last scene

	double		floatTime;			// tr.refdef.time / 1000.0

	float		blurFactor;

	// text messages for deform text shaders
	char		text[MAX_RENDER_STRINGS][MAX_RENDER_STRING_LENGTH];

	int			num_entities;
	trRefEntity_t	*entities;

	int			num_dlights;
	struct dlight_s	*dlights;

	int			numPolys;
	struct srfPoly_s	*polys;

	int			numDrawSurfs;
	struct drawSurf_s	*drawSurfs;

	unsigned int dlightMask;
	int         num_pshadows;
	struct pshadow_s *pshadows;

	float       sunShadowMvp[4][16];
	float       sunDir[4];
	float       sunCol[4];
	float       sunAmbCol[4];

	float       autoExposureMinMax[2];
	float       toneMinAvgMaxLinear[3];

	
	//
	// OPENMOHAA-specific stuff
	//

    int num_sprites;
	struct refSprite_s *sprites;

	int numTerMarks;
	struct srfMarkFragment_s *terMarks;

	int numSpriteSurfs;
	struct drawSurf_s *spriteSurfs;

    int numStaticModels;
    struct cStaticModelUnpacked_s *staticModels;

    int numStaticModelData;
    unsigned char *staticModelData;

    qboolean sky_portal;
    float sky_alpha;
    vec3_t sky_origin;
    vec3_t sky_axis[3];
    qboolean skybox_farplane;
    qboolean render_terrain;
} trRefdef_t;


//=================================================================================

// max surfaces per-skin
// This is an arbitry limit. Vanilla Q3 only supported 32 surfaces in skins but failed to
// enforce the maximum limit when reading skin files. It was possile to use more than 32
// surfaces which accessed out of bounds memory past end of skin->surfaces hunk block.
#define MAX_SKIN_SURFACES	256

// skins allow models to be retextured without modifying the model file
typedef struct {
	char		name[MAX_QPATH];
	shader_t	*shader;
} skinSurface_t;

typedef struct skin_s {
	char		name[MAX_QPATH];		// game path, including extension
	int			numSurfaces;
	skinSurface_t	*surfaces;			// dynamically allocated array of surfaces
} skin_t;


typedef struct {
	int			originalBrushNumber;
	vec3_t		bounds[2];

	unsigned	colorInt;				// in packed byte format
	float		tcScale;				// texture coordinate vector scales
	fogParms_t	parms;

	// for clipping distance in fog when outside
	qboolean	hasSurface;
	float		surface[4];
} fog_t;

//
// OPENMOHAA-specific stuff
// 
//=========================
typedef struct depthfog_s {
	float len;
	float oolen;
	int enabled;
	int extrafrustums;
} depthfog_t;

// Doesn't cull anything
#define FARPLANE_CULL_NONE			0
// Cull outside the maximum distance
#define FARPLANE_CULL_STANDARD		1
// Cull outside the maximum distance ONLY if the view is a portal sky
#define FARPLANE_CULL_PORTALSKY		2

//=========================

typedef enum {
	VPF_NONE            = 0x00,
	VPF_NOVIEWMODEL     = 0x01,
	VPF_SHADOWMAP       = 0x02,
	VPF_DEPTHSHADOW     = 0x04,
	VPF_DEPTHCLAMP      = 0x08,
	VPF_ORTHOGRAPHIC    = 0x10,
	VPF_USESUNLIGHT     = 0x20,
	VPF_FARPLANEFRUSTUM = 0x40,
	VPF_NOCUBEMAPS      = 0x80,
	// Added in OPM: a face of a realtime light's shadow (tr_rtlight.c), either
	// what stands still (the world, terrain, static models where the map put
	// them) or what moves (entities, and the static models the client moved)
	VPF_RTSTATIC        = 0x100,
	VPF_RTDYNAMIC       = 0x200,
	// the world as the map was compiled, for r_realtimeLighting 1: what the
	// lightmaps' shadows were made of
	VPF_RTBAKED         = 0x400,
	// Added in OPM
	//  The sky's depth from one of its directions, once a map (tr_rtlight.c).
	VPF_RTSKY           = 0x800,
	// Added in OPM
	//  The view water mirrors, under its surface (tr_water.c): a portal
	//  view that draws the entities and sprites the main view does.
	VPF_WATERREFLECT    = 0x1000
} viewParmFlags_t;

typedef struct {
	orientationr_t	ori;
	orientationr_t	world;
	vec3_t		pvsOrigin;			// may be different than or.origin for portals
	qboolean	isPortal;			// true if this view is through a portal
	qboolean	isMirror;			// the portal is a mirror, invert the face culling
	viewParmFlags_t flags;
	int			frameSceneNum;		// copied from tr.frameSceneNum
	int			frameCount;			// copied from tr.frameCount
	cplane_t	portalPlane;		// clip anything behind this if mirroring
	int			viewportX, viewportY, viewportWidth, viewportHeight;
	FBO_t		*targetFbo;
	int         targetFboLayer;
	int         targetFboCubemapIndex;
	float		fovX, fovY;
	float		projectionMatrix[16];
	cplane_t	frustum[5];
	vec3_t		visBounds[2];
	float		zFar;
	float       zNear;	// Added in OPM: the near plane, when not r_znear (0: r_znear)
	stereoFrame_t	stereoFrame;

	//
	// OPENMOHAA-specific stuff
	//

    qboolean	isPortalSky;		// added in 2.0 - whether or not this view is a portal sky
    depthfog_t	fog;
    float		farplane_distance;
    float		farplane_bias; // added in 2.0
    float		farplane_color[3];
    int			farplane_cull;
    qboolean	renderTerrain; // added in 2.0

	// Which sun shadow cascade this view is rendering, 0-3, or -1 when it is
	// not one. Only used to attribute GPU time per cascade (r_gpuTimers).
	int			sunCascade;

	// Added in OPM: the view its water mirrors was drawn first, into
	// tr.waterReflectImage (R_WaterReflectView): at this height, seen so
	int			waterReflect;
	// or, with none, the rain's puddles' (the same fields, the same image)
	int			rainReflect;
	vec4_t		waterReflectPlane; // normal, distance
	vec2_t		waterReflectShare; // of the image across and up
	mat4_t		waterReflectMvp;

	// Added in OPM: r_taa (tr_taa.c): the main view of the world, to be
	// nudged (set where the view is made), whether it was, and by how much
	// in clip space
	qboolean	taaWanted;
	qboolean	taaActive;
	vec2_t		taaJitter;
} viewParms_t;


/*
==============================================================================

SURFACES

==============================================================================
*/
typedef byte color4ub_t[4];

// any changes in surfaceType must be mirrored in rb_surfaceTable[]
typedef enum {
	SF_BAD,
	SF_SKIP,				// ignore
	SF_FACE,
	SF_GRID,
	SF_TRIANGLES,
	SF_POLY,
	SF_MDV,
	SF_MDR,
	SF_IQM,
	SF_FLARE,
	SF_ENTITY,				// beams, rails, lightning, etc that can be determined by entity
	SF_VAO_MDVMESH,
	SF_VAO_IQM,

	//
	// OPENMOHAA-specific stuff
	//

    SF_MARK_FRAG,
    SF_TIKI_SKEL,
    SF_TIKI_STATIC,
    SF_SWIPE,
    SF_SPRITE,
    SF_TERRAIN_PATCH,
    SF_GROUNDCOVER,
    SF_WIRES,
    SF_TERRAIN_MESH, // Added in OPM: the smooth terrain (tr_terrain_mesh.c)
	SF_NUM_SURFACE_TYPES,
	SF_MAX = 0x7fffffff			// ensures that sizeof( surfaceType_t ) == sizeof( int )
} surfaceType_t;

typedef struct drawSurf_s {
	unsigned int		sort;			// bit combination for fast compares
	int                 cubemapIndex;
	surfaceType_t		*surface;		// any of surface*_t
	uint64_t            rtMask;         // Added in OPM: the realtime lights that may reach it, a bit each (RT_MASK_ALL: all)
} drawSurf_t;

#define	MAX_FACE_POINTS		64

#define	MAX_PATCH_SIZE		32			// max dimensions of a patch mesh in map file
#define	MAX_GRID_SIZE		65			// max dimensions of a grid mesh in memory

// when cgame directly specifies a polygon, it becomes a srfPoly_t
// as soon as it is called
typedef struct srfPoly_s {
	surfaceType_t	surfaceType;
	qhandle_t		hShader;
	int				fogIndex;
	int				numVerts;
	polyVert_t		*verts;

	//
	// OPENMOHAA-specific stuff
	//

    int renderfx;
} srfPoly_t;


typedef struct srfFlare_s {
	surfaceType_t	surfaceType;
	vec3_t			origin;
	vec3_t			normal;
	vec3_t			color;
} srfFlare_t;

typedef struct
{
	vec3_t          xyz;
	vec2_t          st;
	vec2_t          lightmap;
	int16_t         normal[4];
	int16_t         tangent[4];
	int16_t         lightdir[4];
	uint16_t        color[4];

#if DEBUG_OPTIMIZEVERTICES
	unsigned int    id;
#endif
} srfVert_t;

#define srfVert_t_cleared(x) srfVert_t (x) = {{0, 0, 0}, {0, 0}, {0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}}

// srfBspSurface_t covers SF_GRID, SF_TRIANGLES, and SF_POLY
typedef struct srfBspSurface_s
{
	surfaceType_t   surfaceType;

	// dynamic lighting information
	int				dlightBits;
	int             pshadowBits;

	// culling information
	vec3_t			cullBounds[2];
	vec3_t			cullOrigin;
	float			cullRadius;
	cplane_t        cullPlane;

	// indexes
	int             numIndexes;
	glIndex_t      *indexes;

	// vertexes
	int             numVerts;
	srfVert_t      *verts;
	
	// SF_GRID specific variables after here

	// lod information, which may be different
	// than the culling information to allow for
	// groups of curves that LOD as a unit
	vec3_t			lodOrigin;
	float			lodRadius;
	int				lodFixed;
	int				lodStitched;

	// vertexes
	int				width, height;
	float			*widthLodError;
	float			*heightLodError;
} srfBspSurface_t;

typedef struct {
	vec3_t translate;
	quat_t rotate;
	vec3_t scale;
} iqmTransform_t;

// inter-quake-model
typedef struct {
	int		num_vertexes;
	int		num_triangles;
	int		num_frames;
	int		num_surfaces;
	int		num_joints;
	int		num_poses;
	struct srfIQModel_s	*surfaces;

	int		*triangles;

	// vertex arrays
	float		*positions;
	float		*texcoords;
	float		*normals;
	float		*tangents;
	byte		*colors;
	int		*influences; // [num_vertexes] indexes into influenceBlendVertexes

	// unique list of vertex blend indexes/weights for faster CPU vertex skinning
	byte		*influenceBlendIndexes; // [num_influences]
	union {
		float	*f;
		byte	*b;
	} influenceBlendWeights; // [num_influences]

	// depending upon the exporter, blend indices and weights might be int/float
	// as opposed to the recommended byte/byte, for example Noesis exports
	// int/float whereas the official IQM tool exports byte/byte
	int		blendWeightsType; // IQM_UBYTE or IQM_FLOAT

	char		*jointNames;
	int		*jointParents;
	float		*bindJoints; // [num_joints * 12]
	float		*invBindJoints; // [num_joints * 12]
	iqmTransform_t	*poses; // [num_frames * num_poses]
	float		*bounds;

	int		numVaoSurfaces;
	struct srfVaoIQModel_s	*vaoSurfaces;
} iqmData_t;

// inter-quake-model surface
typedef struct srfIQModel_s {
	surfaceType_t	surfaceType;
	char		name[MAX_QPATH];
	shader_t	*shader;
	iqmData_t	*data;
	int		first_vertex, num_vertexes;
	int		first_triangle, num_triangles;
	int		first_influence, num_influences;
} srfIQModel_t;

typedef struct srfVaoIQModel_s
{
	surfaceType_t   surfaceType;

	iqmData_t *iqmData;
	struct srfIQModel_s *iqmSurface;

	// backEnd stats
	int             numIndexes;
	int             numVerts;

	// static render data
	vao_t          *vao;
} srfVaoIQModel_t;

typedef struct srfVaoMdvMesh_s
{
	surfaceType_t   surfaceType;

	struct mdvModel_s *mdvModel;
	struct mdvSurface_s *mdvSurface;

	// backEnd stats
	int             numIndexes;
	int             numVerts;

	// static render data
	vao_t          *vao;
} srfVaoMdvMesh_t;

extern	void (*rb_surfaceTable[SF_NUM_SURFACE_TYPES])(void *);

//
// OPENMOHAA-specific stuff
//=========================

typedef struct {
    struct mnode_s* cntNode;
    struct msurface_s* skySurfs[32];
    int numSurfs;
    vec3_t offset;
    vec3_t mins;
    vec3_t maxs;
} portalsky_t;

typedef struct {
    vec3_t transformed;
    int index;
} sphere_dlight_t;

typedef enum {
    LIGHT_POINT,
    LIGHT_DIRECTIONAL,
    LIGHT_SPOT,
    LIGHT_SPOT_FAST
} lighttype_t;

typedef struct reallightinfo_s {
    vec3_t color;
    lighttype_t eType;
    float fIntensity;
    float fDist;
    float fSpotSlope;
    float fSpotConst;
    float fSpotScale;
    vec3_t vOrigin;
    vec3_t vDirection;
} reallightinfo_t;

typedef float cube_entry_t[3][4];

typedef struct {
    vec3_t origin;
    vec3_t worldOrigin;
    vec3_t traceOrigin;
    float radius;
    struct mnode_s* leaves[8];
    void(*TessFunction) (unsigned char* dstColors);
    union {
        unsigned char level[4];
        int value;
    } ambient;
    int numRealLights;
    reallightinfo_t light[MAX_REAL_LIGHTS];
    int bUsesCubeMap;
    float cubemap[24][3][4];
} sphereor_t;

typedef struct spherel_s {
    vec3_t origin;
	vec3_t color;
    float intensity;
    struct mnode_s* leaf;
    int needs_trace;
    int spot_light;
    float spot_radiusbydistance;
	vec3_t spot_dir;
    int reference_count;
} spherel_t;

typedef struct suninfo_s {
	vec3_t color;
	vec3_t direction;
	vec3_t flaredirection;
	char szFlareName[64];
	qboolean exists;
} suninfo_t;

typedef union varnodeUnpacked_u {
    float fVariance;
    int flags;
} varnodeUnpacked_t;

typedef unsigned short terraInt;

typedef struct terrainVert_s {
    vec3_t xyz;
    vec2_t texCoords[2];
    float fVariance;
    float fHgtAvg;
    float fHgtAdd;
    unsigned int uiDistRecalc;
    terraInt nRef;
    terraInt iVertArray;
    byte* pHgt;
    terraInt iNext;
    terraInt iPrev;
} terrainVert_t;

typedef struct terraTri_s {
    unsigned short iPt[3];
    terraInt nSplit;
    unsigned int uiDistRecalc;
    struct cTerraPatchUnpacked_s* patch;
    varnodeUnpacked_t* varnode;
    terraInt index;
    byte lod;
    byte byConstChecks;
    terraInt iLeft;
    terraInt iRight;
    terraInt iBase;
    terraInt iLeftChild;
    terraInt iRightChild;
    terraInt iParent;
    terraInt iPrev;
    terraInt iNext;
} terraTri_t;

typedef struct srfTerrain_s {
    surfaceType_t surfaceType;
    terraInt iVertHead;
    terraInt iTriHead;
    terraInt iTriTail;
    terraInt iMergeHead;
    int nVerts;
    int nTris;
    int lmapSize;
    int dlightBits[2];
    float lmapStep;
    int dlightMap[2];
    byte* lmData;
    float lmapX;
    float lmapY;
} srfTerrain_t;

// Added in OPM: a texture's part of a patch of the smooth terrain, at one LOD
typedef struct srfTerrainMesh_s {
    surfaceType_t surfaceType;
    int           firstIndex, numIndexes;
    int           baseVertex, numVerts;
    int           dlightBits;
} srfTerrainMesh_t;

typedef struct cTerraPatchUnpacked_s {
    srfTerrain_t drawinfo;
    int viewCount;
    int visCountCheck;
    int visCountDraw;
    int frameCount;
    unsigned int uiDistRecalc;
    float s;
    float t;
    vec2_t texCoord[2][2];
    float x0;
    float y0;
    float z0;
    float zmax;
    shader_t* shader;
    short int iNorth;
    short int iEast;
    short int iSouth;
    short int iWest;
    struct cTerraPatchUnpacked_s* pNextActive;
    varnodeUnpacked_t varTree[2][63];
    unsigned char heightmap[81];
    // One packed normal per heightmap sample, worked out once at load. The
    // tessellation is dynamic, but the heightfield it samples is not.
    int16_t normals[81][4];
    int16_t tangents[81][4];
    byte flags;
    byte byDirty;
} cTerraPatchUnpacked_t;

typedef struct srfStaticModel_s {
    surfaceType_t surfaceType;
    struct cStaticModelUnpacked_s* parent;
} srfStaticModel_t;

typedef struct srfMarkFragment_s {
	surfaceType_t surfaceType;
	int iIndex;
	int numVerts;
	polyVert_t* verts;
} srfMarkFragment_t;

typedef struct cStaticModelUnpacked_s {
    qboolean useSpecialLighting;
    qboolean bLightGridCalculated;
    qboolean bRendered;
    char model[128];
    vec3_t origin;
    vec3_t angles;
    vec3_t axis[3];
    float scale;
    int firstVertexData;
    int numVertexData;
    int visCount;
    dtiki_t* tiki;
    sphere_dlight_t dlights[MAX_DLIGHTS];
    int numdlights;
    float radius;
    float cull_radius;
    int iGridLighting;
    float lodpercentage[2];

    // Added in OPM
    //  Where the map placed it, and whether the client has moved it since
    //  (RE_SetStaticModelTransform): the realtime lights' shadows keep what
    //  stands still apart from what moves.
    vec3_t baseOrigin;
    vec3_t baseAxis[3];
    qboolean moved;
    int rtCaster; // once moved, RT_CASTS_*
    uint64_t rtLights; // moving: the lights it can shadow anything for (trRefEntity_t)
    qboolean rtFixture; // a lamp: the realtime lights are in it, it casts none of their shadows
    qboolean rtHidden; // a map's corona on a lamp's flame, not drawn (R_RtLightsAtLamps)
    int rtProbeState; // its bounce (R_RtStaticModelProbe): 0 not yet, 1 worked out, 2 no probe sees it
    vec4_t rtProbe[3];

    // Added in OPM
    //  The map's light for it, a colour a vertex, is for another model than the
    //  one loaded under its name (a remodelled prop, or a mod's): it is lit by
    //  the light grid instead (RB_SurfaceStaticModel).
    qboolean noVertexData;

    // Added in OPM
    //  Its surfaces for the draw lists, one for each of its meshes' surfaces,
    //  made when the map loads: they are the same for every view, and a frame
    //  draws many (the sun cascades, the lights' shadows, the cubemaps).
    staticSurface_t *surfaces;

    // Added in OPM
    //  Those surfaces on the card, for a model the light grid lights
    //  (R_StaticModelVaos), and how tall it stands if it is a tree or a bush,
    //  which the wind sways (0: it is not).
    struct vao_s **surfaceVaos;
    qboolean       vaoColors; // they hold the map's own light for it (R_StaticFloraVaos)
    float          floraHeight;
    // the crown of a tree or a bush, an ellipsoid round its leaves (model space):
    // its middle, and how far it reaches each way (R_StaticModelVaos; r_floraShade)
    vec3_t         floraCrown;
    vec3_t         floraRadii;
    // where the light grid is read for it: where the map put it, though a remade
    // tree is set down onto the ground (R_SeatStaticFlora)
    vec3_t         lightOrigin;
    // a stretch of hedge the renderer stands along a wall (tr_hedges.c), not the
    // map's; its light is read out in front of the wall
    qboolean       hedge;
    vec3_t         hedgeLight;
} cStaticModelUnpacked_t;

typedef struct refSprite_s {
    surfaceType_t surftype;
    int hModel;
    int shaderNum;
    float origin[3];
    float scale;
    float axis[3][3];
    byte shaderRGBA[4];
    int renderfx;
    float shaderTime;
    qboolean froxelTaken; // Added in OPM: drawn in the air's grid as a puff of smoke (R_FroxelTakesSprite)
    byte     froxelAlpha; // and its alpha before its sprite gave the grid its share
    byte     froxelRGB[3]; // and its colour (fire: the sprite gives its share by its colour)
    float    froxelHeat;  // fire (RF_VOLUME_FIRE): how hot it is still, 1 to 0
} refSprite_t;

//=========================

/*
==============================================================================

SHADOWS

==============================================================================
*/

typedef struct pshadow_s
{
	float sort;
	
	int    numEntities;
	int    entityNums[8];
	vec3_t entityOrigins[8];
	float  entityRadiuses[8];

	float viewRadius;
	vec3_t viewOrigin;

	vec3_t lightViewAxis[3];
	vec3_t lightOrigin;
	float  lightRadius;
	cplane_t cullPlane;
} pshadow_t;


/*
==============================================================================

BRUSH MODELS

==============================================================================
*/


//
// in memory representation
//

#define	SIDE_FRONT	0
#define	SIDE_BACK	1
#define	SIDE_ON		2

#define CULLINFO_NONE   0
#define CULLINFO_BOX    1
#define CULLINFO_SPHERE 2
#define CULLINFO_PLANE  4

typedef struct cullinfo_s {
	int             type;
	vec3_t          bounds[2];
	vec3_t			localOrigin;
	float			radius;
	cplane_t        plane;
} cullinfo_t;

typedef struct msurface_s {
	//int					viewCount;		// if == tr.viewCount, already added
	struct shader_s		*shader;
	int					fogIndex;
	int                 cubemapIndex;
	cullinfo_t          cullinfo;

	surfaceType_t		*data;			// any of srf*_t

	// Added in OPM
	//  Taken out of the world by RE_DetachWorldSurfaces: drawn by its own
	//  model instead.
	qboolean			detached;
} msurface_t;


#define	CONTENTS_NODE		-1
typedef struct mnode_s {
	// common with leaf and node
	int			contents;		// -1 for nodes, to differentiate from leafs
	int             visCounts[MAX_VISCOUNTS];	// node needs to be traversed if current
	vec3_t		mins, maxs;		// for bounding box culling
	struct mnode_s	*parent;

	// node specific
	cplane_t	*plane;
	struct mnode_s	*children[2];	

	// leaf specific
	int			cluster;
	int			area;

	int         firstmarksurface;
	int			nummarksurfaces;

	//
	// OPENMOHAA-specific stuff
	//

    spherel_t**	lights;
    int			numlights;

    int			firstTerraPatch;
    int			numTerraPatches;
    int			firstStaticModel;
    int			numStaticModels;
    void**		pFirstMarkFragment;
    int			iNumMarkFragment;
} mnode_t;

typedef struct {
	vec3_t		bounds[2];		// for culling
	int	        firstSurface;
	int			numSurfaces;

	//
	// OPENMOHAA-specific stuff
	//

    void** pFirstMarkFragment;
    int iNumMarkFragment;
    int frameCount;
    qboolean hasLightmap;

    // Added in OPM
    //  World surfaces drawn in place of firstSurface..numSurfaces (see
    //  RE_DetachWorldSurfaces), or NULL.
    int *surfaceList;
} bmodel_t;

typedef struct {
	char		name[MAX_QPATH];		// ie: maps/tim_dm2.bsp
	char		baseName[MAX_QPATH];	// ie: tim_dm2

	int			dataSize;

	int			numShaders;
	dshader_t	*shaders;

	int			numBModels;
	bmodel_t	*bmodels;

	int			numplanes;
	cplane_t	*planes;

	int			numnodes;		// includes leafs
	int			numDecisionNodes;
	mnode_t		*nodes;

	int         numWorldSurfaces;

	int			numsurfaces;
	msurface_t	*surfaces;
	int         *surfacesViewCount;
	int         *surfacesDlightBits;
	int			*surfacesPshadowBits;
	uint64_t    *surfacesRtBits; // Added in OPM: the realtime lights that may reach each, this view

	int			nummarksurfaces;
	int         *marksurfaces;

	int			numfogs;
	fog_t		*fogs;

	vec3_t		lightGridOrigin;
	vec3_t		lightGridSize;
	vec3_t		lightGridInverseSize;
	int			lightGridBounds[3];
	byte		*lightGridData;
	uint16_t	*lightGrid16;


	int			numClusters;
	int			clusterBytes;
	const byte	*vis;			// may be passed in by CM_LoadMap to save space

	char		*entityString;
	char		*entityParsePoint;
	
	//
	// OPENMOHAA-specific stuff
	//

	unsigned short* lightGridOffsets;
	byte        lightGridPalette[768];

    int numTerraPatches;
    cTerraPatchUnpacked_t* terraPatches;
    cTerraPatchUnpacked_t* activeTerraPatches;

    int numVisTerraPatches;
    cTerraPatchUnpacked_t** visTerraPatches;

    int numStaticModelData;
    byte* staticModelData;

    int numStaticModels;
    cStaticModelUnpacked_t* staticModels;

    int numVisStaticModels;
    cStaticModelUnpacked_t** visStaticModels;

    // Added in OPM: the world's solid brushes, every side, the sides against
    // the void that the compiler left out among them, for the sun's cascades
    // (R_LoadSunProxy, RB_DrawSunProxy)
    unsigned int sunProxyVao, sunProxyVbo;
    int          sunProxyVerts;
} world_t;

//
// OPENMOHAA-specific stuff
//=========================
typedef struct {
    float width;
    float height;
    float origin_x;
    float origin_y;
    float scale;
    shader_t* shader;
} sprite_t;
//=========================

/*
==============================================================================
MDV MODELS - meta format for vertex animation models like .md2, .md3, .mdc
==============================================================================
*/
typedef struct
{
	float           bounds[2][3];
	float           localOrigin[3];
	float           radius;
} mdvFrame_t;

typedef struct
{
	float           origin[3];
	float           axis[3][3];
} mdvTag_t;

typedef struct
{
	char            name[MAX_QPATH];	// tag name
} mdvTagName_t;

typedef struct
{
	vec3_t          xyz;
	int16_t         normal[4];
	int16_t         tangent[4];
} mdvVertex_t;

typedef struct
{
	float           st[2];
} mdvSt_t;

typedef struct mdvSurface_s
{
	surfaceType_t   surfaceType;

	char            name[MAX_QPATH];	// polyset name

	int             numShaderIndexes;
	int				*shaderIndexes;

	int             numVerts;
	mdvVertex_t    *verts;
	mdvSt_t        *st;

	int             numIndexes;
	glIndex_t      *indexes;

	struct mdvModel_s *model;
} mdvSurface_t;

typedef struct mdvModel_s
{
	int             numFrames;
	mdvFrame_t     *frames;

	int             numTags;
	mdvTag_t       *tags;
	mdvTagName_t   *tagNames;

	int             numSurfaces;
	mdvSurface_t   *surfaces;

	int             numVaoSurfaces;
	srfVaoMdvMesh_t  *vaoSurfaces;

	int             numSkins;
} mdvModel_t;


//======================================================================

typedef enum {
	MOD_BAD,
	MOD_BRUSH,
	MOD_MESH,
	MOD_MDR,
	MOD_IQM,

	//
	// OPENMOHAA-specific stuff
	//
    MOD_TIKI,
    MOD_SPRITE,
    MOD_VOLUME  // Added in OPM: a simulated explosion (tr_pyro.c)
} modtype_t;

typedef struct model_s {
	char		name[MAX_QPATH];
	modtype_t	type;
	int			index;		// model = tr.models[model->index]

	int			dataSize;	// just for listing purposes
	bmodel_t	*bmodel;		// only if type == MOD_BRUSH
	mdvModel_t	*mdv[MD3_MAX_LODS];	// only if type == MOD_MESH
	void	*modelData;			// only if type == (MOD_MDR | MOD_IQM)

	int			 numLods;

	// OPENMOHAA-specific stuff
    union {
        dtiki_t* tiki;
        sprite_t* sprite;
        struct pyroVolume_s* volume;
    } d;
    qboolean serveronly;
} model_t;


#define	MAX_MOD_KNOWN	1024

void		R_ModelInit (void);
model_t		*R_GetModelByHandle( qhandle_t hModel );
int			R_LerpTag( orientation_t *tag, qhandle_t handle, int startFrame, int endFrame, 
					 float frac, const char *tagName );
void		R_ModelBounds( qhandle_t handle, vec3_t mins, vec3_t maxs );

void		R_Modellist_f (void);

//====================================================

// OPM: was 2048; the old map's images go only once the new one is registered
//  (R_FreeUnusedImages), and with the material maps one SP map holds ~1250
#define BLOOM_LEVELS 6 // Added in OPM: half the view's size down to a 64th (RB_Bloom)
#define	MAX_DRAWIMAGES			4096
#define	MAX_SKINS				1024


// Added in OPM: 0x10000 before. All the views of a scene share the list, and
// the realtime lights' faces, the sun's cascades and the main view together
// went past it (R_RtFaceRoom). 24 bytes a surface, twice (the sort's scratch).
#define	MAX_DRAWSURFS			0x40000
#define	DRAWSURF_MASK			(MAX_DRAWSURFS-1)

/*

the drawsurf sort data is packed into a single 32 bit value so it can be
compared quickly during the qsorting process

the bits are allocated as follows:

0 - 1	: dlightmap index
//2		: used to be clipped flag REMOVED - 03.21.00 rad
2 - 6	: fog index
11 - 20	: entity index
21 - 31	: sorted shader index

	TTimo - 1.32
0-1   : dlightmap index
2-6   : fog index
7-16  : entity index
17-30 : sorted shader index

    SmileTheory - for pshadows
17-31 : sorted shader index
7-16  : entity index
2-6   : fog index
1     : pshadow flag
0     : dlight flag
*/
/*
#define	QSORT_FOGNUM_SHIFT	2
#define	QSORT_REFENTITYNUM_SHIFT	7
#define	QSORT_SHADERNUM_SHIFT	(QSORT_REFENTITYNUM_SHIFT+REFENTITYNUM_BITS)
*/
#define	QSORT_FOGNUM_SHIFT	2
#define	QSORT_REFENTITYNUM_SHIFT	4
#define	QSORT_STATICMODEL_SHIFT	(QSORT_REFENTITYNUM_SHIFT+REFENTITYNUM_BITS)
#define	QSORT_SHADERNUM_SHIFT	(QSORT_STATICMODEL_SHIFT+1)
#if (QSORT_SHADERNUM_SHIFT+SHADERNUM_BITS) > 32
	#error "Need to update sorting, too many bits."
#endif
#define QSORT_PSHADOW_SHIFT     1

extern	int			gl_filter_min, gl_filter_max;

/*
** performanceCounters_t
*/
typedef struct {
	int		c_sphere_cull_patch_in, c_sphere_cull_patch_clip, c_sphere_cull_patch_out;
	int		c_box_cull_patch_in, c_box_cull_patch_clip, c_box_cull_patch_out;
	int		c_sphere_cull_md3_in, c_sphere_cull_md3_clip, c_sphere_cull_md3_out;
	int		c_box_cull_md3_in, c_box_cull_md3_clip, c_box_cull_md3_out;

	int		c_leafs;
	int		c_dlightSurfaces;
	int		c_dlightSurfacesCulled;

	// How much of the frontend runs again for every sun shadow cascade. These
	// are counts, not times, so they cannot be confused by the GPU's clock.
	int		c_worldWalks;
	int		c_terrainPrepares;
	int		c_terrainTessellates;
	int		c_terrainSplits;
	int		c_terrainMerges;
	int		c_staticModelWalks;

	// Microseconds, because com_speeds only reports whole milliseconds and the
	// gap being chased here is a few of them across the whole frame.
	double	t_terrainPrepare;
	double	t_markLeaves;
	double	t_worldNode;
	double	t_surfaceScan;
	double	t_terrainSurfaces;
	double	t_staticModels;
	double	t_groundCover;
	double	t_shadowFrontend;
	// Entity submission, summed over every view. Skeletal entities repeat the
	// per-bone work once per view they appear in, so with
	// r_sunEntityShadowCascades 2 this is paid three times a frame.
	double	t_entitySurfaces;
	int		c_entitySubmissions;
} frontEndCounters_t;

// Wall clock in microseconds, for frontend attribution. SDL is already linked
// into the renderer, and ri.Milliseconds() is far too coarse here.
double R_MicroSeconds(void);

#define	FOG_TABLE_SIZE		256
#define FUNCTABLE_SIZE		1024
#define FUNCTABLE_SIZE2		10
#define FUNCTABLE_MASK		(FUNCTABLE_SIZE-1)


// the renderer front end should never modify glstate_t
typedef struct {
	qboolean	finishCalled;
	int			texEnv[2];
	int			faceCulling;
	int         faceCullFront;
	uint32_t    glStateBits;
	uint32_t    storedGlState;
	float           vertexAttribsInterpolation;
	qboolean        vertexAnimation;
	int             boneAnimation; // number of bones
	mat4_t          boneMatrix[IQM_MAX_JOINTS];
	uint32_t        vertexAttribsEnabled;  // global if no VAOs, tess only otherwise
	FBO_t          *currentFBO;
	vao_t          *currentVao;
	mat4_t        modelview;
	mat4_t        projection;
	mat4_t		modelviewProjection;
} glstate_t;

typedef enum {
	MI_NONE,
	MI_NVX,
	MI_ATI
} memInfo_t;

typedef enum {
	TCR_NONE = 0x0000,
	TCR_RGTC = 0x0001,
	TCR_BPTC = 0x0002,
} textureCompressionRef_t;

// GPU pass timers, see tr_gputimer.c. r_speeds 8 reports these.
#define GPUTIMER_FRAMES     4
// A four-cascade frame spends 2 (frame) + 16 (4 cascades x sunshadow+sunN)
// + 2 (prepass) + 2 (shadowmask) + 2 (main3d) + 2 (post) + 2 (present) = 28.
// Any extra view -- a portal sky or a mirror -- adds its own prepass and
// main3d pair on top, which is what pushed 32 over the edge and started
// dropping marks on exactly the busiest frames. The realtime lights' shadow
// faces are views of their own too, one or two hundred of them a frame;
// back to back spans of one timer are kept as one (R_GpuTimerMark), so they
// take a pair, but a frame that interleaves them with other timed work can
// still take more.
#define GPUTIMER_MAX_MARKS  256

typedef enum {
	GPUTIMER_FRAME,
	GPUTIMER_SUNSHADOW,
	GPUTIMER_SUN0,
	GPUTIMER_SUN1,
	GPUTIMER_SUN2,
	GPUTIMER_SUN3,
	GPUTIMER_RTSHADOW, // Added in OPM: the realtime lights' shadow faces (tr_rtlight.c)
	GPUTIMER_DEPTHPREPASS,
	GPUTIMER_SHADOWMASK,
	GPUTIMER_MAIN3D,
	GPUTIMER_POSTPROCESS,
	GPUTIMER_PRESENT,
	GPUTIMER_FLARES,   // Added in OPM: flares and lens flares, after a view
	GPUTIMER_SPRITES,  // Added in OPM: RC_SPRITE_SURFS
	GPUTIMER_AO,       // Added in OPM: r_gtao
	GPUTIMER_VOLUME,   // Added in OPM: r_volumetric
	GPUTIMER_TAA,      // Added in OPM: r_taa
	GPUTIMER_MOTIONBLUR, // Added in OPM: r_motionBlur
	GPUTIMER_PYRO,     // Added in OPM: simulated explosions (tr_pyro.c)
	GPUTIMER_SKY,      // Added in OPM: the sky's clouds (tr_skyclouds.c)

	GPUTIMER_COUNT
} gpuTimerId_t;

typedef struct {
	float		msec[GPUTIMER_COUNT];
	// Added in OPM: the frame's untimed time ("other"), by the pass it came
	// before; the frame's own slot is what came after the last pass
	float		gapBefore[GPUTIMER_COUNT];
	qboolean	valid;
	int			overflowed;
	int			numMarks;
} gpuTimerResults_t;

extern const char *const gpuTimerNames[GPUTIMER_COUNT];

// CPU pass timers. Deliberately the same passes as gpuTimerId_t above, so a
// pass can be read down both columns and compared: GPU time is what the card
// spent, CPU time is what the main thread spent handing it the work. The
// frame here is wall clock between swaps, which is the only number that can
// show the main thread waiting -- every other timer in this renderer measures
// work, and a thread blocked in the driver is doing none.
typedef enum {
	CPUTIMER_FRAME,			// wall clock, swap to swap
	CPUTIMER_BACKEND,		// all of RB_ExecuteRenderCommands

	// One per render command, so these are siblings and sum to BACKEND
	// (less whatever the small commands cost). Anything BACKEND has that
	// these do not is reported as unattributed rather than hidden.
	CPUTIMER_DRAWSURFS,		// RC_DRAW_SURFS
	CPUTIMER_POSTPROCESS,	// RC_POSTPROCESS
	CPUTIMER_SPRITES,		// RC_SPRITE_SURFS
	CPUTIMER_2D,			// RC_STRETCH_PIC + the flush that actually draws it
	// Added in OPM: RC_DRAW_BUFFER, the frame's first touch of the default
	// framebuffer (bind, draw buffer, the render target clear). A driver
	// holding the CPU back for its frame queue can block here, not at swap.
	CPUTIMER_DRAWBUFFER,
	// Added in OPM: the small commands (set color, color mask, clear depth,
	// cap shadow map), so backend has nothing left unattributed but the loop.
	CPUTIMER_SMALLCMDS,
	CPUTIMER_PRESENT,		// RB_PresentToScreen
	// The buffer swap and the optional qglFinish before it. This is where a
	// main thread waiting on the GPU ends up, so it is the bucket that
	// separates "the CPU is busy" from "the CPU is blocked": under
	// r_finish 1 essentially all GPU wait concentrates here.
	CPUTIMER_SWAPBUFFERS,

	// Nested inside DRAWSURFS. Reported on their own line and left out of
	// the sibling sum rather than double counted.
	CPUTIMER_SUNSHADOW,
	CPUTIMER_RTSHADOW,		// Added in OPM: the realtime lights' shadow faces
	CPUTIMER_DEPTHPREPASS,
	CPUTIMER_SHADOWMASK,
	CPUTIMER_MAIN3D,

	// Nested deeper still, inside whichever pass is drawing.
	CPUTIMER_TESSBUILD,		// deform, colour and alpha gen per batch
	CPUTIMER_TESSUPLOAD,	// RB_UpdateTessVao: the per-batch buffer uploads
	// Added in OPM: the main thread blocked on a fence because the card is
	// still reading a stream ring part or a skin arena (c_streamWaits counts
	// them). Inside whichever command was drawing, or swap for the arena.
	CPUTIMER_GPUWAIT,

	CPUTIMER_COUNT
} cpuTimerId_t;

extern const char *const cpuTimerNames[CPUTIMER_COUNT];

void     R_CpuTimerMark(int id, qboolean isEnd);
void     R_CpuTimerSwap(void);		// stamp wall frame time at the buffer swap
qboolean R_CpuTimerFrameEnd(void);	// fold the finished frame into the average
// The frame R_CpuTimerFrameEnd just folded, in ms, for hitch reporting.
void     R_CpuTimerLastFrame(double *out);
// p50/p95/p99/max of wall frame time over the window, in ms. Drains, like the
// averages, so one report window is one sample set.
qboolean R_CpuTimerPercentiles(double *p50, double *p95, double *p99, double *max, int *numFrames);
qboolean R_CpuTimerReport(double *out, int *numFrames, int minFrames);

#define R_CpuTimerBegin(id) R_CpuTimerMark((id), qfalse)
#define R_CpuTimerEnd(id)   R_CpuTimerMark((id), qtrue)

// Added in OPM: where a pass's CPU time goes, by what it draws. Exclusive:
// time is charged to one kind at a time, so a pass's kinds sum to it.
typedef enum {
	SURFPROF_LIST,		// the list itself: batches, entities and their lighting set up
	SURFPROF_WORLD,		// brush faces, patches, triangle soups, brush models
	SURFPROF_TERRAIN,
	SURFPROF_STATIC,	// static models
	SURFPROF_SKEL,		// skeletal models
	SURFPROF_OTHER,		// sprites, marks, polys, ground cover...
	SURFPROF_DRAW,		// RB_EndSurface: a batch's stages set up and drawn
	SURFPROF_COUNT
} surfProfKind_t;

void RB_SurfProfBegin(void);	// at the start of a draw surface list
void RB_SurfProfEnd(void);
int  RB_SurfProfSwitch(int kind);	// charge the time so far, then to kind; the kind before
void RB_SurfProfSurface(surfaceType_t type);	// a surface of the list is next
void R_SurfProfReport(int numFrames);

void R_GpuTimerInit(void);
void R_GpuTimerShutdown(void);
void R_GpuTimerFrameEnd(void);
void R_GpuTimerMark(int id, qboolean isEnd);
qboolean R_GpuTimerReport(gpuTimerResults_t *out, int *numFrames, int minFrames);

#define R_GpuTimerBegin(id) R_GpuTimerMark((id), qfalse)
#define R_GpuTimerEnd(id)   R_GpuTimerMark((id), qtrue)

// We can't change glConfig_t without breaking DLL/vms compatibility, so
// store extensions we have here.
typedef struct {
	qboolean    intelGraphics;

	qboolean	occlusionQuery;
	GLenum		occlusionQueryTarget;

	qboolean	timerQuery;
	qboolean	bufferStorage; // Added in OPM: QGL_ARB_buffer_storage_PROCS, for r_tessStream

	int glslMajorVersion;
	int glslMinorVersion;
	int glslMaxAnimatedBones;

	memInfo_t   memInfo;

	qboolean framebufferObject;
	int maxRenderbufferSize;
	int maxColorAttachments;

	qboolean textureFloat;
	textureCompressionRef_t textureCompression;
	qboolean swizzleNormalmap;
	
	qboolean framebufferMultisample;
	qboolean framebufferBlit;

	qboolean depthClamp;
	qboolean seamlessCubeMap;

	qboolean vertexArrayObject;
	qboolean directStateAccess;

	int maxVertexAttribs;
	qboolean gpuVertexAnimation;

	GLenum vaoCacheGlIndexType; // GL_UNSIGNED_INT or GL_UNSIGNED_SHORT
	size_t vaoCacheGlIndexSize; // must be <= sizeof( vaoCacheGlIndex_t )

	// OpenGL ES extensions
	qboolean readDepth;
	qboolean readStencil;
	qboolean shadowSamplers;
	qboolean standardDerivatives;
} glRefConfig_t;


typedef struct {
	int		c_surfaces, c_shaders, c_vertexes, c_indexes, c_totalIndexes;
	int     c_surfBatches;
	int     c_sunCascadeSurfs[4];
	int     c_drawCalls;
	int     c_bufferUploads;
	int     c_streamBatches; // Added in OPM: batches copied into the tess ring (r_tessStream)
	int     c_streamWaits;   // and the times it had to wait for the card to be done with a part of it
	int     c_skinArenaDraws; // batches drawn from a posed surface's copy, nothing copied
	int     c_skelGpuDraws;   // Added in OPM: surfaces the vertex program posed (tr_skelgpu.cpp)
	int     c_skelGpuCpu[8];  // and those left to the CPU, by why (skelGpuWhy_t)
	float	c_overDraw;
	
	int		c_vaoBinds;
	int		c_vaoVertexes;
	int		c_vaoIndexes;

	int     c_staticVaoDraws;
	int     c_dynamicVaoDraws;

	int		c_dlightVertexes;
	int		c_dlightIndexes;

	int		c_flareAdds;
	int		c_flareTests;
	int		c_flareRenders;

	int     c_glslShaderBinds;
	int     c_genericDraws;
	int     c_lightallDraws;
	int     c_fogDraws;
	int     c_dlightDraws;

	int		msec;			// total msec for backend run

	// Microseconds, indexed by cpuTimerId_t. Same reason as the frontend's
	// t_* fields: msec above is whole milliseconds and the whole frame is
	// only about ten of them.
	double	t_cpu[CPUTIMER_COUNT];

	//
	// OPENMOHAA-specific stuff
	//

	int		c_characterlights;
} backEndCounters_t;

// all state modified by the back end is separated
// from the front end state
typedef struct {
	trRefdef_t	refdef;
	viewParms_t	viewParms;
	orientationr_t	ori;
	backEndCounters_t	pc;
	qboolean	isHyperspace;
	trRefEntity_t	*currentEntity;
	qboolean	skyRenderedThisView;	// flag for drawing sun

	qboolean	projection2D;	// if qtrue, drawstretchpic doesn't need to change modes
	qboolean	screenOverlay;	// Added in OPM: lens flares, quads on the screen that no light reaches
	// Added in OPM: with MSAA, the resolved image the post process left, which
	// the rest of the frame (2D, any later scene) draws on and is presented
	// from, rather than copied back into the multisampled one and resolved
	// again (RB_TargetFbo); NULL until then
	FBO_t		*postFbo;
	byte		color2D[4];
	qboolean	vertexes2D;		// shader needs to be finished
	trRefEntity_t	entity2D;	// currentEntity will point at this when doing 2D rendering

	FBO_t *last2DFBO;
	qboolean    colorMask[4];
	qboolean    depthFill;
	qboolean    motionObjects; // Added in OPM: r_motionBlur drawing the moving models' movements (RB_MotionBlurDrawTess)
	qboolean    depthPrepassed; // Added in OPM: this view's depth is already laid down (r_earlyZ)
	qboolean    gtaoOn;         // Added in OPM: r_gtao's occlusion is there for the view being drawn (TMU_RTAO)
	qboolean    softDepth; // Added in OPM: the view's depth is in tr.hdrDepthImage (soft particles)
	qboolean    waterScene; // Added in OPM: the view as it was before its water is in tr.waterSceneImage
	qboolean    particleScene; // Added in OPM: the view as it was before its first dust or smoke is in tr.waterSceneImage
	float       greyscale;

	//
	// OPENMOHAA-specific stuff
	//
    sphereor_t spheres[MAX_SPHERE_LIGHTS];
    unsigned short numSpheresUsed;
    // the scene the spheres above were handed out for
    int sphereFrameCount;
    int sphereFrameSceneNum;
    sphereor_t* currentSphere;
    sphereor_t spareSphere;
    sphereor_t hudSphere;
    cStaticModelUnpacked_t* currentStaticModel;

    // MOH:AA's global distance fog. GL1 drives this with fixed function
    // GL_FOG, which does not exist here, so it is applied in the shaders.
    qboolean	globalFogEnabled;
    vec4_t		globalFogColor;
    float		globalFogStart;
    float		globalFogInvRange;
    float shaderStartTime;
    int dsStreamVert;

    // Added in OPM: the realtime lights the surface being added to tess
    // cannot take, so that a batch begun again when it is full takes those
    // of the surface that filled it (0 outside the draw surface lists: all)
    uint64_t rtSurfaceCulled;
} backEndState_t;

/*
** trGlobals_t 
**
** Most renderer globals are defined here.
** backend functions should never modify any of these fields,
** but may read fields that aren't dynamically modified
** by the frontend.
*/
typedef struct {
	qboolean				registered;		// cleared at shutdown, set at beginRegistration

	int						visIndex;
	int						visClusters[MAX_VISCOUNTS];
	int						visCounts[MAX_VISCOUNTS];	// incremented every time a new vis cluster is entered

	int						frameCount;		// incremented every frame
	int						sceneCount;		// incremented every scene
	int						viewCount;		// incremented every view (twice a scene if portaled)
											// and every R_MarkFragments call

	int						frameSceneNum;	// zeroed at RE_BeginFrame

	qboolean				worldMapLoaded;
	qboolean				worldDeluxeMapping;
	vec2_t                  autoExposureMinMax;
	vec3_t                  toneMinAvgMaxLevel;
	world_t					*world;

	const byte				*externalVisData;	// from RE_SetWorldVisData, shared with CM_Load

	image_t					*defaultImage;
	image_t					*scratchImage[32];
	image_t					*fogImage;
	image_t					*dlightImage;	// inverse-quare highlight for projective adding
	image_t					*flareImage;
	image_t					*whiteImage;			// full of 0xff
	image_t					*flatNormalImage;		// tangent-space (0,0,1), for stages with no normal map
	image_t					*identityLightImage;	// full of tr.identityLightByte

	image_t                 *shadowCubemaps[MAX_DLIGHTS];
	

	image_t					*renderImage;
	image_t					*sunRaysImage;
	image_t					*renderDepthImage;
	image_t					*pshadowMaps[MAX_DRAWN_PSHADOWS];
	image_t					*screenScratchImage;
	// Added in OPM: r_taa's blend of the frames, two taking turns (tr_taa.c)
	image_t					*taaImage[2];
	image_t					*motionBlurImage; // Added in OPM: r_motionBlur's smeared frame (tr_motionblur.c)
	image_t					*motionObjectImage;   // the moving models' movements
	image_t					*motionVelocityImage; // each pixel's smear and distance
	image_t					*motionTileImage[3];  // the longest smear in each tile's rows, each tile, and about it
	image_t					*motionPrevBoneImage; // the last frame's bones, where this frame's are in tr.skelBoneImage
	// Added in OPM: SMAA (tr_smaa.c)
	image_t					*smaaEdgesImage;
	image_t					*smaaBlendImage;
	image_t					*smaaAreaImage;
	image_t					*smaaSearchImage;
	image_t					*textureScratchImage[2];
	image_t                 *quarterImage[2];
	image_t                 *bloomImage[BLOOM_LEVELS]; // Added in OPM: the bloom's levels, each half the last (RB_Bloom)
	image_t					*calcLevelsImage;
	image_t					*targetLevelsImage;
	image_t					*fixedLevelsImage;
	image_t					*sunShadowDepthImage[4];
	image_t                 *screenShadowImage;
	image_t                 *screenSsaoImage;
	image_t                 *ssrPrevImage; // Added in OPM: r_ssr
	image_t                 *gtaoImage;     // Added in OPM: r_gtao, the view's ambient occlusion
	image_t                 *gtaoBlurImage; // and half of its blur
	image_t                 *gtaoDepthImage; // the depth at that size, read by both
	image_t                 *volumeImage;     // Added in OPM: r_volumetric, the light in the air, at half the view's size
	image_t                 *volumeBlurImage; // and half of its blur
	image_t                 *froxelLightImage[2]; // Added in OPM: r_volumetric 2, the grid of the air's cells lit (FROXEL_TILES slices a row), this frame's and last
	image_t                 *froxelSumImage[2]; // and summed from the eye, in passes from one to the other
	image_t                 *froxelDepthImage; // and each tile of the view's furthest depth
	image_t                 *froxelDepthQuarterImage;
	image_t                 *pyroImage;  // Added in OPM: simulated explosions at half size (tr_pyro.c) // and each quarter tile's, on the way (raw depth)
	image_t					*hdrDepthImage;
	image_t					*waterSceneImage; // Added in OPM: the view before its water (tr_water.c)
	image_t					*waterSkyImage; // Added in OPM: the sky box water mirrors, a cubemap (tr_water.c)
	image_t					*waterReflectImage; // Added in OPM: the view water mirrors (tr_water.c)
	image_t					*waterReflectDepthImage; // and its depth, for the air in it (tr_froxel.c)
	image_t					*beachGroundImage; // Added in OPM: the beach's ground, its height from above (tr_water.c)
	image_t					*rainCoverImage;   // Added in OPM: the highest of the world at each place, from above: what keeps the rain off (tr_water.c)
	image_t					*cloudShadowImage; // Added in OPM: a noise of clouds, for their shadows (tr_atmos.c)
	image_t					*skyDomeImage;     // Added in OPM: the sky's clouds by the way to look (tr_skyclouds.c)
	image_t					*waterRippleImage[2]; // Added in OPM: the water's ripples (tr_water.c)
	image_t                 *renderCubeImage;
	
	image_t					*textureDepthImage;

	FBO_t					*renderFbo;
	FBO_t					*msaaResolveFbo;
	FBO_t					*sunRaysFbo;
	FBO_t					*depthFbo;
	FBO_t					*pshadowFbos[MAX_DRAWN_PSHADOWS];
	FBO_t					*screenScratchFbo;
	FBO_t					*smaaEdgesFbo;	// Added in OPM: SMAA (tr_smaa.c)
	FBO_t					*taaFbo[2];	// Added in OPM: r_taa (tr_taa.c), taking turns
	FBO_t					*motionBlurFbo;	// Added in OPM: r_motionBlur (tr_motionblur.c)
	FBO_t					*motionObjectFbo;
	FBO_t					*motionVelocityFbo;
	FBO_t					*motionTileFbo[3];
	FBO_t					*smaaBlendFbo;
	FBO_t					*textureScratchFbo[2];
	FBO_t                   *quarterFbo[2];
	FBO_t                   *bloomFbo[BLOOM_LEVELS];
	FBO_t					*calcLevelsFbo;
	FBO_t					*targetLevelsFbo;
	FBO_t					*sunShadowFbo[4];
	FBO_t					*screenShadowFbo;
	FBO_t					*screenSsaoFbo;
	FBO_t					*ssrPrevFbo;  // Added in OPM: r_ssr, the last frame before its tone map
	float                   ssrPrevViewProj[16]; // and the world to its clip space
	int                     ssrPrevFrame; // the frame it is from (0: none yet)
	FBO_t					*gtaoFbo;
	FBO_t					*gtaoBlurFbo;
	FBO_t					*gtaoDepthFbo;
	FBO_t					*volumeFbo;
	FBO_t					*volumeBlurFbo;
	FBO_t					*froxelLightFbo[2];
	FBO_t					*froxelSumFbo[2];
	FBO_t					*pyroFbo;
	FBO_t					*skyDomeFbo;  // Added in OPM: the sky's clouds (tr_skyclouds.c)
	FBO_t					*froxelDepthFbo;
	FBO_t					*froxelDepthQuarterFbo;
	FBO_t					*hdrDepthFbo;
	FBO_t					*waterSceneFbo;
	FBO_t					*waterReflectFbo;
	FBO_t					*waterRippleFbo[2]; // Added in OPM: the ripples' grid, this step and the last
	FBO_t                   *renderCubeFbo;

	shader_t				*defaultShader;
	shader_t				*shadowShader;
	shader_t				*projectionShadowShader;

	shader_t				*flareShader;
	shader_t				*sunShader;
	shader_t				*sunFlareShader;

	int						numLightmaps;
	int						lightmapSize;
	image_t					**lightmaps;
	image_t					**deluxemaps;

	int						fatLightmapCols;
	int						fatLightmapRows;

	int                     numCubemaps;
	cubemap_t               *cubemaps;

	trRefEntity_t			*currentEntity;
	trRefEntity_t			worldEntity;		// point currentEntity at this when rendering world
	int						currentEntityNum;
	int						shiftedEntityNum;	// currentEntityNum << QSORT_REFENTITYNUM_SHIFT
	model_t					*currentModel;

	//
	// GPU shader programs
	//
	shaderProgram_t genericShader[GENERICDEF_COUNT];
	shaderProgram_t genericSlimShader[GENERICDEF_COUNT]; // Added in OPM: without the realtime lights' per-pixel loop (GLSL_InitGenericShader)
	shaderProgram_t textureColorShader;
	shaderProgram_t rtSkyBakeShader; // Added in OPM: the sky a lightmap texel sees (tr_rtlight.c)
	shaderProgram_t sunProxyShader;  // Added in OPM: the world's solid brushes into the sun's cascades (RB_DrawSunProxy)
	shaderProgram_t rtLampBakeShader; // Added in OPM: a lamp's light on the lightmaps (R_RtBakeLamps)
	shaderProgram_t rtBakeFillShader; // Added in OPM: and its texels no surface covers filled (R_RtLivePass)
	shaderProgram_t fogShader[FOGDEF_COUNT];
	shaderProgram_t dlightShader[DLIGHTDEF_COUNT];
	shaderProgram_t lightallShader[LIGHTDEF_COUNT];
	shaderProgram_t shadowmapShader[SHADOWMAPDEF_COUNT];
	shaderProgram_t pshadowShader;
	shaderProgram_t down4xShader;
	shaderProgram_t bokehShader;
	shaderProgram_t tonemapShader;
	shaderProgram_t calclevels4xShader[2];
	shaderProgram_t shadowmaskShader;
	shaderProgram_t volumetricShader; // Added in OPM: r_volumetric (volumetric_fp.glsl)
	shaderProgram_t pyroShader;       // Added in OPM: simulated explosions (pyro_fp.glsl, tr_pyro.c)
	shaderProgram_t pyroCompositeShader; // and their half size image over the view
	shaderProgram_t skyCloudsShader;  // Added in OPM: the sky's clouds marched into the dome (skyclouds_fp.glsl, tr_skyclouds.c)
	shaderProgram_t skyCompositeShader; // and laid over a view's sky
	shaderProgram_t froxelShader[4];  // Added in OPM: r_volumetric 2 (froxel_fp.glsl): FROXEL_LIGHT, FROXEL_INTEGRATE, FROXEL_APPLY, FROXEL_DEPTH
	shaderProgram_t ssaoShader;
	shaderProgram_t gtaoShader; // Added in OPM: r_gtao (gtao_fp.glsl)
	shaderProgram_t depthBlurShader[4];
	shaderProgram_t testcubeShader;
	shaderProgram_t greyscaleShader;
	shaderProgram_t waterShader; // Added in OPM (tr_water.c)
	shaderProgram_t lensShader;   // Added in OPM: what is on the lens (tr_lens.c)
	shaderProgram_t bloomShader;  // Added in OPM: the bloom (RB_Bloom)
	shaderProgram_t taaShader;     // Added in OPM: r_taa (tr_taa.c)
	shaderProgram_t taaDepthShader; // Added in OPM: the depth blended surfaces are tested against after it (tr_taa.c)
	shaderProgram_t motionBlurShader; // Added in OPM: r_motionBlur (tr_motionblur.c)
	shaderProgram_t mbObjectShader[2]; // its moving models: posed on the CPU, by the vertex program
	shaderProgram_t mbVelocityShader;
	shaderProgram_t mbTileShader[3];   // the longest smear in the tiles' rows, the tiles, and about them
	shaderProgram_t smaaShader[3]; // Added in OPM: SMAA's edges, weights, blend (tr_smaa.c)
	shaderProgram_t rippleShader; // Added in OPM: the water's ripples, a step (tr_water.c)
	shaderProgram_t beachShader[2]; // Added in OPM: the wet beach, darkened and then lit (tr_water.c)


	// -----------------------------------------

	viewParms_t				viewParms;

	float					identityLight;		// 1.0 / ( 1 << overbrightBits )
	int						identityLightByte;	// identityLight * 255
	int						overbrightBits;		// r_overbrightBits->integer, but set to 0 if no hw gamma

	orientationr_t			ori;					// for current entity

	trRefdef_t				refdef;

	int						viewCluster;

	float                   sunShadowScale;

	qboolean                sunShadows;
	vec3_t					sunLight;			// from the sky shader for this level
	vec3_t					sunDirection;
	vec3_t                  lastCascadeSunDirection;
	float                   lastCascadeSunMvp[16];

	// Cascade 2 (the wide mid/far split) is otherwise re-rendered every
	// frame the camera moves at all, same as the near cascades, but unlike
	// them it carries no entities by default -- so it's safe to reuse
	// whenever the camera has stayed close to where it was last rendered
	// from. See the cascade 2 check in RE_RenderScene.
	qboolean                haveCascade2Cache;
	vec3_t                  lastCascade2Origin;
	vec3_t                  lastCascade2Forward;
	float                   lastCascade2Mvp[16];
	// r_sunCascadeStagger: when each of cascades 1-2 was last drawn
	int                     cascadeStaggerFrame;
	qboolean                haveCascadeKept[3];
	vec3_t                  cascadeKeptOrigin[3];
	vec3_t                  cascadeKeptForward[3];
	float                   cascadeKeptMvp[3][16];

	frontEndCounters_t		pc;
	int						frontEndMsec;		// not in pc due to clearing issue

	//
	// put large tables at the end, so most elements will be
	// within the +/32K indexed range on risc processors
	//
	model_t					*models[MAX_MOD_KNOWN];
	int						numModels;

	int						numImages;
	image_t					*images[MAX_DRAWIMAGES];

	int						numFBOs;
	FBO_t					*fbos[MAX_FBOS];

	int						numVaos;
	vao_t					*vaos[MAX_VAOS];

	// shader indexes from other modules will be looked up in tr.shaders[]
	// shader indexes from drawsurfs will be looked up in sortedShaders[]
	// lower indexed sortedShaders must be rendered first (opaque surfaces before translucent)
	int						numShaders;
	shader_t				*shaders[MAX_SHADERS];
	shader_t				*sortedShaders[MAX_SHADERS];

	int						numSkins;
	skin_t					*skins[MAX_SKINS];

	GLuint					sunFlareQuery[2];
	int						sunFlareQueryIndex;
	qboolean				sunFlareQueryActive[2];

	gpuTimerResults_t		gpuTimer;

	float					sinTable[FUNCTABLE_SIZE];
	float					squareTable[FUNCTABLE_SIZE];
	float					triangleTable[FUNCTABLE_SIZE];
	float					sawToothTable[FUNCTABLE_SIZE];
	float					inverseSawToothTable[FUNCTABLE_SIZE];
	float					fogTable[FOG_TABLE_SIZE];

	//
	// OPENMOHAA-specific stuff
    //

    int currentSpriteNum;
    int shiftedIsStatic;

    int overbrightShift;
    float overbrightMult;

    portalsky_t portalsky;
    qboolean skyRendered;
    qboolean portalRendered;

    spherel_t sSunLight;
    spherel_t sLights[1532];
    int numSLights;

    // Added in OPM: the realtime lights (tr_rtlight.c)
    image_t *rtShadowImage[3]; // what stands still, what moves, the world as compiled
    FBO_t   *rtShadowFbo[3];
    int      rtNumActive;      // lights in rtLightData this frame
    int      rtCandidate;      // the light whose faces of what moves are being drawn, its bit in rtLights
    vec4_t   rtLightData[RT_MAX_LIGHTS * RT_LIGHT_VEC4S];
    int      rtLightGeneration; // a new one each time rtLightData is written
    float    rtLightReach[RT_MAX_LIGHTS]; // how far each gives more than r_rtCutoff, < 0: nowhere
    uint64_t rtDrawCulled;     // the lights that cannot reach the surfaces being added (R_AddDrawSurf), 0: none
    vec4_t   rtParams;         // lights, atlas tiles a side, mode, scale
    vec4_t   rtSunDir;         // w: 1 with a sun
    vec4_t   rtSunColor;
    vec4_t   rtAmbient;
    image_t *rtCapsuleImage;   // two texels a capsule: (a, radius), (b, 0)
    image_t *rtSkyImage;       // the sky's depth from each of its directions, a tile each
    FBO_t   *rtSkyFbo;
    FBO_t   *rtSkyBakeFbo;     // the sky's lightmaps are drawn through it, a page at a time
    image_t *rtSkyRegionImage; // Added in OPM: the sky's depth over one part of the world, sharper, for its lightmaps (R_RtSkyRegionStep)
    FBO_t   *rtSkyRegionFbo;
    image_t **rtSkyLightmaps;  // a page each of tr.lightmaps: the sky each texel sees, NULL until drawn
    int      rtNumSkyLightmaps;
    vec4_t   rtSkyRows[RT_SKY_DIRS * 4]; // each direction's projection, the rows giving x, y and depth, then the direction
    vec4_t   rtSkyColor;       // the sky's light; w: how far it has come in, 0 none
    image_t *rtBounceImage;    // the light bounced onto each texel of the lightmaps' first page (R_RtBounce), NULL until worked out
    image_t *rtBounceLampImage; // and the lamps' light bounced, apart from the daylight's (RT_BOUNCE_LAMPS)
    vec4_t   rtBounce;         // its scale out under the sky (x), deep in a room (y), the probes' (z); w: how far it has come in, 0 none
    int      rtSkyGeneration;  // a new one each time rtSkyRows is written
    image_t *skelBoneImage;    // Added in OPM: the frame's bones, four texels each (tr_skelgpu.c)
    image_t *skelMorphImage;   // Added in OPM: each posed surface's vertexes' morphs: offset, which target (tr_skelgpu.c)
    int rendererhandle;
    qboolean shadersParsed;
    int frame_skel_index;
    int skel_index[1024];
    fontheader_t* pFontDebugStrings;
    int farclip;
} trGlobals_t;

extern backEndState_t	backEnd;

extern trGlobals_t	tr;

// Added in OPM: where the frame draws now (backEndState_t.postFbo)
static ID_INLINE FBO_t *RB_TargetFbo(void) { return backEnd.postFbo ? backEnd.postFbo : tr.renderFbo; }
extern glstate_t	glState;		// outside of TR since it shouldn't be cleared during ref re-init
extern glRefConfig_t glRefConfig;

//
// cvars
//
extern cvar_t	*r_flareSize;
extern cvar_t	*r_flareFade;
// coefficient for the flare intensity falloff function.
#define FLARE_STDCOEFF "150"
extern cvar_t	*r_flareCoeff;

extern cvar_t	*r_railWidth;
extern cvar_t	*r_railCoreWidth;
extern cvar_t	*r_railSegmentLength;

extern cvar_t	*r_ignore;				// used for debugging anything
extern cvar_t	*r_verbose;				// used for verbose debug spew

extern cvar_t	*r_znear;				// near Z clip plane
extern cvar_t	*r_znearViewModel;		// Added in OPM: the view weapon's near Z clip plane
extern cvar_t	*r_zproj;				// z distance of projection plane
extern cvar_t	*r_stereoSeparation;			// separation of cameras for stereo rendering

extern cvar_t	*r_measureOverdraw;		// enables stencil buffer overdraw measurement

extern cvar_t	*r_lodbias;				// push/pull LOD transitions
extern cvar_t	*r_lodscale;

extern cvar_t	*r_inGameVideo;				// controls whether in game video should be draw
extern cvar_t	*r_fastsky;				// controls whether sky should be cleared or drawn
extern cvar_t	*r_drawSun;				// controls drawing of sun quad
extern cvar_t	*r_dynamiclight;		// dynamic lights enabled/disabled
extern cvar_t	*r_dlightBacks;			// dlight non-facing surfaces for continuity

extern	cvar_t	*r_norefresh;			// bypasses the ref rendering
extern	cvar_t	*r_drawentities;		// disable/enable entity rendering
extern	cvar_t	*r_drawworld;			// disable/enable world rendering
extern	cvar_t	*r_speeds;				// various levels of information display
extern  cvar_t	*r_detailTextures;		// enables/disables detail texturing stages
extern	cvar_t	*r_novis;				// disable/enable usage of PVS
extern	cvar_t	*r_nocull;
extern	cvar_t	*r_facePlaneCull;		// enables culling of planar surfaces with back side test
extern	cvar_t	*r_nocurves;
extern	cvar_t	*r_showcluster;

extern cvar_t	*r_gamma;
extern cvar_t	*r_displayRefresh;		// optional display refresh option

extern  cvar_t  *r_ext_framebuffer_object;
extern  cvar_t  *r_ext_texture_float;
extern  cvar_t  *r_ext_framebuffer_multisample;
extern  cvar_t  *r_arb_seamless_cube_map;
extern  cvar_t  *r_arb_vertex_array_object;
extern  cvar_t  *r_ext_direct_state_access;

extern	cvar_t	*r_nobind;						// turns off binding to appropriate textures
extern	cvar_t	*r_singleShader;				// make most world faces use default shader
extern	cvar_t	*r_roundImagesDown;
extern	cvar_t	*r_colorMipLevels;				// development aid to see texture mip usage
extern	cvar_t	*r_picmip;						// controls picmip values
extern	cvar_t	*r_finish;
extern	cvar_t	*r_textureMode;
extern	cvar_t	*r_offsetFactor;
extern	cvar_t	*r_offsetUnits;

extern	cvar_t	*r_fullbright;					// avoid lightmap pass
extern	cvar_t	*r_lightmap;					// render lightmaps only
extern	cvar_t	*r_vertexLight;					// vertex lighting mode for better performance
extern	cvar_t	*r_uiFullScreen;				// ui is running fullscreen

extern	cvar_t	*r_logFile;						// number of frames to emit GL logs
extern	cvar_t	*r_showtris;					// enables wireframe rendering of the world
extern	cvar_t	*r_showsky;						// forces sky in front of all surfaces
extern	cvar_t	*r_shownormals;					// draws wireframe normals
extern	cvar_t	*r_clear;						// force screen clear every frame

extern	cvar_t	*r_shadows;						// controls shadows: 0 = none, 1 = blur, 2 = stencil, 3 = black planar projection
extern	cvar_t	*r_flares;						// light flares

extern	cvar_t	*r_intensity;

extern	cvar_t	*r_lockpvs;
extern	cvar_t	*r_noportals;
extern	cvar_t	*r_portalOnly;

extern	cvar_t	*r_subdivisions;
extern	cvar_t	*r_lodCurveError;
extern	cvar_t	*r_skipBackEnd;

extern	cvar_t	*r_anaglyphMode;

extern  cvar_t  *r_externalGLSL;

extern  cvar_t  *r_hdr;
extern  cvar_t  *r_floatLightmap;
extern  cvar_t  *r_postProcess;

extern  cvar_t  *r_toneMap;
extern  cvar_t  *r_forceToneMap;
extern  cvar_t  *r_forceToneMapMin;
extern  cvar_t  *r_forceToneMapAvg;
extern  cvar_t  *r_forceToneMapMax;

extern  cvar_t  *r_autoExposure;
extern  cvar_t  *r_forceAutoExposure;
extern  cvar_t  *r_autoExposureKey;
extern  cvar_t  *r_autoExposureStrength;
extern  cvar_t  *r_autoExposureMinEV;
extern  cvar_t  *r_autoExposureMaxEV;
extern  cvar_t  *r_autoExposureDarkSpeed;
extern  cvar_t  *r_autoExposureBrightSpeed;
extern  cvar_t  *r_autoExposureDebug;
void RB_EyeAdaptShutdown(void); // Added in OPM: eye adaptation's read back buffer (tr_postprocess.c)
extern  cvar_t  *r_forceAutoExposureMin;
extern  cvar_t  *r_forceAutoExposureMax;

extern  cvar_t  *r_cameraExposure;

extern  cvar_t  *r_depthPrepass;
extern  cvar_t  *r_earlyZ;
extern  cvar_t  *r_ssao;
extern  cvar_t  *r_ssr;
extern  cvar_t  *r_ssrStrength;
extern  cvar_t  *r_ssrDistance;
extern  cvar_t  *r_gtao;
extern  cvar_t  *r_gtaoRadius;
extern  cvar_t  *r_gtaoStrength;
extern  cvar_t  *r_volumetric;
extern  cvar_t  *r_volumetricDensity;
extern  cvar_t  *r_volumetricAnisotropy;
extern  cvar_t  *r_volumetricSun;
extern  cvar_t  *r_volumetricLamps;
extern  cvar_t  *r_volumetricRange;

extern  cvar_t  *r_normalMapping;
extern  cvar_t  *r_specularMapping;
extern  cvar_t  *r_deluxeMapping;
extern  cvar_t  *r_parallaxMapping;
extern  cvar_t  *r_parallaxMapOffset;
extern  cvar_t  *r_parallaxMapShadows;
extern  cvar_t  *r_cubeMapping;
extern  cvar_t  *r_cubemapSize;
extern  cvar_t  *r_cubemapStrength;
extern  cvar_t  *r_deluxeSpecular;
extern  cvar_t  *r_pbr;
extern  cvar_t  *r_baseNormalX;
extern  cvar_t  *r_baseNormalY;
extern  cvar_t  *r_baseParallax;
extern  cvar_t  *r_baseSpecular;
extern  cvar_t  *r_baseGloss;
extern  cvar_t  *r_glossType;
extern  cvar_t  *r_dlightMode;
extern  cvar_t  *r_pshadowDist;
extern  cvar_t  *r_mergeLightmaps;
extern  cvar_t  *r_imageUpsample;
extern  cvar_t  *r_imageUpsampleMaxSize;
extern  cvar_t  *r_imageUpsampleType;
extern  cvar_t  *r_genNormalMaps;
extern  cvar_t  *r_forceSun;
extern  cvar_t  *r_forceSunLightScale;
extern  cvar_t  *r_forceSunAmbientScale;
extern  cvar_t  *r_sunlightMode;
extern  cvar_t  *r_drawSunRays;
extern  cvar_t  *r_breathBlur;
extern  cvar_t  *r_scopeBlur;
extern  cvar_t  *r_sunShadows;

// Added in OPM: the realtime lights (tr_rtlight.c)
extern  cvar_t  *r_realtimeLighting;
extern  cvar_t  *r_rtScale;
extern  cvar_t  *r_rtShadows;
extern  cvar_t  *r_rtShadowTile;
extern  cvar_t  *r_rtSky;
extern  cvar_t  *r_rtSkyTile;
extern  cvar_t  *r_rtFacesPerFrame;
extern  cvar_t  *r_rtMaxLights;
extern  cvar_t  *r_rtShadowSlope;
extern  cvar_t  *r_rtAmbient;
extern  cvar_t  *r_rtDynamicLights;
extern  cvar_t  *r_rtShadowCharacters;
extern  cvar_t  *r_rtDarkest;
extern  cvar_t  *r_rtDlights;
extern  cvar_t  *r_rtLightsAtFixtures;
extern  cvar_t  *r_rtCapsules;
extern  cvar_t  *r_rtDebug;
extern  cvar_t  *r_sunShadowScale;
extern  cvar_t  *r_sunShadowBrushes;
void RB_DrawSunProxy(void);
extern  cvar_t  *r_shadowFilter;
extern  cvar_t  *r_shadowBlur;
extern  cvar_t  *r_contactShadows;
extern  cvar_t  *r_contactShadowLength;
extern  cvar_t  *r_contactShadowThickness;
extern  cvar_t  *r_shadowMapSize;
extern  cvar_t  *r_sunShadowFarSize;
extern  cvar_t  *r_sunShadowStable;
extern  cvar_t  *r_shadowCascadeZNear;
extern  cvar_t  *r_shadowCascadeZFar;
extern  cvar_t  *r_shadowCascadeZBias;
extern  cvar_t  *r_sunEntityShadowCascades;
extern  cvar_t  *r_sunCascade2CacheDist;
extern  cvar_t  *r_sunCascade2CacheAngle;
extern  cvar_t  *r_sunCascadeStagger;
extern  cvar_t  *r_skelCull;
extern  cvar_t  *r_prepassFarModels;
extern  cvar_t  *r_skinCache;
extern  cvar_t  *r_softParticles;
extern  cvar_t  *r_alphaToCoverage;
extern  cvar_t  *r_ignoreDstAlpha;

extern	cvar_t	*r_greyscale;

extern	cvar_t	*r_ignoreGLErrors;

extern	cvar_t	*r_overBrightBits;
extern	cvar_t	*r_mapOverBrightBits;

extern	cvar_t	*r_debugSurface;
extern	cvar_t	*r_simpleMipMaps;

extern	cvar_t	*r_showImages;
extern	cvar_t	*r_debugSort;

extern	cvar_t	*r_printShaders;

extern cvar_t	*r_marksOnTriangleMeshes;

//
// OPENMOHAA-specific stuff
//=========================

extern int r_sequencenumber;

// DRAWING

extern cvar_t	*r_drawentitypoly;
extern cvar_t	*r_drawstaticmodels;
extern cvar_t	*r_drawstaticmodelpoly;
extern cvar_t	*r_drawstaticdecals;
extern cvar_t	*r_drawterrain;
extern cvar_t	*r_drawsprites;
extern cvar_t	*r_drawspherelights;
extern cvar_t	*r_fastentlight;

extern cvar_t	*r_static_shaderdata0;
extern cvar_t	*r_static_shaderdata1;
extern cvar_t	*r_static_shaderdata2;
extern cvar_t	*r_static_shaderdata3;
extern cvar_t	*r_static_shadermultiplier0;
extern cvar_t	*r_static_shadermultiplier1;
extern cvar_t	*r_static_shadermultiplier2;
extern cvar_t	*r_static_shadermultiplier3;

extern cvar_t	*r_numdebuglines;
extern cvar_t	*r_stipplelines;
extern cvar_t	*r_debuglines_depthmask;

extern cvar_t	*r_maxpolys;
extern int		max_polys;
extern cvar_t	*r_maxpolyverts;
extern int		max_polyverts;
extern cvar_t* r_maxtermarks;
extern int		max_termarks;

extern cvar_t* r_skyportal;
extern cvar_t* r_skyportal_origin;
extern cvar_t* r_farplane;
extern cvar_t* r_farplane_bias;
extern cvar_t* r_farplane_color;
extern cvar_t* r_farplane_nocull;
extern cvar_t* r_farplane_nofog;
extern cvar_t* r_skybox_farplane;
extern cvar_t* r_farclip;

// Lighting

extern cvar_t* r_lightcoronasize;
extern cvar_t *r_entlight_scale;
extern cvar_t *r_entlight_errbound;
extern cvar_t *r_entlight_cubelevel;
extern cvar_t *r_entlight_cubefraction;
extern cvar_t *r_entlight_maxcalc;
extern cvar_t *r_light_lines;
extern cvar_t *r_light_sun_line;
extern cvar_t *r_light_int_scale;
extern cvar_t *r_light_nolight;
extern cvar_t *r_light_showgrid;

// LOD

extern cvar_t* r_staticlod;
extern cvar_t* r_lodscale;
extern cvar_t* r_lodcap;
extern cvar_t* r_lodviewmodelcap;

extern cvar_t* r_uselod;
extern cvar_t* lod_LOD;
extern cvar_t* lod_minLOD;
extern cvar_t* lod_maxLOD;
extern cvar_t* lod_LOD_slider;
extern cvar_t* lod_curve_0_val;
extern cvar_t* lod_curve_1_val;
extern cvar_t* lod_curve_2_val;
extern cvar_t* lod_curve_3_val;
extern cvar_t* lod_curve_4_val;
extern cvar_t* lod_edit_0;
extern cvar_t* lod_edit_1;
extern cvar_t* lod_edit_2;
extern cvar_t* lod_edit_3;
extern cvar_t* lod_edit_4;
extern cvar_t* lod_curve_0_slider;
extern cvar_t* lod_curve_1_slider;
extern cvar_t* lod_curve_2_slider;
extern cvar_t* lod_curve_3_slider;
extern cvar_t* lod_curve_4_slider;
extern cvar_t* lod_pitch_val;
extern cvar_t* lod_zee_val;
extern cvar_t* lod_mesh;
extern cvar_t* lod_meshname;
extern cvar_t* lod_tikiname;
extern cvar_t* lod_metric;
extern cvar_t* lod_tris;
extern cvar_t* lod_position;
extern cvar_t* lod_save;
extern cvar_t* lod_tool;

// UTILS

extern cvar_t* r_developer;
extern cvar_t* r_fps;
extern cvar_t* r_showstaticbboxes;
extern cvar_t* r_showcull;
extern cvar_t* r_showlod;
extern cvar_t* r_showstaticlod;
extern cvar_t* r_showportal;

//=========================

extern cvar_t *r_vaoCache;
extern cvar_t *r_staticModelVao; // Added in OPM
extern cvar_t *r_floraWind;      // Added in OPM
extern cvar_t *r_floraShade;     // Added in OPM
extern cvar_t *r_floraThrough;   // Added in OPM
extern cvar_t *r_floraLod;       // Added in OPM
extern cvar_t *r_floraSeat;      // Added in OPM
extern cvar_t *r_floraShadowLod; // Added in OPM
extern cvar_t *r_gpuTimerSync;
extern cvar_t *r_gpuTimers;
extern cvar_t *r_frameHitchMsec;
extern cvar_t *r_tessOrphan;
extern cvar_t *r_tessStream;
extern cvar_t *r_skinArena;
extern cvar_t *r_occlusionCull;

//====================================================================

static ID_INLINE qboolean ShaderRequiresCPUDeforms(const shader_t * shader)
{
	if(shader->numDeforms)
	{
		const deformStage_t *ds = &shader->deforms[0];

		if (shader->numDeforms > 1)
			return qtrue;

		switch (ds->deformation)
		{
			case DEFORM_WAVE:
			case DEFORM_BULGE:
				// need CPU deforms at high level-times to avoid floating point percision loss
				return ( backEnd.refdef.floatTime != (float)backEnd.refdef.floatTime );

			default:
				return qtrue;
		}
	}

	return qfalse;
}

//====================================================================

void R_SwapBuffers( int );

void R_RenderView( viewParms_t *parms );
void R_RenderDlightCubemaps(const refdef_t *fd);

// Added in OPM: the realtime lights (tr_rtlight.c)
enum {
	RT_STAGE_NONE,      // a stage the lights leave alone
	RT_STAGE_LIGHTING,  // the stage's texture is the lighting (a lightmap): the lights add to it
	RT_STAGE_LIGHTING2, // its second texture is (a lightmap by nextBundle)
	RT_STAGE_LIT,       // lit by its colour, worked out at run time (sphere or grid lighting)
	RT_STAGE_LIT_BAKED, // lit by its colour, baked into the map (static models, vertex lit world)
	RT_STAGE_PARTICLE,  // translucent dust or smoke: as RT_STAGE_LIT_BAKED, lit at its corners from every side
	RT_STAGE_PARTICLE_LIT // the same, as RT_STAGE_LIT
};

// Added in OPM: in the view water and puddles mirror (VPF_WATERREFLECT) the
// eye's up is the world's down: a billboard built on the view's axes stood
// on its head in the world, and so came out the right way up in the mirror
// (a fire in a puddle). Turned half round, it still faces the eye, and the
// mirror turns it over.
#define R_VIEW_UPSIDE_DOWN() ((backEnd.viewParms.flags & VPF_WATERREFLECT) != 0)

qboolean R_RtActive(void);
int      R_RtBakedTile(void);
void     R_RtFreeBakedLamps(void);
qboolean R_RtLitLive(void);
qboolean R_RtLinear(void);
extern cvar_t *r_linearExposure;
extern cvar_t *r_linearLighting;
extern cvar_t *r_linearParticleBlend;
qboolean RB_ParticleCopyView(void);
qboolean R_RtTakesDlights(void);
void R_RtRegister(void);
void R_RtLoadWorld(void);
void R_RtFreeWorld(void);
void R_RtRenderShadows(const refdef_t *fd);
void R_RtStandingChanged(const vec3_t mins, const vec3_t maxs);
void R_RtSetUniforms(shaderProgram_t *sp, int stage, image_t *lightmap, qboolean lightmapped);
uint64_t R_RtViewMask(void);
qboolean R_RtSplitBatch(uint64_t surfMask);
uint64_t R_RtSphereMask(const vec3_t centre, float radius, uint64_t candidates);
uint64_t R_RtBoxMask(const vec3_t mins, const vec3_t maxs, uint64_t candidates);
uint64_t R_RtPlaneMask(const cplane_t *plane, uint64_t candidates, uint64_t *back);
int  R_RtStageKind(const shader_t *shader, const shaderStage_t *pStage, qboolean lightall);
qboolean R_RtVertexParticles(void);
qboolean R_RtParticlesLive(void);
qboolean R_RtParticleLive(const shader_t *shader);
qboolean R_RtIsFoliage(const shader_t *shader);
qboolean R_RtVertexSky(void);
qboolean R_RtProbesLive(void);
#define RT_POLY_BATCH 96 // how far apart the polygons of a batch the probes light may be
qboolean R_RtIsCharacter(const refEntity_t *ent);
int R_RtCharacterCapsules(refEntity_t *ent, vec4_t *out, int max);
void R_RtAddTestEntity(void);
void R_RtTestCommands(qboolean add);
void R_RtBindTextures(void);
void R_SsrSetUniforms(shaderProgram_t *sp);
void R_RtSetVolumeUniforms(shaderProgram_t *sp);
void R_RtFreeSkyLightmaps(void);
void R_RenderPshadowMaps(const refdef_t *fd);
void R_RenderSunShadowMaps(const refdef_t *fd, int level);
qboolean R_SunCasterCulled(const vec3_t centre, float radius); // Added in OPM
void R_RenderCubemapSide( int cubemapIndex, int cubemapSide, qboolean subscene );

void R_AddMD3Surfaces( trRefEntity_t *e );
void R_AddNullModelSurfaces( trRefEntity_t *e );
void R_AddBeamSurfaces( trRefEntity_t *e );
void R_AddRailSurfaces( trRefEntity_t *e, qboolean isUnderwater );
void R_AddLightningBoltSurfaces( trRefEntity_t *e );

void R_AddPolygonSurfaces( void );

void R_DecomposeSort( unsigned sort, int *entityNum, shader_t **shader, 
					 int *fogNum, int *dlightMap, int *pshadowMap, qboolean *bStaticModel );

void R_AddDrawSurf( surfaceType_t *surface, shader_t *shader, 
				   int fogIndex, int dlightMap, int pshadowMap, int cubemap );

void R_CalcTexDirs(vec3_t sdir, vec3_t tdir, const vec3_t v1, const vec3_t v2,
				   const vec3_t v3, const vec2_t w1, const vec2_t w2, const vec2_t w3);
vec_t R_CalcTangentSpace(vec3_t tangent, vec3_t bitangent, const vec3_t normal, const vec3_t sdir, const vec3_t tdir);
void RB_CalcTangentsForRange( int baseVertex, int numVerts, int baseIndex, int numIndexes );
qboolean R_CalcTangentVectors(srfVert_t * dv[3]);

#define	CULL_IN		0		// completely unclipped
#define	CULL_CLIP	1		// clipped by one or more planes
#define	CULL_OUT	2		// completely outside the clipping planes
void R_LocalNormalToWorld (const vec3_t local, vec3_t world);
void R_LocalPointToWorld (const vec3_t local, vec3_t world);
int R_CullBox (vec3_t bounds[2]);
int R_CullLocalBox (vec3_t bounds[2]);
int R_CullPointAndRadiusEx( const vec3_t origin, float radius, const cplane_t* frustum, int numPlanes );
int R_CullPointAndRadius( const vec3_t origin, float radius );
int R_CullLocalPointAndRadius( const vec3_t origin, float radius );

void R_SetupProjection(viewParms_t *dest, float zProj, float zFar, qboolean computeFrustum);
void R_SetupProjectionZ(viewParms_t *dest);
void R_SetupProjectionOrtho(viewParms_t *dest, vec3_t viewBounds[2]);
void R_SortDrawSurfs(drawSurf_t *drawSurfs, int numDrawSurfs, drawSurf_t *spriteSurfs, int numSpriteSurfs);
void R_RotateForEntity( const trRefEntity_t *ent, const viewParms_t *viewParms, orientationr_t *ori );

/*
** GL wrapper/helper functions
*/
void	GL_BindToTMU( image_t *image, int tmu );
void	GL_SetDefaultState (void);
void	GL_TextureMode( const char *string );
void	GL_CheckErrs( char *file, int line );
#define GL_CheckErrors(...) GL_CheckErrs(__FILE__, __LINE__)
void	GL_State( unsigned long stateVector );
void    GL_SetProjectionMatrix(mat4_t matrix);
void    GL_SetModelviewMatrix(mat4_t matrix);
void	GL_Cull( int cullType );

#define GLS_SRCBLEND_ZERO						0x00000001
#define GLS_SRCBLEND_ONE						0x00000002
#define GLS_SRCBLEND_DST_COLOR					0x00000003
#define GLS_SRCBLEND_ONE_MINUS_DST_COLOR		0x00000004
#define GLS_SRCBLEND_SRC_ALPHA					0x00000005
#define GLS_SRCBLEND_ONE_MINUS_SRC_ALPHA		0x00000006
#define GLS_SRCBLEND_DST_ALPHA					0x00000007
#define GLS_SRCBLEND_ONE_MINUS_DST_ALPHA		0x00000008
#define GLS_SRCBLEND_ALPHA_SATURATE				0x00000009
#define		GLS_SRCBLEND_BITS					0x0000000f

#define GLS_DSTBLEND_ZERO						0x00000010
#define GLS_DSTBLEND_ONE						0x00000020
#define GLS_DSTBLEND_SRC_COLOR					0x00000030
#define GLS_DSTBLEND_ONE_MINUS_SRC_COLOR		0x00000040
#define GLS_DSTBLEND_SRC_ALPHA					0x00000050
#define GLS_DSTBLEND_ONE_MINUS_SRC_ALPHA		0x00000060
#define GLS_DSTBLEND_DST_ALPHA					0x00000070
#define GLS_DSTBLEND_ONE_MINUS_DST_ALPHA		0x00000080
#define		GLS_DSTBLEND_BITS					0x000000f0

#define GLS_DEPTHMASK_TRUE						0x00000100

#define GLS_POLYMODE_LINE						0x00001000

#define GLS_DEPTHTEST_DISABLE					0x00010000
#define GLS_DEPTHFUNC_EQUAL						0x00020000
#define GLS_DEPTHFUNC_GREATER                   0x00040000
#define GLS_DEPTHFUNC_BITS                      0x00060000

#define GLS_ATEST_GT_0							0x10000000
#define GLS_ATEST_LT_80							0x20000000
#define GLS_ATEST_GE_80							0x40000000
#define		GLS_ATEST_BITS						0x70000000

#define GLS_DEFAULT			GLS_DEPTHMASK_TRUE

void	RE_StretchRaw (int x, int y, int w, int h, int cols, int rows, const byte *data, int client, qboolean dirty);
void	RE_UploadCinematic (int w, int h, int cols, int rows, const byte *data, int client, qboolean dirty);

void		RE_BeginFrame( stereoFrame_t stereoFrame );
void		RE_BeginRegistration( glconfig_t *glconfig );
void		RE_LoadWorldMap( const char *mapname );
void		RE_SetWorldVisData( const byte *vis );
qhandle_t	RE_RegisterModel( const char *name );
qhandle_t	RE_RegisterSkin( const char *name );
void		RE_Shutdown( qboolean destroyWindow );

qboolean	R_GetEntityToken( char *buffer, int size );

model_t		*R_AllocModel( void );

void    	R_Init( void );
void		R_UpdateSubImage( image_t *image, byte *pic, int x, int y, int width, int height, GLenum picFormat );

void		R_SetColorMappings( void );
void		R_GammaCorrect( byte *buffer, int bufSize );

void	R_ImageList_f( void );
void	R_SkinList_f( void );
// https://zerowing.idsoftware.com/bugzilla/show_bug.cgi?id=516
const void *RB_TakeScreenshotCmd( const void *data );
void RB_TakeDeferredScreenshot( void );
void	R_ScreenShot_f( void );

void	R_InitFogTable( void );
float	R_FogFactor( float s, float t );
void	R_InitImages( void );
void	R_DeleteTextures( void );
int		R_SumOfUsedImages( void );
void	R_InitSkins( void );
skin_t	*R_GetSkinByHandle( qhandle_t hSkin );

int R_ComputeLOD( trRefEntity_t *ent );

const void *RB_TakeVideoFrameCmd( const void *data );

//
// tr_shader.c
//
shader_t	*R_FindShader( const char *name, int lightmapIndex, qboolean mipRawImage );
shader_t	*R_FindShaderEx( const char *name, int lightmapIndex, qboolean mipRawImage, int realLightmapIndex );
shader_t	*R_GetShaderByHandle( qhandle_t hShader );
shader_t	*R_GetShaderByState( int index, long *cycleTime );
shader_t *R_FindShaderByName( const char *name );
void		R_InitShaders( void );
void		R_RefreshShaderLightmaps( void );
qboolean	R_PurgeMapShaders( void );
void		R_ShaderList_f( void );
void    R_RemapShader(const char *oldShader, const char *newShader, const char *timeOffset);

//
// OPENMOHAA-specific stuff
//=========================

#define GLS_MULTITEXTURE						0x00004000
#define GLS_MULTITEXTURE_ENV					0x00008000
#define GLS_FOG									0x00080000

#define GLS_FOG_ENABLED							0x00100000
#define GLS_FOG_BLACK							0x00200000
#define GLS_FOG_WHITE							0x00400000
#define GLS_FOG_COLOR							(GLS_FOG_BLACK | GLS_FOG_WHITE)
#define GLS_FOG_BITS							(GLS_FOG_WHITE|GLS_FOG_BLACK|GLS_FOG_ENABLED)
#define GLS_COLOR_NOMASK						0x00800000

void R_RotateForStaticModel(cStaticModelUnpacked_t* SM, const viewParms_t* viewParms, orientationr_t* ori);
void R_RotateForViewer(void);
void R_SetupFrustum (viewParms_t *dest, float xmin, float xmax, float ymax, float zProj, float zFar, float stereoSep);
int R_DistanceCullLocalPointAndRadius(float fDist, const vec3_t pt, float radius);
int R_DistanceCullPointAndRadius(float fDist, const vec3_t pt, float radius);
qboolean R_ImageExists(const char* name);
void R_FreeImage(image_t *image);
int R_SunShadowFarSize(void);
void R_MarkImagesPermanent( void );
void R_FreeUnusedImages( void );
int R_CountTextureMemory();
qboolean R_LoadRawImage(const char *name, byte **pic, int *width, int *height);
void R_FreeRawImage(byte *pic);

//
// tr_bsp.c
//
void		RE_PrintBSPFileSizes(void);
int			RE_MapVersion(void);
void        R_ClearWorld(void);

//
// tr_cmds.c
//
void R_SavePerformanceCounters(void);

//
// tr_main.c
//

void R_AddSpriteSurfaces();
qboolean SurfIsOffscreen2(const srfBspSurface_t* surface, shader_t* shader, int entityNum);

//
// tr_shader.c
//
qhandle_t		RE_RefreshShaderNoMip(const char* name);
//=========================


/*
====================================================================

IMPLEMENTATION SPECIFIC FUNCTIONS

====================================================================
*/

void		GLimp_InitExtraExtensions( void );
// Added in OPM: whether the shaders are built with the bounce of the realtime lights (r_rtBounce at their build)
qboolean R_RtBounceCompiled(void);
// Added in OPM: glGetTexImage, to read a texture back (the realtime lights' colours of what they bounce off)
extern void (APIENTRY *qglGetTexImageOPM)(GLenum target, GLint level, GLenum format, GLenum type, void *pixels);

/*
====================================================================

TESSELATOR/SHADER DECLARATIONS

====================================================================
*/

typedef struct stageVars
{
	color4ub_t	colors[SHADER_MAX_VERTEXES];
	vec2_t		texcoords[NUM_TEXTURE_BUNDLES][SHADER_MAX_VERTEXES];
} stageVars_t;

typedef struct shaderCommands_s 
{
	glIndex_t	indexes[SHADER_MAX_INDEXES] Q_ALIGN(16);
	vec4_t		xyz[SHADER_MAX_VERTEXES] Q_ALIGN(16);
	int16_t		normal[SHADER_MAX_VERTEXES][4] Q_ALIGN(16);
	int16_t		tangent[SHADER_MAX_VERTEXES][4] Q_ALIGN(16);
	vec2_t		texCoords[SHADER_MAX_VERTEXES] Q_ALIGN(16);
	vec2_t		lightCoords[SHADER_MAX_VERTEXES] Q_ALIGN(16);
	uint16_t	color[SHADER_MAX_VERTEXES][4] Q_ALIGN(16);
	int16_t		lightdir[SHADER_MAX_VERTEXES][4] Q_ALIGN(16);
	//int			vertexDlightBits[SHADER_MAX_VERTEXES] Q_ALIGN(16);

	void *attribPointers[ATTR_INDEX_COUNT];
	vao_t       *vao;
	qboolean    useInternalVao;
	qboolean    useCacheVao;

	stageVars_t	svars Q_ALIGN(16);

	//color4ub_t	constantColor255[SHADER_MAX_VERTEXES] Q_ALIGN(16);

	shader_t	*shader;
	double		shaderTime;
	int			fogNum;
	int         cubemapIndex;

	int			dlightBits;	// or together of all vertexDlightBits
	int         pshadowBits;
	uint64_t    rtMask;     // Added in OPM: or together of its surfaces' (drawSurf_t)

	// Added in OPM: the tess buffers as a ring (r_tessStream). Where the batch
	// last written to it starts, which its draws take as their base.
	qboolean    stream;
	vao_t      *streamVao;  // the VAO those are in: tess.vao, or the posed copies' (RB_SkinArenaDraw)
	int         streamBaseVertex;
	int         streamFirstIndex;

	// Added in OPM: a posed skeletal surface that is the whole batch, which
	// the frame keeps a copy of on the card (RB_SkinArenaStore); deferred, its
	// vertexes were not copied into tess, which RB_SkinMaterialize does if
	// the batch cannot be drawn from the copy after all (RB_SkelMesh)
	struct {
		qboolean valid;
		qboolean deferred;
		qboolean tangents;    // the copy has them
		qboolean cacheTangents;
		int      frame;       // the frame the copy is of (RB_SkinArenaFrame)
		int      numVertexes;
		int      numIndexes;
		int      arenaBase;
		int      arenaFirstIndex;
		int      cacheFirst;  // where the CPU skin cache has it
	} skin;

	// Added in OPM: the batch is ground cover cells drawn from where they
	// are kept on the card (RB_SurfaceGroundCover); tess holds none of them,
	// only their counts, and the vertex program sways them (time, draw
	// distance, wind)
	qboolean    groundCover;
	// Added in OPM: the batch is patches of the smooth terrain, on the card (tr_terrain_mesh.c)
	qboolean    terrainMesh;
	qboolean    terrain;    // Added in OPM: a terrain patch is in the batch (lamp shadows draw its one side)
	vec4_t      groundCoverParams;

	// Added in OPM: the batch is a tree's or a bush's surface, drawn from
	// the card (RB_StaticMeshVao), which the vertex program sways: time, its
	// height (negative: leaves, which flutter), wind, where it blows to
	qboolean    flora;
	vec4_t      floraParams;
	vec4_t      floraBlast; // which way a blast throws it and how far (of its height), how hard it shakes
	vec4_t      floraCrown; // its crown's middle, and how dark its heart is (r_floraShade)
	vec4_t      floraRadii; // how far its crown reaches each way

	// Added in OPM: the batch is polygons (marks, decals): the realtime
	// bounce lights them from the probes where they are (R_RtSetUniforms)
	qboolean    polys;

	// Added in OPM: the batch is a skeletal surface the vertex program poses
	// from the frame's bones (tr_skelgpu.c); tess holds its indexes alone
	struct {
		qboolean active;
		void    *mesh;         // the surface on the card
		vec4_t   params;       // first bone, scale, lighting (0 none, 1 one colour, 2 lights), lights
		vec4_t   ambient;      // 0 to 255
		vec4_t   lights[SKEL_GPU_MAX_LIGHTS * 3];
		int      numDents;     // R_GoreDentsGpu
		vec4_t   dents[SKEL_GPU_MAX_DENTS * 2];
		int      numMorphs;    // the face's morph targets' weights, 0 for none
		vec4_t   morphs[SKEL_GPU_MAX_MORPHS / 4];
		int      numBones;     // the model's, from params[0]
	} skelGpu;

	int			firstIndex;
	int			numIndexes;
	int			numVertexes;

	// info extracted from current shader
	int			numPasses;
	void		(*currentStageIteratorFunc)( void );
	shaderStage_t	**xstages;

	//
	// OPENMOHAA-specific stuff
	//

    qboolean no_global_fog;
} shaderCommands_t;

extern	shaderCommands_t	tess;

void RB_BeginSurface(shader_t *shader, int fogNum, int cubemapIndex );
void RB_EndSurface(void);
void RB_CheckOverflow( int verts, int indexes );
void RB_CheckVao( struct vao_s *vao );
#define RB_CHECKOVERFLOW(v,i) if (tess.numVertexes + (v) >= SHADER_MAX_VERTEXES || tess.numIndexes + (i) >= SHADER_MAX_INDEXES ) {RB_CheckOverflow(v,i);}

void R_DrawElements( int numIndexes, int firstIndex );
void RB_StageIteratorGeneric( void );
void RB_StageIteratorSky( void );
void RB_StageIteratorVertexLitTexture( void );
void RB_StageIteratorLightmappedMultitexture( void );

void RB_AddQuadStamp( vec3_t origin, vec3_t left, vec3_t up, float color[4] );
void RB_AddQuadStampExt( vec3_t origin, vec3_t left, vec3_t up, float color[4], float s1, float t1, float s2, float t2 );
void RB_InstantQuad( vec4_t quadVerts[4] );
//void RB_InstantQuad2(vec4_t quadVerts[4], vec2_t texCoords[4], vec4_t color, shaderProgram_t *sp, vec2_t invTexRes);
void RB_InstantQuad2(vec4_t quadVerts[4], vec2_t texCoords[4]);

void RB_ShowImages( void );
void RB_SetupFog( void );


/*
============================================================

WORLD MAP

============================================================
*/

void R_AddBrushModelSurfaces(trRefEntity_t* e);
void R_AddWorldSurfaces(void);
qboolean R_inPVS( const vec3_t p1, const vec3_t p2 );
mnode_t* R_PointInLeaf(const vec3_t p);


/*
============================================================

FLARES

============================================================
*/

void R_ClearFlares( void );

void RB_AddFlare( void *surface, int fogNum, vec3_t point, vec3_t color, vec3_t normal );
void RB_AddDlightFlares( void );
void RB_RenderFlares (void);

/*
============================================================

LIGHTS

============================================================
*/

void R_DlightBmodel( bmodel_t *bmodel );
void R_SetupEntityLighting( const trRefdef_t *refdef, trRefEntity_t *ent );
void R_TransformDlights( int count, dlight_t *dl, orientationr_t *ori );
int R_LightForPoint( vec3_t point, vec3_t ambientLight, vec3_t directedLight, vec3_t lightDir );
int R_LightDirForPoint( vec3_t point, vec3_t lightDir, vec3_t normal, world_t *world );
void R_LightDirSummed( const vec3_t point, world_t *world, vec3_t summedDir ); // Added in OPM
int R_CubemapForPoint( vec3_t point );
void R_PlaceEnvProbes( const lump_t *entityLump );
int R_ViewCubemapForPoint( const vec3_t point );
void R_ReflectionInfo_f( void );

/*
============================================================

SHADOWS

============================================================
*/

void RB_ShadowTessEnd( void );
void RB_ShadowFinish( void );
void RB_ProjectionShadowDeform( void );

/*
============================================================

SKIES

============================================================
*/

void R_BuildCloudData( shaderCommands_t *shader );
void R_InitSkyTexCoords( float cloudLayerHeight );
void R_DrawSkyBox( shaderCommands_t *shader );
void RB_DrawSun( float scale, shader_t *shader );
void RB_ClipSkyPolygons( shaderCommands_t *shader );

/*
============================================================

CURVE TESSELATION

============================================================
*/

#define PATCH_STITCHING

void R_SubdividePatchToGrid( srfBspSurface_t *grid, int width, int height,
								srfVert_t points[MAX_PATCH_SIZE*MAX_PATCH_SIZE] );
void R_GridInsertColumn( srfBspSurface_t *grid, int column, int row, vec3_t point, float loderror );
void R_GridInsertRow( srfBspSurface_t *grid, int row, int column, vec3_t point, float loderror );

/*
============================================================

MARKERS, POLYGON PROJECTION ON WORLD POLYGONS

============================================================
*/

int R_MarkFragments(int numPoints, const vec3_t *points, const vec3_t projection,
				   int maxPoints, vec3_t pointBuffer, int maxFragments, markFragment_t *fragmentBuffer, float fRadiusSquared);

int R_MarkFragmentsForInlineModel(clipHandle_t bmodel, const vec3_t vAngles, const vec3_t vOrigin, int numPoints,
	const vec3_t* points, const vec3_t projection, int maxPoints, vec3_t pointBuffer,
	int maxFragments, markFragment_t* fragmentBuffer, float fRadiusSquared);


/*
============================================================

VERTEX BUFFER OBJECTS

============================================================
*/

void R_VaoPackTangent(int16_t *out, vec4_t v);
void R_VaoPackNormal(int16_t *out, vec3_t v);
void R_VaoPackColor(uint16_t *out, vec4_t c);
void R_VaoUnpackTangent(vec4_t v, int16_t *pack);
void R_VaoUnpackNormal(vec3_t v, int16_t *pack);

vao_t          *R_CreateVao(const char *name, byte *vertexes, int vertexesSize, byte *indexes, int indexesSize, vaoUsage_t usage);
vao_t          *R_CreateVao2(const char *name, int numVertexes, srfVert_t *verts, int numIndexes, glIndex_t *inIndexes);

void            R_BindVao(vao_t *vao);
void            R_BindNullVao(void);

void Vao_SetVertexPointers(vao_t *vao);

void            R_InitVaos(void);
void            R_ShutdownVaos(void);
void            R_VaoList_f(void);

void            RB_UpdateTessVao(unsigned int attribBits);

// Added in OPM: models hidden behind what the depth prepass drew (tr_backend.c)
qboolean R_OcclusionCulled(int entityNum, const vec3_t mins, const vec3_t maxs);
void     RB_OcclusionTests(void);
void     R_OcclusionShutdown(void);

// Added in OPM: posed skeletal surfaces kept on the card for the frame (tr_vbo.c)
int      RB_SkinArenaFrame(void);
qboolean RB_SkinArenaStore(int baseVertex, int numVertexes, int baseIndex, int numIndexes, qboolean tangents, int *arenaBase, int *arenaFirstIndex);
void     RB_SkinArenaAddTangents(int arenaBase, int baseVertex, int numVertexes);
qboolean RB_SkinArenaDraw(unsigned int attribBits);
void     RB_SkinArenaFrameEnd(void);
void     RB_SkinMaterialize(void);
void     R_SkelPosesClear(void); // Added in OPM: the poses kept from frame to frame (R_SkelPoseId)

void VaoCache_Commit(void);
void VaoCache_DrawElements(int numIndexes, int firstIndex);
void VaoCache_Init(void);
void VaoCache_BindVao(void);
void VaoCache_CheckAdd(qboolean *endSurface, qboolean *recycleVertexBuffer, qboolean *recycleIndexBuffer, int numVerts, int numIndexes);
void VaoCache_RecycleVertexBuffer(void);
void VaoCache_RecycleIndexBuffer(void);
void VaoCache_InitQueue(void);
void VaoCache_AddSurface(srfVert_t *verts, int numVerts, glIndex_t *indexes, int numIndexes);

/*
============================================================

GLSL

============================================================
*/

void GLSL_InitGPUShaders(void);
void GLSL_ShutdownGPUShaders(void);
void GLSL_VertexAttribPointers(uint32_t attribBits);
shaderProgram_t *GLSL_GetLightallShader(int index);
void GLSL_BindProgram(shaderProgram_t * program);

void GLSL_SetUniformInt(shaderProgram_t *program, int uniformNum, GLint value);
void GLSL_SetUniformFloat(shaderProgram_t *program, int uniformNum, GLfloat value);
void GLSL_SetUniformFloat5(shaderProgram_t *program, int uniformNum, const vec5_t v);
void GLSL_SetUniformVec2(shaderProgram_t *program, int uniformNum, const vec2_t v);
void GLSL_SetUniformVec3(shaderProgram_t *program, int uniformNum, const vec3_t v);
void GLSL_SetUniformVec4(shaderProgram_t *program, int uniformNum, const vec4_t v);
void GLSL_SetUniformMat4(shaderProgram_t *program, int uniformNum, const mat4_t matrix);
void GLSL_SetUniformMat4BoneMatrix(shaderProgram_t *program, int uniformNum, /*const*/ mat4_t *matrix, int numMatricies);
void GLSL_SetUniformRtLights(shaderProgram_t *program, int uniformNum, const vec4_t *v, int count, int generation);
void GLSL_SetUniformRtList(shaderProgram_t *program, int uniformNum, const vec4_t *v, int count);
void GLSL_SetUniformRtSky(shaderProgram_t *program, int uniformNum, const vec4_t *v, int generation);
void GLSL_SetUniformSkelLights(shaderProgram_t *program, int uniformNum, const vec4_t *v, int vec4s);
void GLSL_SetUniformSkelDents(shaderProgram_t *program, int uniformNum, const vec4_t *v, int vec4s);
void GLSL_SetUniformSkelMorphs(shaderProgram_t *program, int uniformNum, const vec4_t *v, int vec4s);
void GLSL_SetUniformWaterSpots(shaderProgram_t *program, int uniformNum, const vec4_t *v, int vec4s);

shaderProgram_t *GLSL_GetGenericShaderProgram(int stage);
shaderProgram_t *GLSL_GetGenericSlimShader(const shaderProgram_t *generic);

/*
============================================================

SCENE GENERATION

============================================================
*/

void R_InitNextFrame( void );

void RE_ClearScene( void );
void RE_AddRefEntityToScene( const refEntity_t *ent );
void RE_AddPolyToScene( qhandle_t hShader , int numVerts, const polyVert_t *verts, int num );
void RE_AddLightToScene( const vec3_t org, float intensity, float r, float g, float b );
void RE_AddAdditiveLightToScene( const vec3_t org, float intensity, float r, float g, float b );
void RE_BeginScene( const refdef_t *fd );
void RE_RenderScene( const refdef_t *fd );
void RE_EndScene(void);
void RE_AddRefEntityToScene2(const refEntity_t* ent, int parentEntityNumber);

/*
=============================================================

UNCOMPRESSING BONES

=============================================================
*/

#define MC_BITS_X (16)
#define MC_BITS_Y (16)
#define MC_BITS_Z (16)
#define MC_BITS_VECT (16)

#define MC_SCALE_X (1.0f/64)
#define MC_SCALE_Y (1.0f/64)
#define MC_SCALE_Z (1.0f/64)

void MC_UnCompress(float mat[3][4],const unsigned char * comp);

/*
=============================================================

ANIMATED MODELS

=============================================================
*/

void R_MDRAddAnimSurfaces( trRefEntity_t *ent );
void RB_MDRSurfaceAnim( mdrSurface_t *surface );
qboolean R_LoadIQM (model_t *mod, void *buffer, int filesize, const char *name );
void R_AddIQMSurfaces( trRefEntity_t *ent );
void RB_IQMSurfaceAnim( surfaceType_t *surface );
void RB_IQMSurfaceAnimVao( srfVaoIQModel_t *surface );
int R_IQMLerpTag( orientation_t *tag, iqmData_t *data,
                  int startFrame, int endFrame,
                  float frac, const char *tagName );

//
// OPENMOHAA-specific stuff
//=========================

/*
=============================================================

DRAWING

=============================================================
*/

void Draw_SetColor(const vec4_t rgba);
void Draw_StretchPic(float x, float y, float w, float h, float s1, float t1, float s2, float t2, qhandle_t hShader);
void Draw_StretchPic2(float x, float y, float w, float h, float s1, float t1, float s2, float t2, float sx, float sy, qhandle_t hShader);
void Draw_TilePic(float x, float y, float w, float h, qhandle_t hShader);
void Draw_TilePicOffset(float x, float y, float w, float h, qhandle_t hShader, int offsetX, int offsetY);
void Draw_TrianglePic(const vec2_t vPoints[3], const vec2_t vTexCoords[3], qhandle_t hShader);
void DrawBox(float x, float y, float w, float h);
void AddBox(float x, float y, float w, float h);
void Set2DWindow(int x, int y, int w, int h, float left, float right, float bottom, float top, float n, float f);
void Set2DInitialShaderTime(float startTime);
void RE_Scissor(int x, int y, int width, int height);
void DrawLineLoop(const vec2_t* points, int count, int stipple_factor, int stipple_mask);
void RE_StretchRaw2(int x, int y, int w, int h, int cols, int rows, int components, const byte* data);

/*
=============================================================

FONT

=============================================================
*/
void R_ShutdownFont();
fontheader_t* R_LoadFont(const char* name);
void R_LoadFontShader(fontheader_sgl_t* font);
void R_DrawString(fontheader_t* font, const char* text, float x, float y, int maxlen, const float *pvVirtualScreen);
void R_DrawFloatingString(fontheader_t* font, const char* text, const vec3_t org, const vec4_t color, float scale, int maxlen);
float R_GetFontHeight(const fontheader_t* font);
float R_GetFontStringWidth(const fontheader_t* font, const char* s);

/*
=============================================================

GHOST

=============================================================
*/

void R_UpdateGhostTextures();
void R_SetGhostImage(const char* name, image_t* image);
void LoadGHOST(const char* name, byte** pic, int* width, int* height);

/*
============================================================

LIGHTS

============================================================
*/

void R_GetLightingForDecal(vec3_t vLight, const vec3_t vFacing, const vec3_t vOrigin);
void R_GetLightingForSmoke(vec3_t vLight, const vec3_t vOrigin);
void R_GetLightingGridValue(world_t* world, const vec3_t vPos, vec3_t vAmbientLight, vec3_t vDirectedLight);
void RB_SetupEntityGridLighting();
void RB_SetupStaticModelGridLighting(trRefdef_t* refdef, cStaticModelUnpacked_t* ent, const vec3_t lightOrigin);

void RB_Light_Real(unsigned char* colors);
void RB_Sphere_BuildDLights();
void RB_Sphere_SetupEntity();
void RB_Grid_SetupEntity();
void RB_Grid_SetupStaticModel();
void RB_Light_Fullbright(unsigned char* colors);
void R_Sphere_InitLights();
int R_GatherLightSources(const vec3_t vPos, vec3_t* pvLightPos, vec3_t* pvLightIntensity, int iMaxLights);

extern suninfo_t s_sun;

/*
=============================================================

MARKS

=============================================================
*/
void R_LevelMarksLoad(const char* szBSPName);
void R_LevelMarksInit();
void R_LevelMarksFree();
void R_UpdateLevelMarksSystem();
void R_AddPermanentMarkFragmentSurfaces(void** pFirstMarkFragment, int iNumMarkFragment);

/*
============================================================

SCENE

============================================================
*/

void RE_AddRefSpriteToScene(const refEntity_t* ent);
void RE_AddTerrainMarkToScene(int iTerrainIndex, qhandle_t hShader, int numVerts, const polyVert_t* verts, int renderfx);
refEntity_t* RE_GetRenderEntity(int entityNumber);
qboolean RE_AddPolyToScene2(qhandle_t hShader, int numVerts, const polyVert_t* verts, int renderfx);
void RE_AddLightToScene2(const vec3_t org, float intensity, float r, float g, float b, int type);

/*
============================================================

SHADE CALC

============================================================
*/

void RB_CalcLightGridColor(unsigned char* colors);

/*
=============================================================

SKY PORTALS

=============================================================
*/
void R_Sky_Init();
void R_Sky_Reset();
void R_Sky_AddSurf(msurface_t* surf);
void R_Sky_Render();

/*
=============================================================

SPRITE

=============================================================
*/
sprite_t* SPR_RegisterSprite(const char* name);
void RB_DrawSprite(const refSprite_t* spr);


/*
=============================================================

SUN FLARE

=============================================================
*/
void R_InitLensFlare();
void R_DrawLensFlares();
void RB_SunDepthProbe(void); // Added in OPM: how much of the sun the drawn scene hides (leaves too)
float R_SunShown(void);      // and how much of it shows, eased (tr_postprocess.c)

/*
=============================================================

SWIPE

=============================================================
*/
void RB_DrawSwipeSurface(surfaceType_t* pswipe);
void RE_SwipeBegin(float thistime, float life, qhandle_t shader);
void RE_SwipeEnd();
void R_AddSwipeSurfaces();

/*
=============================================================

TERRAIN

=============================================================
*/

extern terraTri_t* g_pTris;
extern terrainVert_t* g_pVert;

void R_MarkTerrainPatch(cTerraPatchUnpacked_t* pPatch);
void R_AddTerrainSurfaces();
void R_AddTerrainMarkSurfaces();
void R_InitTerrain();
void R_ShutdownTerrain();
void R_TerrainFree();
void R_TerrainPrepareFrame();
qboolean R_TerrainHeightForPoly(cTerraPatchUnpacked_t* pPatch, polyVert_t* pVerts, int nVerts);

/*
=============================================================
GROUND COVER (tr_groundcover.c)
=============================================================
*/
void R_GroundCoverRegisterCvars(void);
// tr_image.c: an image file's pixels, without making a texture of it
void R_LoadImage(const char *name, byte **pic, int *width, int *height, GLenum *picFormat, int *numMips);
qboolean R_ImageFileSize( const char *name, int *width, int *height );
void R_LoadImageUncompressed(const char *name, byte **pic, int *width, int *height, GLenum *picFormat);
void R_LightScaleTexture(byte *in, int inwidth, int inheight, qboolean only_gamma);
void R_GroundCoverLoadWorld(const byte *fileBase, dheader_t *header);

// tr_hedges.c: leaves along the maps' hedge walls (Added in OPM)
void R_HedgesRegisterCvars(void);
int  R_HedgesFind(const byte *fileBase, dheader_t *header, int room);
void R_HedgesTake(cStaticModelUnpacked_t *out);

// tr_terrain_mesh.c: the terrain as a smooth, fine mesh (Added in OPM)
void     R_TerrainMeshBuild(void);
void     R_TerrainMeshFree(void);
qboolean R_TerrainMeshActive(void);
void     R_TerrainMeshMark(const cTerraPatchUnpacked_t *patch);
void     R_TerrainMeshAddSurfaces(void);
qboolean R_TerrainMeshHeight(int patch, float x, float y, float *z);
void     RB_SurfaceTerrainMesh(void *surface);
void     RB_TerrainMeshBindVao(void);
void     RB_TerrainMeshDrawElements(void);
shader_t *R_TerrainBlendShader(shader_t *base);
shader_t *R_TerrainLayShader(shader_t *base);

// tr_wires.c: the maps' overhead wires, as wires (Added in OPM)
void R_WiresRegisterCvars(void);
void R_WiresLoadSurface(const char *shaderName, const dsurface_t *ds, const drawVert_t *verts, const int *indexes, msurface_t *surf);
void RB_SurfaceWires(void *surface);
shader_t *R_WiresShader(void); // tr_shader.c
// tr_groundcover.c: the wind the grass has at a place: where to, how hard, and the gust there (0 to 1 and over)
void R_WindAt(const vec3_t at, float time, vec2_t dir, float *strength, float *gust);
void R_GroundCoverFree(void);
void R_AddGroundCoverSurfaces(void);
void R_GroundCoverInfo_f(void);
void RB_SurfaceGroundCover(void *surface);
void RB_SurfaceGroundCoverVerts(int numVerts, srfVert_t *verts, int numIndexes, glIndex_t *indexes);
void RB_GroundCoverBindVao(void);
void RB_GroundCoverPushers(vec4_t out[8]);
void RB_GroundCoverDrawElements(void);

// Added in OPM: what grows on which ground (the cells of groundcover_cover.tga,
// and the grounds the BSP names by surfaceparm). A map's mix is in its
// atmosphere file (`cover`, tr_atmos.c).
typedef enum {
	GC_KIND_GRASS,
	GC_KIND_GRASS2,
	GC_KIND_WEEDS,
	GC_KIND_FLOWERS,
	GC_KIND_DEAD,
	GC_KIND_SCRUB,
	GC_KIND_REEDS,
	GC_KIND_DRY,
	GC_NUM_KINDS
} gcKind_t;

typedef enum {
	GC_GROUND_GRASS,
	GC_GROUND_SNOW,
	GC_GROUND_GRAVEL,
	GC_GROUND_SAND,
	GC_GROUND_MUD, // mud or dirt: reeds at a water's edge, nothing else
	GC_NUM_GROUNDS
} gcGround_t;

typedef struct {
	qboolean set;                 // the map's file has a cover line for this ground
	float    density;             // of r_groundCoverDensity
	float    share[GC_NUM_KINDS]; // -1: as the renderer has it
} atmosCover_t;

extern const char *gcKindNames[GC_NUM_KINDS];
extern const char *gcGroundNames[GC_NUM_GROUNDS];

/*
=============================================================
WATER (tr_water.c)
=============================================================
*/
extern cvar_t *r_water;
extern cvar_t *r_waterReflect;
extern cvar_t *r_waterRipples;
void R_WaterRegisterCvars(void);
void R_WaterReflectView(drawSurf_t *drawSurfs, int numDrawSurfs);
void R_PlaneForSurface(surfaceType_t *surfType, cplane_t *plane);
void R_WaterLoadWorld(const char *mapName);

// Added in OPM: tr_froxel.c, r_volumetric 2 and the maps' fog banks
extern cvar_t *r_volumetricFog;
extern cvar_t *r_volumetricTemporal;
extern cvar_t *r_volumetricCubic;
void R_FroxelInit(void);

// Added in OPM: the sky's clouds as volumes (tr_skyclouds.c)
void     R_SkyCloudsInit(void);
void     R_SkyCloudsShutdown(void);
void     R_SkyCloudsLoadWorld(void);
void     RB_SkyCloudsSawSky(const shader_t *shader);
void     RB_SkyClouds(void);
qboolean R_SkyCloudsShadows(vec4_t out, vec4_t cut);
float    R_SkyCloudsSunShown(void);

// Added in OPM: simulated explosions drawn as volumes (tr_pyro.c)
void      R_PyroInit(void);
void      R_PyroShutdown(void);
qhandle_t R_RegisterPyroVolume(const char *name, model_t *mod);
void      RB_PyroVolumes(void);

void R_FroxelShutdown(void);
void R_FogLoadWorld(const char *mapName);
// Added in OPM: a map's atmosphere and the picture's grade (tr_atmos.c)
extern cvar_t *r_grade;
void R_AtmosInit(void);
void R_AtmosShutdown(void);
void R_AtmosLoadWorld(const char *mapName);
void R_GradeUniforms(vec4_t lift, vec4_t gamma, vec4_t gain, vec4_t misc);
void R_AtmosWind(vec2_t dir, float *strength);
float R_AtmosGusts(void);
const atmosCover_t *R_AtmosCover(int ground);
// Added in OPM: blasts, and what they do to what grows (tr_atmos.c)
int RE_AddBlast(const float *origin, float radius, float strength, float *shaken, int maxShaken);
void R_BlastSway(const vec3_t at, vec4_t out);
int R_BlastPushers(vec4_t *out, int max);
void R_AtmosCloudShadows(vec4_t out, vec4_t cut, int tmu);
#define CLOUD_IMAGE_SIZE 256 // the cloud image's (tr_atmos.c)
const byte *R_AtmosCloudPixels(void);
int R_AtmosSkyLine(float *out, int max);
void R_AtmosNewWorld(void);
qboolean R_AtmosGroundShader(const shader_t *shader);
void R_AtmosGroundVary(const shader_t *shader, vec4_t out, vec4_t out2);
qboolean R_FroxelFogOn(void);
extern cvar_t *r_volumetricSmoke;
qboolean R_FroxelTakesSprite(const refSprite_t *sprite);
qboolean R_FroxelSpriteToo(const refSprite_t *sprite);
qboolean R_FroxelHasWork(void);
void RB_FroxelOpaqueDone(void);
void RB_FroxelBeginView(void);
void R_FroxelSetFog(shaderProgram_t *sp, int stateBits);
void RB_FroxelFogDepth(float depth);
qboolean R_FroxelOn(void);
void GLSL_SetUniformSmoke(shaderProgram_t *program, int uniformNum, const vec4_t *v, int vec4s);
void RB_VolumetricFroxels(FBO_t *dstFbo, ivec4_t dstBox, image_t *depthImage, qboolean mainView);
void R_WaterFinishShader(shader_t *sh, shaderStage_t *firstStage);
qboolean RB_WaterDraw(shaderCommands_t *input);
void RB_BeachDraw(void);
void R_WaterInfo_f(void);
void R_WaterReload_f(void);
void RE_SetWaterBlood(const float *spots, int numSpots, const float *stains, int numStains);
void RE_AddWaterRipples(const float *ripples, int numRipples);
void R_WaterSetWet(shaderProgram_t *sp, const shaderStage_t *pStage);
void R_RainFrame(const refdef_t *fd);
qboolean R_RainMistParams(vec4_t mist, vec4_t cover, float densityScale);
float    R_RainOvercast(void);
float    R_RainSkyAmount(void);
float    R_RainFlash(void);
void R_WaterSetDry(shaderProgram_t *sp);
void RB_WaterSawSky(const shader_t *sh);

// Added in OPM: what is on the lens (tr_lens.c)
extern cvar_t *r_lens;
// Added in OPM: the bloom (tr_postprocess.c)
extern cvar_t *r_bloom;
extern cvar_t *r_bloomThreshold;
extern cvar_t *r_bloomKnee;
extern cvar_t *r_bloomEmissive;
void R_BloomRegisterCvars(void);
void RB_Bloom(FBO_t *fbo, ivec4_t box);
qboolean RB_Sharpen(FBO_t *src, ivec4_t srcBox, FBO_t *dst, ivec4_t dstBox);
extern cvar_t *r_sharpen;
// Added in OPM: SMAA 1x (tr_smaa.c)
extern cvar_t *r_smaa;
qboolean R_SmaaWanted(void);
void R_SmaaCreateImages(int width, int height);
void R_SmaaCreateFbos(void);
qboolean RB_Smaa(FBO_t *src, ivec4_t box, FBO_t *dst);

// Added in OPM: temporal anti-aliasing (tr_taa.c)
extern cvar_t *r_taa;
void R_TaaRegisterCvars(void);
qboolean R_TaaWanted(void);
void R_TaaCreateImages(int width, int height, int format);
void R_TaaCreateFbos(void);
void R_TaaJitter(viewParms_t *parms);
void RB_Taa(FBO_t *src, ivec4_t box);
void RB_TaaOpaqueDone(void);
void RB_TaaLateView(void);
void R_TaaMultiply(const double *a, const double *b, double *out);
qboolean R_TaaInverse(const double *m, double *out);

// Added in OPM: camera motion blur (tr_motionblur.c)
extern cvar_t *r_motionBlur;
void R_MotionBlurRegisterCvars(void);
qboolean R_MotionBlurWanted(void);
void R_MotionBlurCreateImages(int width, int height, int format);
void R_MotionBlurCreateFbos(void);
void RB_MotionBlur(FBO_t *src, ivec4_t box);
void RB_MotionBlurOpaqueDone(drawSurf_t *drawSurfs, int numDrawSurfs);
void RB_MotionBlurDrawTess(void);
#define MB_TILE 16 // pixels a side of r_motionBlur's tiles
void R_LensRegisterCvars(void);
void RE_SetLensSpots(const float *spots, int num);
void RB_LensDraw(FBO_t *fbo, ivec4_t box);

// tr_skelgpu.c (Added in OPM): skeletal models posed by the vertex program
struct skelSurfaceGame_s;
struct skelHeaderGame_s;
void    *RB_SkelGpuUsable(dtiki_t *tiki, struct skelSurfaceGame_s *sf, int mesh, struct skelHeaderGame_s *skelmodel);
void     RB_SkelGpuSubmit(void *mesh);
void     RB_SkelGpuBind(void);
int      R_GoreDentsGpu(const trRefEntity_t *ent, vec4_t *out);
void     R_SkelGpuFree(void);
void     R_SkelGpuInitImage(void);
void     R_SkelGpuRegisterCvars(void);
void     R_SkelGpuInfo_f(void);
void     R_SkelGpuReport(void);
int      RB_StreamIndexes(const glIndex_t *indexes, int numIndexes, GLuint *buffer);
void R_SwapTerraPatch(cTerraPatch_t* pPatch);

void R_TerrainCrater_f(void);

/*
=============================================================

TIKI

=============================================================
*/
struct skelHeaderGame_s;
struct skelAnimFrame_s;

void R_InitStaticModels(void);
void RE_FreeModels(void);
qhandle_t RE_SpawnEffectModel(const char* szModel, vec3_t vPos, vec3_t* axis);
qhandle_t RE_RegisterServerModel(const char* name);
void RE_UnregisterServerModel(qhandle_t hModel);
orientation_t RE_TIKI_Orientation(refEntity_t* model, int tagnum);
qboolean RE_TIKI_IsOnGround(refEntity_t* model, int tagnum, float threshold);
float R_ModelRadius(qhandle_t handle);
void R_ModelBounds(qhandle_t handle, vec3_t mins, vec3_t maxs);
dtiki_t* R_Model_GetHandle(qhandle_t handle);

float R_GetRadius(refEntity_t* model);
void R_GetFrame(refEntity_t* model, struct skelAnimFrame_s* newFrame);
void RE_ForceUpdatePose(refEntity_t* model);
int RE_GetSkinnedMesh(refEntity_t *model, skinnedVert_t *verts, int maxVerts, int *tris, int maxTris, int *numTris);
void RE_SetStaticModelTransform(int index, const vec3_t origin, const vec3_t axis[3]);
qhandle_t RE_DetachWorldSurfaces(const int *surfaces, int numSurfaces);
qhandle_t RE_RegisterShaderVertexLit(const char *name);
void RE_SetFrameNumber(int frameNumber);
void R_UpdatePoseInternal(refEntity_t* model);
void RB_SkelMesh(skelSurfaceGame_t* sf);
void RB_StaticMesh(staticSurface_t* staticSurf);
qboolean RB_ShaderFadesVertexes(const shader_t *shader); // Added in OPM
void RB_Static_BuildDLights();
void R_InfoStaticModels_f(void);
void R_PrintInfoStaticModels();
void R_AddSkelSurfaces(trRefEntity_t* ent);
void R_AddStaticModelSurfaces(void);
void R_CountTikiLodTris(dtiki_t* tiki, float lodpercentage, int* render_tris, int* total_tris);
float R_CalcLod(const vec3_t origin, float radius);
int GetLodCutoff(struct skelHeaderGame_s* skelmodel, float lod_val, int renderfx);
int GetToolLodCutoff(struct skelHeaderGame_s* skelmodel, float lod_val);
void R_InfoWorldTris_f(void);
void R_PrintInfoWorldtris(void);
void R_DebugSkeleton(void);

extern qboolean g_bInfostaticmodels;
extern qboolean g_bInfoworldtris;

/*
=============================================================

UTIL

=============================================================
*/

void RB_StreamBegin(shader_t* shader);
void RB_StreamEnd(void);
void RB_StreamBeginDrawSurf(void);
void RB_StreamEndDrawSurf(void);
static void addTriangle(void);
void RB_Vertex3fv(vec3_t v);
void RB_Vertex3f(vec_t x, vec_t y, vec_t z);
void RB_Vertex2f(vec_t x, vec_t y);
void RB_Color4f(vec_t r, vec_t g, vec_t b, vec_t a);
void RB_Color3f(vec_t r, vec_t g, vec_t b);
void RB_Color3fv(vec3_t col);
void RB_Color4bv(unsigned char* colors);
void RB_Texcoord2f(float s, float t);
void RB_Texcoord2fv(vec2_t st);
void R_DrawDebugNumber(const vec3_t org, float number, float scale, float r, float g, float b, int precision);
void R_DebugRotatedBBox(const vec3_t org, const vec3_t ang, const vec3_t mins, const vec3_t maxs, float r, float g, float b, float alpha);
void R_DebugCircle(const vec3_t org, float radius, float r, float g, float b, float alpha, qboolean horizontal);
void R_DebugLine(const vec3_t start, const vec3_t end, float r, float g, float b, float alpha);
int RE_GetShaderWidth(qhandle_t hShader);
int RE_GetShaderHeight(qhandle_t hShader);
const char* RE_GetShaderName(qhandle_t hShader);
const char* RE_GetModelName(qhandle_t hModel);

/*
============================================================

WORLD MAP

============================================================
*/
void R_GetInlineModelBounds(int iIndex, vec3_t vMins, vec3_t vMaxs);
int R_SphereInLeafs(const vec3_t p, float r, mnode_t** nodes, int nMaxNodes);
mnode_t* R_PointInLeaf(const vec3_t p);
int R_CheckDlightTerrain(cTerraPatchUnpacked_t* surf, int dlightBits);

void R_AddSpriteSurfCmd(drawSurf_t* drawSurfs, int numDrawSurfs);

//=========================

/*
=============================================================
=============================================================
*/
void	R_TransformModelToClip( const vec3_t src, const float *modelMatrix, const float *projectionMatrix,
							vec4_t eye, vec4_t dst );
void	R_TransformClipToWindow( const vec4_t clip, const viewParms_t *view, vec4_t normalized, vec4_t window );

void	RB_DeformTessGeometry( void );

// Resolves MOH:AA's 1234567 "fill this in at draw time" sentinels in a wave,
// pulling the missing parameters from the current entity or, for world and
// static-model surfaces, from the r_static_shaderdata*/r_static_shadermultiplier*
// cvars. Mirrors the GL1 renderer's EvalWaveForm().
void	RB_ResolveWaveForm( const waveForm_t *in, waveForm_t *out );
void	RB_CalcOffsetTexMatrix( const float *offset, float *matrix );
void	RB_CalcTransWaveTexMatrix( const waveForm_t *wf, qboolean onT, float *matrix );
void	RB_CalcParallaxTexMatrix( const float *rate, float *matrix );

void	RB_CalcFogTexCoords( float *dstTexCoords );

void	RB_CalcScaleTexMatrix( const float scale[2], float *matrix );
void	RB_CalcScrollTexMatrix( const float scrollSpeed[2], float *matrix );
void	RB_CalcRotateTexMatrix( float degsPerSecond, float *matrix );
void RB_CalcTurbulentFactors( const waveForm_t *wf, float *amplitude, float *now );
void	RB_CalcTransformTexMatrix( const texModInfo_t *tmi, float *matrix  );
void	RB_CalcStretchTexMatrix( const waveForm_t *wf, float *matrix );

void	RB_CalcModulateColorsByFog( unsigned char *dstColors );
float	RB_CalcWaveAlphaSingle( const waveForm_t *wf );
float	RB_CalcWaveColorSingle( const waveForm_t *wf );

/*
=============================================================

RENDERER BACK END FUNCTIONS

=============================================================
*/

void RB_ExecuteRenderCommands( const void *data );

/*
=============================================================

RENDERER BACK END COMMAND QUEUE

=============================================================
*/

#define	MAX_RENDER_COMMANDS	0x80000

typedef struct {
	byte	cmds[MAX_RENDER_COMMANDS];
	int		used;
} renderCommandList_t;

typedef struct {
	int		commandId;
	float	color[4];
} setColorCommand_t;

typedef struct {
	int		commandId;
	int		buffer;
} drawBufferCommand_t;

typedef struct {
	int		commandId;
	image_t	*image;
	int		width;
	int		height;
	void	*data;
} subImageCommand_t;

typedef struct {
	int		commandId;
} swapBuffersCommand_t;

typedef struct {
	int		commandId;
	int		buffer;
} endFrameCommand_t;

typedef struct {
	int		commandId;
	shader_t	*shader;
	float	x, y;
	float	w, h;
	float	s1, t1;
	float	s2, t2;
} stretchPicCommand_t;

typedef struct {
	int		commandId;
	trRefdef_t	refdef;
	viewParms_t	viewParms;
	drawSurf_t *drawSurfs;
	int		numDrawSurfs;
} drawSurfsCommand_t;

typedef struct {
	int commandId;
	int x;
	int y;
	int width;
	int height;
	char *fileName;
	qboolean jpeg;
	// Added in OPM
	//  Nonzero: written as a TGA resampled to this size, the thumbnail a saved
	//  game carries (saveshot).
	int destWidth;
	int destHeight;
} screenshotCommand_t;

typedef struct {
	int						commandId;
	int						width;
	int						height;
	byte					*captureBuffer;
	byte					*encodeBuffer;
	qboolean			motionJpeg;
} videoFrameCommand_t;

typedef struct
{
	int commandId;

	GLboolean rgba[4];
} colorMaskCommand_t;

typedef struct
{
	int commandId;
} clearDepthCommand_t;

typedef struct {
	int commandId;
	int map;
	int cubeSide;
} capShadowmapCommand_t;

typedef struct {
	int		commandId;
	trRefdef_t	refdef;
	viewParms_t	viewParms;
} postProcessCommand_t;

typedef struct {
	int commandId;
} exportCubemapsCommand_t;

typedef enum {
	RC_END_OF_LIST,
	RC_SET_COLOR,
	RC_STRETCH_PIC,
	RC_DRAW_SURFS,
	RC_DRAW_BUFFER,
	RC_SWAP_BUFFERS,
	RC_SCREENSHOT,
	RC_VIDEOFRAME,
	RC_COLORMASK,
	RC_CLEARDEPTH,
	RC_CAPSHADOWMAP,
	RC_POSTPROCESS,
	RC_EXPORT_CUBEMAPS,

	//
	// OPENMOHAA-specific stuff
	//

	RC_SPRITE_SURFS,
} renderCommand_t;


// these are sort of arbitrary limits.
// the limits apply to the sum of all scenes in a frame --
// the main view, all the 3D icons, etc
// These are GL1's. Q3's 600 / 3000 run out in a long firefight, and once
// they do, bullet holes and blood marks are silently dropped.
// Added in OPM
//  Doubled: the gore system's wounds are drawn as polys (cg_gore.cpp).
#define	MAX_POLYS		8192
#define	MAX_POLYVERTS	32768
#define	MAX_TERMARKS	1024

// all of the information needed by the back end must be
// contained in a backEndData_t
typedef struct {
	drawSurf_t	drawSurfs[MAX_DRAWSURFS];
	dlight_t	dlights[MAX_DLIGHTS];
	trRefEntity_t	entities[MAX_REFENTITIES];
	srfPoly_t	*polys;//[MAX_POLYS];
	polyVert_t	*polyVerts;//[MAX_POLYVERTS];
	pshadow_t pshadows[MAX_CALC_PSHADOWS];
	renderCommandList_t	commands;

	//
	// OPENMOHAA-specific stuff
    //
    drawSurf_t  spriteSurfs[MAX_SPRITESURFS];
	srfMarkFragment_t* terMarks;
    refSprite_t sprites[2048];
    cStaticModelUnpacked_t* staticModels;
    byte* staticModelData;
} backEndData_t;

extern	int		max_polys;
extern	int		max_polyverts;

extern	backEndData_t	*backEndData;	// the second one may not be allocated


void *R_GetCommandBuffer( int bytes );
void RB_ExecuteRenderCommands( const void *data );

void R_IssuePendingRenderCommands( void );

void R_AddDrawSurfCmd( drawSurf_t *drawSurfs, int numDrawSurfs );
void R_AddCapShadowmapCmd( int dlight, int cubeSide );
void R_AddPostProcessCmd (void);

void RE_SetColor( const float *rgba );
void RE_StretchPic ( float x, float y, float w, float h, 
					  float s1, float t1, float s2, float t2, qhandle_t hShader );
void RE_BeginFrame( stereoFrame_t stereoFrame );
void RE_EndFrame( int *frontEndMsec, int *backEndMsec );
void RE_SaveJPG(char * filename, int quality, int image_width, int image_height,
                unsigned char *image_buffer, int padding);
size_t RE_SaveJPGToBuffer(byte *buffer, size_t bufSize, int quality,
		          int image_width, int image_height, byte *image_buffer, int padding);
void RE_TakeVideoFrame( int width, int height,
		byte *captureBuffer, byte *encodeBuffer, qboolean motionJpeg );

void R_ConvertTextureFormat( const byte *in, int width, int height, GLenum format, GLenum type, byte *out );

#ifdef __cplusplus
}
#endif

#endif //TR_LOCAL_H
