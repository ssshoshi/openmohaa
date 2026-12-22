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
// tr_map.c

#include "tr_local.h"
#include "tr_vis.h"

#define JSON_IMPLEMENTATION
#include "../qcommon/json.h"
#undef JSON_IMPLEMENTATION

/*

Loads and prepares a map file for scene rendering.

A single entry point:

void RE_LoadWorldMap( const char *name );

*/

#define _R( id ) ri.UI_LoadResource( "*" #id )

static	world_t		s_worldData;
static	byte		*fileBase;

int			c_subdivisions;
int			c_gridVerts;

//
// OPENMOHAA-specific stuff
//=========================

static int map_length;
static int nummodels;
static int numShaders;
static int numbrushes;
static int numbrushsides;
static int numFogs;
static int numplanes;
static int num_entities;
static int numnodes;
static int numleafs;
static int numleafsurfaces;
static int numDrawVerts;
static int numDrawIndexes;
static int numDrawSurfaces;
static int numLightDefs;
static int numLightBytes;
static int numVisBytes;
static int numSLights;
static int entLightVisSize;
static int g_iGridArraySize;
static int g_iGridDataSize;
static int g_iGridPaletteBytes;
static int g_iGridOffsets;
static int g_nStaticModelData;
static int map_version;
static int g_nStaticModelIndices;
static int g_nStaticModels;
static int g_nTerPatchIndices;
static int g_nTerraPatches;

//=========================

//===============================================================================

static void HSVtoRGB( float h, float s, float v, float rgb[3] )
{
	int i;
	float f;
	float p, q, t;

	h *= 5;

	i = floor( h );
	f = h - i;

	p = v * ( 1 - s );
	q = v * ( 1 - s * f );
	t = v * ( 1 - s * ( 1 - f ) );

	switch ( i )
	{
	case 0:
		rgb[0] = v;
		rgb[1] = t;
		rgb[2] = p;
		break;
	case 1:
		rgb[0] = q;
		rgb[1] = v;
		rgb[2] = p;
		break;
	case 2:
		rgb[0] = p;
		rgb[1] = v;
		rgb[2] = t;
		break;
	case 3:
		rgb[0] = p;
		rgb[1] = q;
		rgb[2] = v;
		break;
	case 4:
		rgb[0] = t;
		rgb[1] = p;
		rgb[2] = v;
		break;
	case 5:
		rgb[0] = v;
		rgb[1] = p;
		rgb[2] = q;
		break;
	}
}

/*
===============
R_ColorShiftLightingBytes

===============
*/
static	void R_ColorShiftLightingBytes( byte in[4], byte out[4] ) {
	int		shift, r, g, b;

	// shift the color data based on overbright range
	shift = r_mapOverBrightBits->integer - tr.overbrightBits;

	// shift the data based on overbright range
	r = in[0] << shift;
	g = in[1] << shift;
	b = in[2] << shift;
	
	// normalize by color instead of saturating to white
	if ( ( r | g | b ) > 255 ) {
		int		max;

		max = r > g ? r : g;
		max = max > b ? max : b;
		r = r * 255 / max;
		g = g * 255 / max;
		b = b * 255 / max;
	}

	out[0] = r;
	out[1] = g;
	out[2] = b;
	out[3] = in[3];
}


/*
===============
R_ColorShiftLightingFloats

===============
*/
static void R_ColorShiftLightingFloats(float in[4], float out[4])
{
	float	r, g, b;
	float   scale = (1 << (r_mapOverBrightBits->integer - tr.overbrightBits)) / 255.0f;

	r = in[0] * scale;
	g = in[1] * scale;
	b = in[2] * scale;

	// normalize by color instead of saturating to white
	if ( r > 1 || g > 1 || b > 1 ) {
		float	max;

		max = r > g ? r : g;
		max = max > b ? max : b;
		r = r / max;
		g = g / max;
		b = b / max;
	}

	out[0] = r;
	out[1] = g;
	out[2] = b;
	out[3] = in[3];
}

// Modified from http://graphicrants.blogspot.jp/2009/04/rgbm-color-encoding.html
void ColorToRGBM(const vec3_t color, unsigned char rgbm[4])
{
	vec3_t          sample;
	float			maxComponent;

	VectorCopy(color, sample);

	maxComponent = MAX(sample[0], sample[1]);
	maxComponent = MAX(maxComponent, sample[2]);
	maxComponent = CLAMP(maxComponent, 1.0f/255.0f, 1.0f);

	rgbm[3] = (unsigned char) ceil(maxComponent * 255.0f);
	maxComponent = 255.0f / rgbm[3];

	VectorScale(sample, maxComponent, sample);

	rgbm[0] = (unsigned char) (sample[0] * 255);
	rgbm[1] = (unsigned char) (sample[1] * 255);
	rgbm[2] = (unsigned char) (sample[2] * 255);
}

void ColorToRGB16(const vec3_t color, uint16_t rgb16[3])
{
	rgb16[0] = color[0] * 65535.0f + 0.5f;
	rgb16[1] = color[1] * 65535.0f + 0.5f;
	rgb16[2] = color[2] * 65535.0f + 0.5f;
}


/*
===============
R_LoadLightmaps

===============
*/
#define	DEFAULT_LIGHTMAP_SIZE	128
static	void R_LoadLightmaps( lump_t *l, lump_t *surfs ) {
	imgFlags_t  imgFlags = IMGFLAG_NOLIGHTSCALE | IMGFLAG_NO_COMPRESSION | IMGFLAG_CLAMPTOEDGE;
	byte		*buf, *buf_p;
	dsurface_t  *surf;
	int			len;
	byte		*image;
	int			i, j, numLightmaps, textureInternalFormat = 0;
	int			numLightmapsPerPage = 16;
	float maxIntensity = 0;

	tr.numLightmaps = 0;

	len = l->filelen;
	if ( !len ) {
		return;
	}
	buf = fileBase + l->fileofs;

	// we are about to upload textures
	R_IssuePendingRenderCommands();

	tr.lightmapSize = DEFAULT_LIGHTMAP_SIZE;
	numLightmaps = len / (tr.lightmapSize * tr.lightmapSize * 3);

	// check for deluxe mapping
	if (numLightmaps <= 1)
	{
		tr.worldDeluxeMapping = qfalse;
	}
	else
	{
		tr.worldDeluxeMapping = qtrue;
		for( i = 0, surf = (dsurface_t *)(fileBase + surfs->fileofs);
			i < surfs->filelen / sizeof(dsurface_t); i++, surf++ ) {
			int lightmapNum = LittleLong( surf->lightmapNum );

			if ( lightmapNum >= 0 && (lightmapNum & 1) != 0 ) {
				tr.worldDeluxeMapping = qfalse;
				break;
			}
		}
	}

	image = ri.Malloc(tr.lightmapSize * tr.lightmapSize * 4 * 2);

	if (tr.worldDeluxeMapping)
		numLightmaps >>= 1;

	// Use fat lightmaps of an appropriate size.
	if (r_mergeLightmaps->integer)
	{
		int maxLightmapsPerAxis = glConfig.maxTextureSize / tr.lightmapSize;
		int lightmapCols = 4, lightmapRows = 4;

		// Increase width at first, then height.
		while (lightmapCols * lightmapRows < numLightmaps && lightmapCols != maxLightmapsPerAxis)
			lightmapCols <<= 1;

		while (lightmapCols * lightmapRows < numLightmaps && lightmapRows != maxLightmapsPerAxis)
			lightmapRows <<= 1;

		tr.fatLightmapCols  = lightmapCols;
		tr.fatLightmapRows  = lightmapRows;
		numLightmapsPerPage = lightmapCols * lightmapRows;

		tr.numLightmaps = (numLightmaps + (numLightmapsPerPage - 1)) / numLightmapsPerPage;
	}
	else
	{
		tr.numLightmaps = numLightmaps;
	}

	tr.lightmaps = ri.Hunk_Alloc( tr.numLightmaps * sizeof(image_t *), h_low );

	if (tr.worldDeluxeMapping)
		tr.deluxemaps = ri.Hunk_Alloc( tr.numLightmaps * sizeof(image_t *), h_low );

	textureInternalFormat = GL_RGBA8;
	if (r_hdr->integer && !qglesMajorVersion)
	{
		// Check for the first hdr lightmap, if it exists, use GL_RGBA16 for textures.
		char filename[MAX_QPATH];

		Com_sprintf(filename, sizeof(filename), "maps/%s/lm_0000.hdr", s_worldData.baseName);
		if (ri.FS_FileExists(filename))
			textureInternalFormat = GL_RGBA16;
	}

	if (r_mergeLightmaps->integer)
	{
		int width  = tr.fatLightmapCols * tr.lightmapSize;
		int height = tr.fatLightmapRows * tr.lightmapSize;

		for (i = 0; i < tr.numLightmaps; i++)
		{
			tr.lightmaps[i] = R_CreateImage(va("_fatlightmap%d", i), NULL, width, height, IMGTYPE_COLORALPHA, imgFlags, textureInternalFormat);

			if (tr.worldDeluxeMapping)
				tr.deluxemaps[i] = R_CreateImage(va("_fatdeluxemap%d", i), NULL, width, height, IMGTYPE_DELUXE, imgFlags, 0);
		}
	}

	for(i = 0; i < numLightmaps; i++)
	{
		int xoff = 0, yoff = 0;
		int lightmapnum = i;
		// expand the 24 bit on-disk to 32 bit

		if (r_mergeLightmaps->integer)
		{
			int lightmaponpage = i % numLightmapsPerPage;
			xoff = (lightmaponpage % tr.fatLightmapCols) * tr.lightmapSize;
			yoff = (lightmaponpage / tr.fatLightmapCols) * tr.lightmapSize;

			lightmapnum /= numLightmapsPerPage;
		}

		// if (tr.worldLightmapping)
		{
			char filename[MAX_QPATH];
			byte *hdrLightmap = NULL;
			int size = 0;

			// look for hdr lightmaps
			if (textureInternalFormat == GL_RGBA16)
			{
				Com_sprintf( filename, sizeof( filename ), "maps/%s/lm_%04d.hdr", s_worldData.baseName, i * (tr.worldDeluxeMapping ? 2 : 1) );
				//ri.Printf(PRINT_ALL, "looking for %s\n", filename);

				size = ri.FS_ReadFile(filename, (void **)&hdrLightmap);
			}

			if (hdrLightmap)
			{
				byte *p = hdrLightmap, *end = hdrLightmap + size;
				//ri.Printf(PRINT_ALL, "found!\n");
				
				/* FIXME: don't just skip over this header and actually parse it */
				while (p < end && !(*p == '\n' && *(p+1) == '\n'))
					p++;

				p += 2;
				
				while (p < end && !(*p == '\n'))
					p++;

				p++;

				if (p >= end)
					ri.Error(ERR_DROP, "Bad header for %s!", filename);

				buf_p = p;

#if 0 // HDRFILE_RGBE
				if ((int)(end - hdrLightmap) != tr.lightmapSize * tr.lightmapSize * 4)
					ri.Error(ERR_DROP, "Bad size for %s (%i)!", filename, size);
#else // HDRFILE_FLOAT
				if ((int)(end - hdrLightmap) != tr.lightmapSize * tr.lightmapSize * 12)
					ri.Error(ERR_DROP, "Bad size for %s (%i)!", filename, size);
#endif
			}
			else
			{
				int imgOffset = tr.worldDeluxeMapping ? i * 2 : i;
				buf_p = buf + imgOffset * tr.lightmapSize * tr.lightmapSize * 3;
			}

			for ( j = 0 ; j < tr.lightmapSize * tr.lightmapSize; j++ ) 
			{
				if (hdrLightmap)
				{
					vec4_t color;

#if 0 // HDRFILE_RGBE
					float exponent = exp2(buf_p[j*4+3] - 128);

					color[0] = buf_p[j*4+0] * exponent;
					color[1] = buf_p[j*4+1] * exponent;
					color[2] = buf_p[j*4+2] * exponent;
#else // HDRFILE_FLOAT
					memcpy(color, &buf_p[j*12], 12);

					color[0] = LittleFloat(color[0]);
					color[1] = LittleFloat(color[1]);
					color[2] = LittleFloat(color[2]);
#endif
					color[3] = 1.0f;

					R_ColorShiftLightingFloats(color, color);

					ColorToRGB16(color, (uint16_t *)(&image[j * 8]));
					((uint16_t *)(&image[j * 8]))[3] = 65535;
				}
				else if (textureInternalFormat == GL_RGBA16)
				{
					vec4_t color;

					//hack: convert LDR lightmap to HDR one
					color[0] = MAX(buf_p[j*3+0], 0.499f);
					color[1] = MAX(buf_p[j*3+1], 0.499f);
					color[2] = MAX(buf_p[j*3+2], 0.499f);

					// if under an arbitrary value (say 12) grey it out
					// this prevents weird splotches in dimly lit areas
					if (color[0] + color[1] + color[2] < 12.0f)
					{
						float avg = (color[0] + color[1] + color[2]) * 0.3333f;
						color[0] = avg;
						color[1] = avg;
						color[2] = avg;
					}
					color[3] = 1.0f;

					R_ColorShiftLightingFloats(color, color);

					ColorToRGB16(color, (uint16_t *)(&image[j * 8]));
					((uint16_t *)(&image[j * 8]))[3] = 65535;
				}
				else
				{
					if ( r_lightmap->integer == 2 )
					{	// color code by intensity as development tool	(FIXME: check range)
						float r = buf_p[j*3+0];
						float g = buf_p[j*3+1];
						float b = buf_p[j*3+2];
						float intensity;
						float out[3] = {0.0, 0.0, 0.0};

						intensity = 0.33f * r + 0.685f * g + 0.063f * b;

						if ( intensity > 255 )
							intensity = 1.0f;
						else
							intensity /= 255.0f;

						if ( intensity > maxIntensity )
							maxIntensity = intensity;

						HSVtoRGB( intensity, 1.00, 0.50, out );

						image[j*4+0] = out[0] * 255;
						image[j*4+1] = out[1] * 255;
						image[j*4+2] = out[2] * 255;
						image[j*4+3] = 255;
					}
					else
					{
						R_ColorShiftLightingBytes( &buf_p[j*3], &image[j*4] );
						image[j*4+3] = 255;
					}
				}
			}

			if (r_mergeLightmaps->integer)
				R_UpdateSubImage(tr.lightmaps[lightmapnum], image, xoff, yoff, tr.lightmapSize, tr.lightmapSize, textureInternalFormat);
			else
				tr.lightmaps[i] = R_CreateImage(va("*lightmap%d", i), image, tr.lightmapSize, tr.lightmapSize, IMGTYPE_COLORALPHA, imgFlags, textureInternalFormat );

			if (hdrLightmap)
				ri.FS_FreeFile(hdrLightmap);
		}

		if (tr.worldDeluxeMapping)
		{
			buf_p = buf + (i * 2 + 1) * tr.lightmapSize * tr.lightmapSize * 3;

			for ( j = 0 ; j < tr.lightmapSize * tr.lightmapSize; j++ ) {
				image[j*4+0] = buf_p[j*3+0];
				image[j*4+1] = buf_p[j*3+1];
				image[j*4+2] = buf_p[j*3+2];

				// make 0,0,0 into 127,127,127
				if ((image[j*4+0] == 0) && (image[j*4+1] == 0) && (image[j*4+2] == 0))
				{
					image[j*4+0] =
					image[j*4+1] =
					image[j*4+2] = 127;
				}

				image[j*4+3] = 255;
			}

			if (r_mergeLightmaps->integer)
				R_UpdateSubImage(tr.deluxemaps[lightmapnum], image, xoff, yoff, tr.lightmapSize, tr.lightmapSize, GL_RGBA8 );
			else
				tr.deluxemaps[i] = R_CreateImage(va("*deluxemap%d", i), image, tr.lightmapSize, tr.lightmapSize, IMGTYPE_DELUXE, imgFlags, 0 );
		}
	}

	if ( r_lightmap->integer == 2 )	{
		ri.Printf( PRINT_ALL, "Brightest lightmap value: %d\n", ( int ) ( maxIntensity * 255 ) );
	}

	ri.Free(image);

	//
	// OPENMOHAA-specific stuff
	//=========================
	// Shaders cached from a previous map still point at its lightmaps
	R_RefreshShaderLightmaps();
	//=========================
}

/*
=================
R_FreeWorldImages

Frees the images the previous map created for itself. The renderer is not
restarted between maps, so without this every map change leaks its lightmaps
and cubemaps, both the textures and their image slots. This is GL1's
R_FreeUnusedImages, narrowed to the images that are known to be per map,
since GL2 keeps its shaders across maps and so can't tell unused images apart
by registration sequence the way GL1 does.
=================
*/
static void R_FreeWorldImages( void )
{
	int i;

	R_IssuePendingRenderCommands();

	// Added in OPM: the sky each of their texels sees, and the lamps' light on them
	R_RtFreeSkyLightmaps();
	R_RtFreeBakedLamps();

	// Added in OPM: the sun's brushes (R_LoadSunProxy)
	if ( tr.world && tr.world->sunProxyVao ) {
		qglDeleteBuffers( 1, &tr.world->sunProxyVbo );
		qglDeleteVertexArrays( 1, &tr.world->sunProxyVao );
		tr.world->sunProxyVao = tr.world->sunProxyVbo = 0;
		tr.world->sunProxyVerts = 0;
	}

	if ( tr.lightmaps ) {
		for ( i = 0; i < tr.numLightmaps; i++ ) {
			R_FreeImage( tr.lightmaps[i] );
		}
		ri.Free( tr.lightmaps );
		tr.lightmaps = NULL;
	}

	if ( tr.deluxemaps ) {
		for ( i = 0; i < tr.numLightmaps; i++ ) {
			R_FreeImage( tr.deluxemaps[i] );
		}
		ri.Free( tr.deluxemaps );
		tr.deluxemaps = NULL;
	}

	tr.numLightmaps = 0;

	// point the cached shaders away from the freed lightmaps
	R_RefreshShaderLightmaps();

	if ( tr.cubemaps ) {
		for ( i = 0; i < tr.numCubemaps; i++ ) {
			R_FreeImage( tr.cubemaps[i].image );
		}
		ri.Free( tr.cubemaps );
		tr.cubemaps = NULL;
	}

	// also stops a map without cubemaps from using the previous map's
	tr.numCubemaps = 0;
}


// If FatPackU() or FatPackV() changes, update FixFatLightmapTexCoords()
static float FatPackU(float input, int lightmapnum)
{
	if (lightmapnum < 0)
		return input;

	if (tr.worldDeluxeMapping)
		lightmapnum >>= 1;

	if (tr.fatLightmapCols > 0)
	{
		lightmapnum %= (tr.fatLightmapCols * tr.fatLightmapRows);
		return (input + (lightmapnum % tr.fatLightmapCols)) / (float)(tr.fatLightmapCols);
	}

	return input;
}

static float FatPackV(float input, int lightmapnum)
{
	if (lightmapnum < 0)
		return input;

	if (tr.worldDeluxeMapping)
		lightmapnum >>= 1;

	if (tr.fatLightmapCols > 0)
	{
		lightmapnum %= (tr.fatLightmapCols * tr.fatLightmapRows);
		return (input + (lightmapnum / tr.fatLightmapCols)) / (float)(tr.fatLightmapRows);
	}

	return input;
}


static int FatLightmap(int lightmapnum)
{
	if (lightmapnum < 0)
		return lightmapnum;

	if (tr.worldDeluxeMapping)
		lightmapnum >>= 1;

	if (tr.fatLightmapCols > 0)
		return lightmapnum / (tr.fatLightmapCols * tr.fatLightmapRows);
	
	return lightmapnum;
}

/*
=================
RE_SetWorldVisData

This is called by the clipmodel subsystem so we can share the 1.8 megs of
space in big maps...
=================
*/
void		RE_SetWorldVisData( const byte *vis ) {
	tr.externalVisData = vis;
}


/*
=================
R_LoadVisibility
=================
*/
static	void R_LoadVisibility( lump_t *l ) {
	int		len;
	byte	*buf;

	len = l->filelen;
	if ( !len ) {
		return;
	}
	buf = fileBase + l->fileofs;

	s_worldData.numClusters = LittleLong( ((int *)buf)[0] );
	s_worldData.clusterBytes = LittleLong( ((int *)buf)[1] );

	// CM_Load should have given us the vis data to share, so
	// we don't need to allocate another copy
	if ( tr.externalVisData ) {
		s_worldData.vis = tr.externalVisData;
	} else {
		byte	*dest;

		dest = ri.Hunk_Alloc( len - 8, h_low );
		Com_Memcpy( dest, buf + 8, len - 8 );
		s_worldData.vis = dest;
	}
}

//===============================================================================


/*
===============
ShaderForShaderNum
===============
*/
static shader_t *ShaderForShaderNum( int shaderNum, int lightmapNum ) {
	shader_t	*shader;
	dshader_t	*dsh;

	int _shaderNum = LittleLong( shaderNum );
	if ( _shaderNum < 0 || _shaderNum >= s_worldData.numShaders ) {
		ri.Error( ERR_DROP, "ShaderForShaderNum: bad num %i", _shaderNum );
	}
	dsh = &s_worldData.shaders[ _shaderNum ];

	if ( r_vertexLight->integer || glConfig.hardwareType == GLHW_PERMEDIA2 ) {
		lightmapNum = LIGHTMAP_BY_VERTEX;
	}

	if ( r_fullbright->integer ) {
		lightmapNum = LIGHTMAP_WHITEIMAGE;
	}

	shader = R_FindShaderEx( dsh->shader, FatLightmap( lightmapNum ), qtrue, lightmapNum );

	// if the shader had errors, just use default shader
	if ( shader->defaultShader ) {
		return tr.defaultShader;
	}

	return shader;
}

void LoadDrawVertToSrfVert(srfVert_t *s, drawVert_t *d, int realLightmapNum, float hdrVertColors[3], vec3_t *bounds)
{
	vec4_t v;

	s->xyz[0] = LittleFloat(d->xyz[0]);
	s->xyz[1] = LittleFloat(d->xyz[1]);
	s->xyz[2] = LittleFloat(d->xyz[2]);

	if (bounds)
		AddPointToBounds(s->xyz, bounds[0], bounds[1]);

	s->st[0] = LittleFloat(d->st[0]);
	s->st[1] = LittleFloat(d->st[1]);

	if (realLightmapNum >= 0)
	{
		s->lightmap[0] = FatPackU(LittleFloat(d->lightmap[0]), realLightmapNum);
		s->lightmap[1] = FatPackV(LittleFloat(d->lightmap[1]), realLightmapNum);
	}
	else
	{
		s->lightmap[0] = LittleFloat(d->lightmap[0]);
		s->lightmap[1] = LittleFloat(d->lightmap[1]);
	}

	v[0] = LittleFloat(d->normal[0]);
	v[1] = LittleFloat(d->normal[1]);
	v[2] = LittleFloat(d->normal[2]);

	R_VaoPackNormal(s->normal, v);

	if (hdrVertColors)
	{
		v[0] = hdrVertColors[0];
		v[1] = hdrVertColors[1];
		v[2] = hdrVertColors[2];
	}
	else
	{
		//hack: convert LDR vertex colors to HDR
		if (r_hdr->integer)
		{
			v[0] = MAX(d->color[0], 0.499f);
			v[1] = MAX(d->color[1], 0.499f);
			v[2] = MAX(d->color[2], 0.499f);
		}
		else
		{
			v[0] = d->color[0];
			v[1] = d->color[1];
			v[2] = d->color[2];
		}

	}
	v[3] = d->color[3] / 255.0f;

	R_ColorShiftLightingFloats(v, v);
	R_VaoPackColor(s->color, v);
}


/*
===============
ParseFace
===============
*/
static void ParseFace( dsurface_t *ds, drawVert_t *verts, float *hdrVertColors, msurface_t *surf, int *indexes  ) {
	int			i, j;
	srfBspSurface_t	*cv;
	glIndex_t  *tri;
	int			numVerts, numIndexes, badTriangles;
	int realLightmapNum;
	static surfaceType_t	skipData = SF_SKIP;

	realLightmapNum = LittleLong( ds->lightmapNum );

	// get fog volume
	surf->fogIndex = LittleLong( ds->fogNum ) + 1;

	// get shader value
	surf->shader = ShaderForShaderNum( ds->shaderNum, realLightmapNum );
	if ( r_singleShader->integer && !surf->shader->isSky ) {
		surf->shader = tr.defaultShader;
	}

	//
	// OPENMOHAA-specific stuff
	//=========================
	// Unlike q3map, MOH:AA's compiler keeps planar faces for nodraw shaders,
	// e.g. the alphashadow brushes that only exist to bake tree shadows into
	// the lightmaps. The GL1 renderer skips them here, so must this one or they
	// draw as opaque alpha-tested blobs. The compiled flags are checked too
	// because a nodraw shader with no stages falls back to the default shader
	// here, which doesn't carry the flag.
	if ( ( surf->shader->surfaceFlags
		| s_worldData.shaders[ LittleLong( ds->shaderNum ) ].surfaceFlags ) & SURF_NODRAW ) {
		surf->data = &skipData;
		return;
	}
	//=========================

	numVerts = LittleLong(ds->numVerts);
	if (numVerts > MAX_FACE_POINTS) {
		ri.Printf( PRINT_WARNING, "WARNING: MAX_FACE_POINTS exceeded: %i\n", numVerts);
		numVerts = MAX_FACE_POINTS;
		surf->shader = tr.defaultShader;
	}

	numIndexes = LittleLong(ds->numIndexes);

	//cv = ri.Hunk_Alloc(sizeof(*cv), h_low);
	cv = (void *)surf->data;
	cv->surfaceType = SF_FACE;

	cv->numIndexes = numIndexes;
	cv->indexes = ri.Hunk_Alloc(numIndexes * sizeof(cv->indexes[0]), h_low);

	cv->numVerts = numVerts;
	cv->verts = ri.Hunk_Alloc(numVerts * sizeof(cv->verts[0]), h_low);

	// copy vertexes
	surf->cullinfo.type = CULLINFO_PLANE | CULLINFO_BOX;
	ClearBounds(surf->cullinfo.bounds[0], surf->cullinfo.bounds[1]);
	verts += LittleLong(ds->firstVert);
	for(i = 0; i < numVerts; i++)
		LoadDrawVertToSrfVert(&cv->verts[i], &verts[i], realLightmapNum, hdrVertColors ? hdrVertColors + (ds->firstVert + i) * 3 : NULL, surf->cullinfo.bounds);

	// copy triangles
	badTriangles = 0;
	indexes += LittleLong(ds->firstIndex);
	for(i = 0, tri = cv->indexes; i < numIndexes; i += 3, tri += 3)
	{
		for(j = 0; j < 3; j++)
		{
			tri[j] = LittleLong(indexes[i + j]);

			if(tri[j] >= numVerts)
			{
				ri.Error(ERR_DROP, "Bad index in face surface");
			}
		}

		if ((tri[0] == tri[1]) || (tri[1] == tri[2]) || (tri[0] == tri[2]))
		{
			tri -= 3;
			badTriangles++;
		}
	}

	if (badTriangles)
	{
		ri.Printf(PRINT_WARNING, "Face has bad triangles, originally shader %s %d tris %d verts, now %d tris\n", surf->shader->name, numIndexes / 3, numVerts, numIndexes / 3 - badTriangles);
		cv->numIndexes -= badTriangles * 3;
	}

	// take the plane information from the lightmap vector
	for ( i = 0 ; i < 3 ; i++ ) {
		cv->cullPlane.normal[i] = LittleFloat( ds->lightmapVecs[2][i] );
	}
	cv->cullPlane.dist = DotProduct( cv->verts[0].xyz, cv->cullPlane.normal );
	SetPlaneSignbits( &cv->cullPlane );
	cv->cullPlane.type = PlaneTypeForNormal( cv->cullPlane.normal );
	surf->cullinfo.plane = cv->cullPlane;

	surf->data = (surfaceType_t *)cv;

	// Calculate tangent spaces
	{
		srfVert_t      *dv[3];

		for(i = 0, tri = cv->indexes; i < numIndexes; i += 3, tri += 3)
		{
			dv[0] = &cv->verts[tri[0]];
			dv[1] = &cv->verts[tri[1]];
			dv[2] = &cv->verts[tri[2]];

			R_CalcTangentVectors(dv);
		}
	}
}


/*
===============
ParseMesh
===============
*/
static void ParseMesh ( dsurface_t *ds, drawVert_t *verts, float *hdrVertColors, msurface_t *surf ) {
	srfBspSurface_t	*grid = (srfBspSurface_t *)surf->data;
	int				i;
	int				width, height, numPoints;
	srfVert_t points[MAX_PATCH_SIZE*MAX_PATCH_SIZE];
	vec3_t			bounds[2];
	vec3_t			tmpVec;
	static surfaceType_t	skipData = SF_SKIP;
	int realLightmapNum;

	realLightmapNum = LittleLong( ds->lightmapNum );

	// get fog volume
	surf->fogIndex = LittleLong( ds->fogNum ) + 1;

	// get shader value
	surf->shader = ShaderForShaderNum( ds->shaderNum, realLightmapNum );
	if ( r_singleShader->integer && !surf->shader->isSky ) {
		surf->shader = tr.defaultShader;
	}

	// we may have a nodraw surface, because they might still need to
	// be around for movement clipping
	if ( s_worldData.shaders[ LittleLong( ds->shaderNum ) ].surfaceFlags & SURF_NODRAW ) {
		surf->data = &skipData;
		return;
	}

	width = LittleLong( ds->patchWidth );
	height = LittleLong( ds->patchHeight );

	if(width < 0 || width > MAX_PATCH_SIZE || height < 0 || height > MAX_PATCH_SIZE)
		ri.Error(ERR_DROP, "ParseMesh: bad size");

	verts += LittleLong( ds->firstVert );
	numPoints = width * height;
	for(i = 0; i < numPoints; i++)
		LoadDrawVertToSrfVert(&points[i], &verts[i], realLightmapNum, hdrVertColors ? hdrVertColors + (ds->firstVert + i) * 3 : NULL, NULL);

	// pre-tesseleate
	R_SubdividePatchToGrid( grid, width, height, points );

	// copy the level of detail origin, which is the center
	// of the group of all curves that must subdivide the same
	// to avoid cracking
	for ( i = 0 ; i < 3 ; i++ ) {
		bounds[0][i] = LittleFloat( ds->lightmapVecs[0][i] );
		bounds[1][i] = LittleFloat( ds->lightmapVecs[1][i] );
	}
	VectorAdd( bounds[0], bounds[1], bounds[1] );
	VectorScale( bounds[1], 0.5f, grid->lodOrigin );
	VectorSubtract( bounds[0], grid->lodOrigin, tmpVec );
	grid->lodRadius = VectorLength( tmpVec );

	surf->cullinfo.type = CULLINFO_BOX | CULLINFO_SPHERE;
	VectorCopy(grid->cullBounds[0], surf->cullinfo.bounds[0]);
	VectorCopy(grid->cullBounds[1], surf->cullinfo.bounds[1]);
	VectorCopy(grid->cullOrigin, surf->cullinfo.localOrigin);
	surf->cullinfo.radius = grid->cullRadius;
}

/*
===============
ParseTriSurf
===============
*/
static void ParseTriSurf( dsurface_t *ds, drawVert_t *verts, float *hdrVertColors, msurface_t *surf, int *indexes ) {
	srfBspSurface_t *cv;
	glIndex_t  *tri;
	int             i, j;
	int             numVerts, numIndexes, badTriangles;

	// get fog volume
	surf->fogIndex = LittleLong( ds->fogNum ) + 1;

	// get shader
	surf->shader = ShaderForShaderNum( ds->shaderNum, LIGHTMAP_BY_VERTEX );
	if ( r_singleShader->integer && !surf->shader->isSky ) {
		surf->shader = tr.defaultShader;
	}

	numVerts = LittleLong(ds->numVerts);
	numIndexes = LittleLong(ds->numIndexes);

	//cv = ri.Hunk_Alloc(sizeof(*cv), h_low);
	cv = (void *)surf->data;
	cv->surfaceType = SF_TRIANGLES;

	cv->numIndexes = numIndexes;
	cv->indexes = ri.Hunk_Alloc(numIndexes * sizeof(cv->indexes[0]), h_low);

	cv->numVerts = numVerts;
	cv->verts = ri.Hunk_Alloc(numVerts * sizeof(cv->verts[0]), h_low);

	surf->data = (surfaceType_t *) cv;

	// copy vertexes
	surf->cullinfo.type = CULLINFO_BOX;
	ClearBounds(surf->cullinfo.bounds[0], surf->cullinfo.bounds[1]);
	verts += LittleLong(ds->firstVert);
	for(i = 0; i < numVerts; i++)
		LoadDrawVertToSrfVert(&cv->verts[i], &verts[i], -1, hdrVertColors ? hdrVertColors + (ds->firstVert + i) * 3 : NULL, surf->cullinfo.bounds);

	// copy triangles
	badTriangles = 0;
	indexes += LittleLong(ds->firstIndex);
	for(i = 0, tri = cv->indexes; i < numIndexes; i += 3, tri += 3)
	{
		for(j = 0; j < 3; j++)
		{
			tri[j] = LittleLong(indexes[i + j]);

			if(tri[j] >= numVerts)
			{
				ri.Error(ERR_DROP, "Bad index in face surface");
			}
		}

		if ((tri[0] == tri[1]) || (tri[1] == tri[2]) || (tri[0] == tri[2]))
		{
			tri -= 3;
			badTriangles++;
		}
	}

	if (badTriangles)
	{
		ri.Printf(PRINT_WARNING, "Trisurf has bad triangles, originally shader %s %d tris %d verts, now %d tris\n", surf->shader->name, numIndexes / 3, numVerts, numIndexes / 3 - badTriangles);
		cv->numIndexes -= badTriangles * 3;
	}

	// Calculate tangent spaces
	{
		srfVert_t      *dv[3];

		for(i = 0, tri = cv->indexes; i < numIndexes; i += 3, tri += 3)
		{
			dv[0] = &cv->verts[tri[0]];
			dv[1] = &cv->verts[tri[1]];
			dv[2] = &cv->verts[tri[2]];

			R_CalcTangentVectors(dv);
		}
	}
}

/*
===============
ParseFlare
===============
*/
static void ParseFlare( dsurface_t *ds, drawVert_t *verts, msurface_t *surf, int *indexes ) {
	srfFlare_t		*flare;
	int				i;

	// get fog volume
	surf->fogIndex = LittleLong( ds->fogNum ) + 1;

	// get shader
	surf->shader = ShaderForShaderNum( ds->shaderNum, LIGHTMAP_BY_VERTEX );
	if ( r_singleShader->integer && !surf->shader->isSky ) {
		surf->shader = tr.defaultShader;
	}

	//flare = ri.Hunk_Alloc( sizeof( *flare ), h_low );
	flare = (void *)surf->data;
	flare->surfaceType = SF_FLARE;

	surf->data = (surfaceType_t *)flare;

	for ( i = 0 ; i < 3 ; i++ ) {
		flare->origin[i] = LittleFloat( ds->lightmapOrigin[i] );
		flare->color[i] = LittleFloat( ds->lightmapVecs[0][i] );
		flare->normal[i] = LittleFloat( ds->lightmapVecs[2][i] );
	}

	surf->cullinfo.type = CULLINFO_NONE;
}


/*
=================
R_MergedWidthPoints

returns true if there are grid points merged on a width edge
=================
*/
int R_MergedWidthPoints(srfBspSurface_t *grid, int offset) {
	int i, j;

	for (i = 1; i < grid->width-1; i++) {
		for (j = i + 1; j < grid->width-1; j++) {
			if ( fabs(grid->verts[i + offset].xyz[0] - grid->verts[j + offset].xyz[0]) > .1) continue;
			if ( fabs(grid->verts[i + offset].xyz[1] - grid->verts[j + offset].xyz[1]) > .1) continue;
			if ( fabs(grid->verts[i + offset].xyz[2] - grid->verts[j + offset].xyz[2]) > .1) continue;
			return qtrue;
		}
	}
	return qfalse;
}

/*
=================
R_MergedHeightPoints

returns true if there are grid points merged on a height edge
=================
*/
int R_MergedHeightPoints(srfBspSurface_t *grid, int offset) {
	int i, j;

	for (i = 1; i < grid->height-1; i++) {
		for (j = i + 1; j < grid->height-1; j++) {
			if ( fabs(grid->verts[grid->width * i + offset].xyz[0] - grid->verts[grid->width * j + offset].xyz[0]) > .1) continue;
			if ( fabs(grid->verts[grid->width * i + offset].xyz[1] - grid->verts[grid->width * j + offset].xyz[1]) > .1) continue;
			if ( fabs(grid->verts[grid->width * i + offset].xyz[2] - grid->verts[grid->width * j + offset].xyz[2]) > .1) continue;
			return qtrue;
		}
	}
	return qfalse;
}

/*
=================
R_FixSharedVertexLodError_r

NOTE: never sync LoD through grid edges with merged points!

FIXME: write generalized version that also avoids cracks between a patch and one that meets half way?
=================
*/
void R_FixSharedVertexLodError_r( int start, srfBspSurface_t *grid1 ) {
	int j, k, l, m, n, offset1, offset2, touch;
	srfBspSurface_t *grid2;

	for ( j = start; j < s_worldData.numsurfaces; j++ ) {
		//
		grid2 = (srfBspSurface_t *) s_worldData.surfaces[j].data;
		// if this surface is not a grid
		if ( grid2->surfaceType != SF_GRID ) continue;
		// if the LOD errors are already fixed for this patch
		if ( grid2->lodFixed == 2 ) continue;
		// grids in the same LOD group should have the exact same lod radius
		if ( grid1->lodRadius != grid2->lodRadius ) continue;
		// grids in the same LOD group should have the exact same lod origin
		if ( grid1->lodOrigin[0] != grid2->lodOrigin[0] ) continue;
		if ( grid1->lodOrigin[1] != grid2->lodOrigin[1] ) continue;
		if ( grid1->lodOrigin[2] != grid2->lodOrigin[2] ) continue;
		//
		touch = qfalse;
		for (n = 0; n < 2; n++) {
			//
			if (n) offset1 = (grid1->height-1) * grid1->width;
			else offset1 = 0;
			if (R_MergedWidthPoints(grid1, offset1)) continue;
			for (k = 1; k < grid1->width-1; k++) {
				for (m = 0; m < 2; m++) {

					if (m) offset2 = (grid2->height-1) * grid2->width;
					else offset2 = 0;
					if (R_MergedWidthPoints(grid2, offset2)) continue;
					for ( l = 1; l < grid2->width-1; l++) {
					//
						if ( fabs(grid1->verts[k + offset1].xyz[0] - grid2->verts[l + offset2].xyz[0]) > .1) continue;
						if ( fabs(grid1->verts[k + offset1].xyz[1] - grid2->verts[l + offset2].xyz[1]) > .1) continue;
						if ( fabs(grid1->verts[k + offset1].xyz[2] - grid2->verts[l + offset2].xyz[2]) > .1) continue;
						// ok the points are equal and should have the same lod error
						grid2->widthLodError[l] = grid1->widthLodError[k];
						touch = qtrue;
					}
				}
				for (m = 0; m < 2; m++) {

					if (m) offset2 = grid2->width-1;
					else offset2 = 0;
					if (R_MergedHeightPoints(grid2, offset2)) continue;
					for ( l = 1; l < grid2->height-1; l++) {
					//
						if ( fabs(grid1->verts[k + offset1].xyz[0] - grid2->verts[grid2->width * l + offset2].xyz[0]) > .1) continue;
						if ( fabs(grid1->verts[k + offset1].xyz[1] - grid2->verts[grid2->width * l + offset2].xyz[1]) > .1) continue;
						if ( fabs(grid1->verts[k + offset1].xyz[2] - grid2->verts[grid2->width * l + offset2].xyz[2]) > .1) continue;
						// ok the points are equal and should have the same lod error
						grid2->heightLodError[l] = grid1->widthLodError[k];
						touch = qtrue;
					}
				}
			}
		}
		for (n = 0; n < 2; n++) {
			//
			if (n) offset1 = grid1->width-1;
			else offset1 = 0;
			if (R_MergedHeightPoints(grid1, offset1)) continue;
			for (k = 1; k < grid1->height-1; k++) {
				for (m = 0; m < 2; m++) {

					if (m) offset2 = (grid2->height-1) * grid2->width;
					else offset2 = 0;
					if (R_MergedWidthPoints(grid2, offset2)) continue;
					for ( l = 1; l < grid2->width-1; l++) {
					//
						if ( fabs(grid1->verts[grid1->width * k + offset1].xyz[0] - grid2->verts[l + offset2].xyz[0]) > .1) continue;
						if ( fabs(grid1->verts[grid1->width * k + offset1].xyz[1] - grid2->verts[l + offset2].xyz[1]) > .1) continue;
						if ( fabs(grid1->verts[grid1->width * k + offset1].xyz[2] - grid2->verts[l + offset2].xyz[2]) > .1) continue;
						// ok the points are equal and should have the same lod error
						grid2->widthLodError[l] = grid1->heightLodError[k];
						touch = qtrue;
					}
				}
				for (m = 0; m < 2; m++) {

					if (m) offset2 = grid2->width-1;
					else offset2 = 0;
					if (R_MergedHeightPoints(grid2, offset2)) continue;
					for ( l = 1; l < grid2->height-1; l++) {
					//
						if ( fabs(grid1->verts[grid1->width * k + offset1].xyz[0] - grid2->verts[grid2->width * l + offset2].xyz[0]) > .1) continue;
						if ( fabs(grid1->verts[grid1->width * k + offset1].xyz[1] - grid2->verts[grid2->width * l + offset2].xyz[1]) > .1) continue;
						if ( fabs(grid1->verts[grid1->width * k + offset1].xyz[2] - grid2->verts[grid2->width * l + offset2].xyz[2]) > .1) continue;
						// ok the points are equal and should have the same lod error
						grid2->heightLodError[l] = grid1->heightLodError[k];
						touch = qtrue;
					}
				}
			}
		}
		if (touch) {
			grid2->lodFixed = 2;
			R_FixSharedVertexLodError_r ( start, grid2 );
			//NOTE: this would be correct but makes things really slow
			//grid2->lodFixed = 1;
		}
	}
}

/*
=================
R_FixSharedVertexLodError

This function assumes that all patches in one group are nicely stitched together for the highest LoD.
If this is not the case this function will still do its job but won't fix the highest LoD cracks.
=================
*/
void R_FixSharedVertexLodError( void ) {
	int i;
	srfBspSurface_t *grid1;

	for ( i = 0; i < s_worldData.numsurfaces; i++ ) {
		//
		grid1 = (srfBspSurface_t *) s_worldData.surfaces[i].data;
		// if this surface is not a grid
		if ( grid1->surfaceType != SF_GRID )
			continue;
		//
		if ( grid1->lodFixed )
			continue;
		//
		grid1->lodFixed = 2;
		// recursively fix other patches in the same LOD group
		R_FixSharedVertexLodError_r( i + 1, grid1);
	}
}


/*
===============
R_StitchPatches
===============
*/
int R_StitchPatches( int grid1num, int grid2num ) {
	float *v1, *v2;
	srfBspSurface_t *grid1, *grid2;
	int k, l, m, n, offset1, offset2, row, column;

	grid1 = (srfBspSurface_t *) s_worldData.surfaces[grid1num].data;
	grid2 = (srfBspSurface_t *) s_worldData.surfaces[grid2num].data;
	for (n = 0; n < 2; n++) {
		//
		if (n) offset1 = (grid1->height-1) * grid1->width;
		else offset1 = 0;
		if (R_MergedWidthPoints(grid1, offset1))
			continue;
		for (k = 0; k < grid1->width-2; k += 2) {

			for (m = 0; m < 2; m++) {

				if ( grid2->width >= MAX_GRID_SIZE )
					break;
				if (m) offset2 = (grid2->height-1) * grid2->width;
				else offset2 = 0;
				for ( l = 0; l < grid2->width-1; l++) {
				//
					v1 = grid1->verts[k + offset1].xyz;
					v2 = grid2->verts[l + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;

					v1 = grid1->verts[k + 2 + offset1].xyz;
					v2 = grid2->verts[l + 1 + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;
					//
					v1 = grid2->verts[l + offset2].xyz;
					v2 = grid2->verts[l + 1 + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) < .01 &&
							fabs(v1[1] - v2[1]) < .01 &&
							fabs(v1[2] - v2[2]) < .01)
						continue;
					//
					//ri.Printf( PRINT_ALL, "found highest LoD crack between two patches\n" );
					// insert column into grid2 right after after column l
					if (m) row = grid2->height-1;
					else row = 0;
					R_GridInsertColumn( grid2, l+1, row,
									grid1->verts[k + 1 + offset1].xyz, grid1->widthLodError[k+1]);
					grid2->lodStitched = qfalse;
					s_worldData.surfaces[grid2num].data = (void *) grid2;
					return qtrue;
				}
			}
			for (m = 0; m < 2; m++) {

				if (grid2->height >= MAX_GRID_SIZE)
					break;
				if (m) offset2 = grid2->width-1;
				else offset2 = 0;
				for ( l = 0; l < grid2->height-1; l++) {
					//
					v1 = grid1->verts[k + offset1].xyz;
					v2 = grid2->verts[grid2->width * l + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;

					v1 = grid1->verts[k + 2 + offset1].xyz;
					v2 = grid2->verts[grid2->width * (l + 1) + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;
					//
					v1 = grid2->verts[grid2->width * l + offset2].xyz;
					v2 = grid2->verts[grid2->width * (l + 1) + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) < .01 &&
							fabs(v1[1] - v2[1]) < .01 &&
							fabs(v1[2] - v2[2]) < .01)
						continue;
					//
					//ri.Printf( PRINT_ALL, "found highest LoD crack between two patches\n" );
					// insert row into grid2 right after after row l
					if (m) column = grid2->width-1;
					else column = 0;
					R_GridInsertRow( grid2, l+1, column,
										grid1->verts[k + 1 + offset1].xyz, grid1->widthLodError[k+1]);
					grid2->lodStitched = qfalse;
					s_worldData.surfaces[grid2num].data = (void *) grid2;
					return qtrue;
				}
			}
		}
	}
	for (n = 0; n < 2; n++) {
		//
		if (n) offset1 = grid1->width-1;
		else offset1 = 0;
		if (R_MergedHeightPoints(grid1, offset1))
			continue;
		for (k = 0; k < grid1->height-2; k += 2) {
			for (m = 0; m < 2; m++) {

				if ( grid2->width >= MAX_GRID_SIZE )
					break;
				if (m) offset2 = (grid2->height-1) * grid2->width;
				else offset2 = 0;
				for ( l = 0; l < grid2->width-1; l++) {
				//
					v1 = grid1->verts[grid1->width * k + offset1].xyz;
					v2 = grid2->verts[l + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;

					v1 = grid1->verts[grid1->width * (k + 2) + offset1].xyz;
					v2 = grid2->verts[l + 1 + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;
					//
					v1 = grid2->verts[l + offset2].xyz;
					v2 = grid2->verts[(l + 1) + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) < .01 &&
							fabs(v1[1] - v2[1]) < .01 &&
							fabs(v1[2] - v2[2]) < .01)
						continue;
					//
					//ri.Printf( PRINT_ALL, "found highest LoD crack between two patches\n" );
					// insert column into grid2 right after after column l
					if (m) row = grid2->height-1;
					else row = 0;
					R_GridInsertColumn( grid2, l+1, row,
									grid1->verts[grid1->width * (k + 1) + offset1].xyz, grid1->heightLodError[k+1]);
					grid2->lodStitched = qfalse;
					s_worldData.surfaces[grid2num].data = (void *) grid2;
					return qtrue;
				}
			}
			for (m = 0; m < 2; m++) {

				if (grid2->height >= MAX_GRID_SIZE)
					break;
				if (m) offset2 = grid2->width-1;
				else offset2 = 0;
				for ( l = 0; l < grid2->height-1; l++) {
				//
					v1 = grid1->verts[grid1->width * k + offset1].xyz;
					v2 = grid2->verts[grid2->width * l + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;

					v1 = grid1->verts[grid1->width * (k + 2) + offset1].xyz;
					v2 = grid2->verts[grid2->width * (l + 1) + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;
					//
					v1 = grid2->verts[grid2->width * l + offset2].xyz;
					v2 = grid2->verts[grid2->width * (l + 1) + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) < .01 &&
							fabs(v1[1] - v2[1]) < .01 &&
							fabs(v1[2] - v2[2]) < .01)
						continue;
					//
					//ri.Printf( PRINT_ALL, "found highest LoD crack between two patches\n" );
					// insert row into grid2 right after after row l
					if (m) column = grid2->width-1;
					else column = 0;
					R_GridInsertRow( grid2, l+1, column,
									grid1->verts[grid1->width * (k + 1) + offset1].xyz, grid1->heightLodError[k+1]);
					grid2->lodStitched = qfalse;
					s_worldData.surfaces[grid2num].data = (void *) grid2;
					return qtrue;
				}
			}
		}
	}
	for (n = 0; n < 2; n++) {
		//
		if (n) offset1 = (grid1->height-1) * grid1->width;
		else offset1 = 0;
		if (R_MergedWidthPoints(grid1, offset1))
			continue;
		for (k = grid1->width-1; k > 1; k -= 2) {

			for (m = 0; m < 2; m++) {

				if ( !grid2 || grid2->width >= MAX_GRID_SIZE )
					break;
				if (m) offset2 = (grid2->height-1) * grid2->width;
				else offset2 = 0;
				for ( l = 0; l < grid2->width-1; l++) {
				//
					v1 = grid1->verts[k + offset1].xyz;
					v2 = grid2->verts[l + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;

					v1 = grid1->verts[k - 2 + offset1].xyz;
					v2 = grid2->verts[l + 1 + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;
					//
					v1 = grid2->verts[l + offset2].xyz;
					v2 = grid2->verts[(l + 1) + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) < .01 &&
							fabs(v1[1] - v2[1]) < .01 &&
							fabs(v1[2] - v2[2]) < .01)
						continue;
					//
					//ri.Printf( PRINT_ALL, "found highest LoD crack between two patches\n" );
					// insert column into grid2 right after after column l
					if (m) row = grid2->height-1;
					else row = 0;
					R_GridInsertColumn( grid2, l+1, row,
										grid1->verts[k - 1 + offset1].xyz, grid1->widthLodError[k+1]);
					grid2->lodStitched = qfalse;
					s_worldData.surfaces[grid2num].data = (void *) grid2;
					return qtrue;
				}
			}
			for (m = 0; m < 2; m++) {

				if (!grid2 || grid2->height >= MAX_GRID_SIZE)
					break;
				if (m) offset2 = grid2->width-1;
				else offset2 = 0;
				for ( l = 0; l < grid2->height-1; l++) {
				//
					v1 = grid1->verts[k + offset1].xyz;
					v2 = grid2->verts[grid2->width * l + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;

					v1 = grid1->verts[k - 2 + offset1].xyz;
					v2 = grid2->verts[grid2->width * (l + 1) + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;
					//
					v1 = grid2->verts[grid2->width * l + offset2].xyz;
					v2 = grid2->verts[grid2->width * (l + 1) + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) < .01 &&
							fabs(v1[1] - v2[1]) < .01 &&
							fabs(v1[2] - v2[2]) < .01)
						continue;
					//
					//ri.Printf( PRINT_ALL, "found highest LoD crack between two patches\n" );
					// insert row into grid2 right after after row l
					if (m) column = grid2->width-1;
					else column = 0;
					R_GridInsertRow( grid2, l+1, column,
										grid1->verts[k - 1 + offset1].xyz, grid1->widthLodError[k+1]);
					if (!grid2)
						break;
					grid2->lodStitched = qfalse;
					s_worldData.surfaces[grid2num].data = (void *) grid2;
					return qtrue;
				}
			}
		}
	}
	for (n = 0; n < 2; n++) {
		//
		if (n) offset1 = grid1->width-1;
		else offset1 = 0;
		if (R_MergedHeightPoints(grid1, offset1))
			continue;
		for (k = grid1->height-1; k > 1; k -= 2) {
			for (m = 0; m < 2; m++) {

				if (!grid2 || grid2->width >= MAX_GRID_SIZE )
					break;
				if (m) offset2 = (grid2->height-1) * grid2->width;
				else offset2 = 0;
				for ( l = 0; l < grid2->width-1; l++) {
				//
					v1 = grid1->verts[grid1->width * k + offset1].xyz;
					v2 = grid2->verts[l + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;

					v1 = grid1->verts[grid1->width * (k - 2) + offset1].xyz;
					v2 = grid2->verts[l + 1 + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;
					//
					v1 = grid2->verts[l + offset2].xyz;
					v2 = grid2->verts[(l + 1) + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) < .01 &&
							fabs(v1[1] - v2[1]) < .01 &&
							fabs(v1[2] - v2[2]) < .01)
						continue;
					//
					//ri.Printf( PRINT_ALL, "found highest LoD crack between two patches\n" );
					// insert column into grid2 right after after column l
					if (m) row = grid2->height-1;
					else row = 0;
					R_GridInsertColumn( grid2, l+1, row,
										grid1->verts[grid1->width * (k - 1) + offset1].xyz, grid1->heightLodError[k+1]);
					grid2->lodStitched = qfalse;
					s_worldData.surfaces[grid2num].data = (void *) grid2;
					return qtrue;
				}
			}
			for (m = 0; m < 2; m++) {

				if (!grid2 || grid2->height >= MAX_GRID_SIZE)
					break;
				if (m) offset2 = grid2->width-1;
				else offset2 = 0;
				for ( l = 0; l < grid2->height-1; l++) {
				//
					v1 = grid1->verts[grid1->width * k + offset1].xyz;
					v2 = grid2->verts[grid2->width * l + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;

					v1 = grid1->verts[grid1->width * (k - 2) + offset1].xyz;
					v2 = grid2->verts[grid2->width * (l + 1) + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) > .1)
						continue;
					if ( fabs(v1[1] - v2[1]) > .1)
						continue;
					if ( fabs(v1[2] - v2[2]) > .1)
						continue;
					//
					v1 = grid2->verts[grid2->width * l + offset2].xyz;
					v2 = grid2->verts[grid2->width * (l + 1) + offset2].xyz;
					if ( fabs(v1[0] - v2[0]) < .01 &&
							fabs(v1[1] - v2[1]) < .01 &&
							fabs(v1[2] - v2[2]) < .01)
						continue;
					//
					//ri.Printf( PRINT_ALL, "found highest LoD crack between two patches\n" );
					// insert row into grid2 right after after row l
					if (m) column = grid2->width-1;
					else column = 0;
					R_GridInsertRow( grid2, l+1, column,
										grid1->verts[grid1->width * (k - 1) + offset1].xyz, grid1->heightLodError[k+1]);
					grid2->lodStitched = qfalse;
					s_worldData.surfaces[grid2num].data = (void *) grid2;
					return qtrue;
				}
			}
		}
	}
	return qfalse;
}

/*
===============
R_TryStitchPatch

This function will try to stitch patches in the same LoD group together for the highest LoD.

Only single missing vertice cracks will be fixed.

Vertices will be joined at the patch side a crack is first found, at the other side
of the patch (on the same row or column) the vertices will not be joined and cracks
might still appear at that side.
===============
*/
int R_TryStitchingPatch( int grid1num ) {
	int j, numstitches;
	srfBspSurface_t *grid1, *grid2;

	numstitches = 0;
	grid1 = (srfBspSurface_t *) s_worldData.surfaces[grid1num].data;
	for ( j = 0; j < s_worldData.numsurfaces; j++ ) {
		//
		grid2 = (srfBspSurface_t *) s_worldData.surfaces[j].data;
		// if this surface is not a grid
		if ( grid2->surfaceType != SF_GRID ) continue;
		// grids in the same LOD group should have the exact same lod radius
		if ( grid1->lodRadius != grid2->lodRadius ) continue;
		// grids in the same LOD group should have the exact same lod origin
		if ( grid1->lodOrigin[0] != grid2->lodOrigin[0] ) continue;
		if ( grid1->lodOrigin[1] != grid2->lodOrigin[1] ) continue;
		if ( grid1->lodOrigin[2] != grid2->lodOrigin[2] ) continue;
		//
		while (R_StitchPatches(grid1num, j))
		{
			numstitches++;
		}
	}
	return numstitches;
}

/*
===============
R_StitchAllPatches
===============
*/
void R_StitchAllPatches( void ) {
	int i, stitched, numstitches;
	srfBspSurface_t *grid1;

	numstitches = 0;
	do
	{
		stitched = qfalse;
		for ( i = 0; i < s_worldData.numsurfaces; i++ ) {
			//
			grid1 = (srfBspSurface_t *) s_worldData.surfaces[i].data;
			// if this surface is not a grid
			if ( grid1->surfaceType != SF_GRID )
				continue;
			//
			if ( grid1->lodStitched )
				continue;
			//
			grid1->lodStitched = qtrue;
			stitched = qtrue;
			//
			numstitches += R_TryStitchingPatch( i );
		}
	}
	while (stitched);
	ri.Printf( PRINT_ALL, "stitched %d LoD cracks\n", numstitches );
}

/*
===============
R_MovePatchSurfacesToHunk
===============
*/
void R_MovePatchSurfacesToHunk(void) {
	int i;
	srfBspSurface_t *grid;

	for ( i = 0; i < s_worldData.numsurfaces; i++ ) {
		void *copyFrom;
		//
		grid = (srfBspSurface_t *) s_worldData.surfaces[i].data;
		// if this surface is not a grid
		if ( grid->surfaceType != SF_GRID )
			continue;
		//

		copyFrom = grid->widthLodError;
		grid->widthLodError = ri.Hunk_Alloc( grid->width * 4, h_low );
		Com_Memcpy(grid->widthLodError, copyFrom, grid->width * 4);
		ri.Free(copyFrom);

		copyFrom = grid->heightLodError;
		grid->heightLodError = ri.Hunk_Alloc(grid->height * 4, h_low);
		Com_Memcpy(grid->heightLodError, copyFrom, grid->height * 4);
		ri.Free(copyFrom);

		copyFrom = grid->indexes;
		grid->indexes = ri.Hunk_Alloc(grid->numIndexes * sizeof(glIndex_t), h_low);
		Com_Memcpy(grid->indexes, copyFrom, grid->numIndexes * sizeof(glIndex_t));
		ri.Free(copyFrom);

		copyFrom = grid->verts;
		grid->verts = ri.Hunk_Alloc(grid->numVerts * sizeof(srfVert_t), h_low);
		Com_Memcpy(grid->verts, copyFrom, grid->numVerts * sizeof(srfVert_t));
		ri.Free(copyFrom);
	}
}


/*
===============
R_LoadSurfaces
===============
*/
static	void R_LoadSurfaces( lump_t *surfs, lump_t *verts, lump_t *indexLump ) {
	dsurface_t	*in;
	msurface_t	*out;
	drawVert_t	*dv;
	int			*indexes;
	int			count;
	int			numFaces, numMeshes, numTriSurfs, numFlares;
	int			i;
	float *hdrVertColors = NULL;

	numFaces = 0;
	numMeshes = 0;
	numTriSurfs = 0;
	numFlares = 0;

	if (surfs->filelen % sizeof(*in))
		ri.Error (ERR_DROP, "LoadMap: funny lump size in %s",s_worldData.name);
	count = surfs->filelen / sizeof(*in);

	dv = (void *)(fileBase + verts->fileofs);
	if (verts->filelen % sizeof(*dv))
		ri.Error (ERR_DROP, "LoadMap: funny lump size in %s",s_worldData.name);

	indexes = (void *)(fileBase + indexLump->fileofs);
	if ( indexLump->filelen % sizeof(*indexes))
		ri.Error (ERR_DROP, "LoadMap: funny lump size in %s",s_worldData.name);

	out = ri.Hunk_Alloc ( count * sizeof(*out), h_low );	

	s_worldData.surfaces = out;
	s_worldData.numsurfaces = count;
	s_worldData.surfacesViewCount = ri.Hunk_Alloc ( count * sizeof(*s_worldData.surfacesViewCount), h_low );
	s_worldData.surfacesDlightBits = ri.Hunk_Alloc ( count * sizeof(*s_worldData.surfacesDlightBits), h_low );
	s_worldData.surfacesPshadowBits = ri.Hunk_Alloc ( count * sizeof(*s_worldData.surfacesPshadowBits), h_low );
	s_worldData.surfacesRtBits = ri.Hunk_Alloc ( count * sizeof(*s_worldData.surfacesRtBits), h_low );

	// load hdr vertex colors
	if (r_hdr->integer)
	{
		char filename[MAX_QPATH];
		int size;

		Com_sprintf( filename, sizeof( filename ), "maps/%s/vertlight.raw", s_worldData.baseName);
		//ri.Printf(PRINT_ALL, "looking for %s\n", filename);

		size = ri.FS_ReadFile(filename, (void **)&hdrVertColors);

		if (hdrVertColors)
		{
			//ri.Printf(PRINT_ALL, "Found!\n");
			if (size != sizeof(float) * 3 * (verts->filelen / sizeof(*dv)))
				ri.Error(ERR_DROP, "Bad size for %s (%i, expected %i)!", filename, size, (int)((sizeof(float)) * 3 * (verts->filelen / sizeof(*dv))));
		}
	}


	// Two passes, allocate surfaces first, then load them full of data
	// This ensures surfaces are close together to reduce L2 cache misses when using VAOs,
	// which don't actually use the verts and indexes
	in = (void *)(fileBase + surfs->fileofs);
	out = s_worldData.surfaces;
	for ( i = 0 ; i < count ; i++, in++, out++ ) {
		switch ( LittleLong( in->surfaceType ) ) {
			case MST_PATCH:
				out->data = ri.Hunk_Alloc( sizeof(srfBspSurface_t), h_low);
				break;
			case MST_TRIANGLE_SOUP:
				out->data = ri.Hunk_Alloc( sizeof(srfBspSurface_t), h_low);
				break;
			case MST_PLANAR:
				out->data = ri.Hunk_Alloc( sizeof(srfBspSurface_t), h_low);
				break;
			case MST_FLARE:
				out->data = ri.Hunk_Alloc( sizeof(srfFlare_t), h_low);
				break;
			default:
				break;
		}
	}

	in = (void *)(fileBase + surfs->fileofs);
	out = s_worldData.surfaces;
	for ( i = 0 ; i < count ; i++, in++, out++ ) {
		// Added in OPM: the loading screen kept alive while the surfaces'
		// shaders load their images, between one surface and the next
		if ( ri.LoadingTick && !( i & 15 ) ) {
			ri.LoadingTick();
		}
		switch ( LittleLong( in->surfaceType ) ) {
		case MST_PATCH:
			ParseMesh ( in, dv, hdrVertColors, out );
			numMeshes++;
			break;
		case MST_TRIANGLE_SOUP:
			ParseTriSurf( in, dv, hdrVertColors, out, indexes );
			numTriSurfs++;
			break;
		case MST_PLANAR:
			ParseFace( in, dv, hdrVertColors, out, indexes );
			numFaces++;
			break;
		case MST_FLARE:
			ParseFlare( in, dv, out, indexes );
			numFlares++;
			break;
		default:
			ri.Error( ERR_DROP, "Bad surfaceType" );
		}
		// Added in OPM: a strip of hanging wires becomes the wires (tr_wires.c)
		R_WiresLoadSurface( s_worldData.shaders[ LittleLong( in->shaderNum ) ].shader, in, dv, indexes, out );
	}

	if (hdrVertColors)
	{
		ri.FS_FreeFile(hdrVertColors);
	}

#ifdef PATCH_STITCHING
	R_StitchAllPatches();
#endif

	R_FixSharedVertexLodError();

#ifdef PATCH_STITCHING
	R_MovePatchSurfacesToHunk();
#endif

	ri.Printf( PRINT_ALL, "...loaded %d faces, %i meshes, %i trisurfs, %i flares\n", 
		numFaces, numMeshes, numTriSurfs, numFlares );
}



/*
=================
R_LoadSubmodels
=================
*/
static	void R_LoadSubmodels( lump_t *l ) {
	dmodel_t	*in;
	bmodel_t	*out;
	int			i, j, count;

	in = (void *)(fileBase + l->fileofs);
	if (l->filelen % sizeof(*in))
		ri.Error (ERR_DROP, "LoadMap: funny lump size in %s",s_worldData.name);
	count = l->filelen / sizeof(*in);

	s_worldData.numBModels = count;
	s_worldData.bmodels = out = ri.Hunk_Alloc( count * sizeof(*out), h_low );

	for ( i=0 ; i<count ; i++, in++, out++ ) {
		model_t *model;

		model = R_AllocModel();

		assert( model != NULL );			// this should never happen
		if ( model == NULL ) {
			ri.Error(ERR_DROP, "R_LoadSubmodels: R_AllocModel() failed");
		}

		model->type = MOD_BRUSH;
		model->bmodel = out;
		Com_sprintf( model->name, sizeof( model->name ), "*%d", i );

		for (j=0 ; j<3 ; j++) {
			out->bounds[0][j] = LittleFloat (in->mins[j]);
			out->bounds[1][j] = LittleFloat (in->maxs[j]);
		}

		out->firstSurface = LittleLong( in->firstSurface );
		out->numSurfaces = LittleLong( in->numSurfaces );

		if(i == 0)
		{
			// Add this for limiting VAO surface creation
			s_worldData.numWorldSurfaces = out->numSurfaces;
		}
	}
}



//==================================================================

/*
=================
R_SetParent
=================
*/
static	void R_SetParent (mnode_t *node, mnode_t *parent)
{
	node->parent = parent;
	if (node->contents != -1)
		return;
	R_SetParent (node->children[0], node);
	R_SetParent (node->children[1], node);
}

/*
=================
R_LoadNodesAndLeafs
=================
*/
static	void R_LoadNodesAndLeafs (lump_t *nodeLump, lump_t *leafLump) {
	int			i, j, p;
	dnode_t		*in;
	dleaf_t		*inLeaf;
	mnode_t 	*out;
	int			numNodes, numLeafs;

	in = (void *)(fileBase + nodeLump->fileofs);
	if (nodeLump->filelen % sizeof(dnode_t) ||
		leafLump->filelen % sizeof(dleaf_t) ) {
		ri.Error (ERR_DROP, "LoadMap: funny lump size in %s",s_worldData.name);
	}
	numNodes = nodeLump->filelen / sizeof(dnode_t);
	numLeafs = leafLump->filelen / sizeof(dleaf_t);

	out = ri.Hunk_Alloc ( (numNodes + numLeafs) * sizeof(*out), h_low);	

	s_worldData.nodes = out;
	s_worldData.numnodes = numNodes + numLeafs;
	s_worldData.numDecisionNodes = numNodes;

	// load nodes
	for ( i=0 ; i<numNodes; i++, in++, out++)
	{
		for (j=0 ; j<3 ; j++)
		{
			out->mins[j] = LittleLong (in->mins[j]);
			out->maxs[j] = LittleLong (in->maxs[j]);
		}
	
		p = LittleLong(in->planeNum);
		out->plane = s_worldData.planes + p;

		out->contents = CONTENTS_NODE;	// differentiate from leafs

		for (j=0 ; j<2 ; j++)
		{
			p = LittleLong (in->children[j]);
			if (p >= 0)
				out->children[j] = s_worldData.nodes + p;
			else
				out->children[j] = s_worldData.nodes + numNodes + (-1 - p);
		}
	}
	
	// load leafs
	inLeaf = (void *)(fileBase + leafLump->fileofs);
	for ( i=0 ; i<numLeafs ; i++, inLeaf++, out++)
	{
		for (j=0 ; j<3 ; j++)
		{
			out->mins[j] = LittleLong (inLeaf->mins[j]);
			out->maxs[j] = LittleLong (inLeaf->maxs[j]);
		}

		out->cluster = LittleLong(inLeaf->cluster);
		out->area = LittleLong(inLeaf->area);

		if ( out->cluster >= s_worldData.numClusters ) {
			s_worldData.numClusters = out->cluster + 1;
		}

		out->firstmarksurface = LittleLong(inLeaf->firstLeafSurface);
		out->nummarksurfaces = LittleLong(inLeaf->numLeafSurfaces);
	
		//
		// OPENMOHAA-specific stuff
		//=========================
        out->firstTerraPatch = LittleLong(inLeaf->firstTerraPatch);
        out->numTerraPatches = LittleLong(inLeaf->numTerraPatches);

        out->firstStaticModel = LittleLong(inLeaf->firstStaticModel);
        out->numStaticModels = LittleLong(inLeaf->numStaticModels);
		//=========================
	}	

	// chain descendants
	R_SetParent (s_worldData.nodes, NULL);
}

//=============================================================================

/*
=================
R_LoadShaders
=================
*/
static	void R_LoadShaders( lump_t *l ) {	
	int		i, count;
	dshader_t	*in, *out;
	
	in = (void *)(fileBase + l->fileofs);
	if (l->filelen % sizeof(*in))
		ri.Error (ERR_DROP, "LoadMap: funny lump size in %s",s_worldData.name);
	count = l->filelen / sizeof(*in);
	out = ri.Hunk_Alloc ( count*sizeof(*out), h_low );

	s_worldData.shaders = out;
	s_worldData.numShaders = count;

	Com_Memcpy( out, in, count*sizeof(*out) );

	for ( i=0 ; i<count ; i++ ) {
		out[i].surfaceFlags = LittleLong( out[i].surfaceFlags );
		out[i].contentFlags = LittleLong( out[i].contentFlags );
	}
}


/*
=================
R_LoadMarksurfaces
=================
*/
static	void R_LoadMarksurfaces (lump_t *l)
{	
	int		i, j, count;
	int		*in;
	int     *out;
	
	in = (void *)(fileBase + l->fileofs);
	if (l->filelen % sizeof(*in))
		ri.Error (ERR_DROP, "LoadMap: funny lump size in %s",s_worldData.name);
	count = l->filelen / sizeof(*in);
	out = ri.Hunk_Alloc ( count*sizeof(*out), h_low);	

	s_worldData.marksurfaces = out;
	s_worldData.nummarksurfaces = count;

	for ( i=0 ; i<count ; i++)
	{
		j = LittleLong(in[i]);
		out[i] = j;
	}
}


/*
=================
R_LoadPlanes
=================
*/
static	void R_LoadPlanes( lump_t *l ) {
	int			i, j;
	cplane_t	*out;
	dplane_t 	*in;
	int			count;
	int			bits;
	
	in = (void *)(fileBase + l->fileofs);
	if (l->filelen % sizeof(*in))
		ri.Error (ERR_DROP, "LoadMap: funny lump size in %s",s_worldData.name);
	count = l->filelen / sizeof(*in);
	out = ri.Hunk_Alloc ( count*2*sizeof(*out), h_low);	
	
	s_worldData.planes = out;
	s_worldData.numplanes = count;

	for ( i=0 ; i<count ; i++, in++, out++) {
		bits = 0;
		for (j=0 ; j<3 ; j++) {
			out->normal[j] = LittleFloat (in->normal[j]);
			if (out->normal[j] < 0) {
				bits |= 1<<j;
			}
		}

		out->dist = LittleFloat (in->dist);
		out->type = PlaneTypeForNormal( out->normal );
		out->signbits = bits;
	}
}

/*
=================
R_LoadFogs

=================
*/
static	void R_LoadFogs( lump_t *l, lump_t *brushesLump, lump_t *sidesLump ) {
	int			i;
	fog_t		*out;
	dfog_t		*fogs;
	dbrush_t 	*brushes, *brush;
	dbrushside_t	*sides;
	int			count, brushesCount, sidesCount;
	int			sideNum;
	int			planeNum;
	shader_t	*shader;
	float		d;
	int			firstSide;

	fogs = (void *)(fileBase + l->fileofs);
	if (l->filelen % sizeof(*fogs)) {
		ri.Error (ERR_DROP, "LoadMap: funny lump size in %s",s_worldData.name);
	}
	count = l->filelen / sizeof(*fogs);

	// create fog strucutres for them
	s_worldData.numfogs = count + 1;
	s_worldData.fogs = ri.Hunk_Alloc ( s_worldData.numfogs*sizeof(*out), h_low);
	out = s_worldData.fogs + 1;

	if ( !count ) {
		return;
	}

	brushes = (void *)(fileBase + brushesLump->fileofs);
	if (brushesLump->filelen % sizeof(*brushes)) {
		ri.Error (ERR_DROP, "LoadMap: funny lump size in %s",s_worldData.name);
	}
	brushesCount = brushesLump->filelen / sizeof(*brushes);

	sides = (void *)(fileBase + sidesLump->fileofs);
	if (sidesLump->filelen % sizeof(*sides)) {
		ri.Error (ERR_DROP, "LoadMap: funny lump size in %s",s_worldData.name);
	}
	sidesCount = sidesLump->filelen / sizeof(*sides);

	for ( i=0 ; i<count ; i++, fogs++) {
		out->originalBrushNumber = LittleLong( fogs->brushNum );

		if ( (unsigned)out->originalBrushNumber >= brushesCount ) {
			ri.Error( ERR_DROP, "fog brushNumber out of range" );
		}
		brush = brushes + out->originalBrushNumber;

		firstSide = LittleLong( brush->firstSide );

			if ( (unsigned)firstSide > sidesCount - 6 ) {
			ri.Error( ERR_DROP, "fog brush sideNumber out of range" );
		}

		// brushes are always sorted with the axial sides first
		sideNum = firstSide + 0;
		planeNum = LittleLong( sides[ sideNum ].planeNum );
		out->bounds[0][0] = -s_worldData.planes[ planeNum ].dist;

		sideNum = firstSide + 1;
		planeNum = LittleLong( sides[ sideNum ].planeNum );
		out->bounds[1][0] = s_worldData.planes[ planeNum ].dist;

		sideNum = firstSide + 2;
		planeNum = LittleLong( sides[ sideNum ].planeNum );
		out->bounds[0][1] = -s_worldData.planes[ planeNum ].dist;

		sideNum = firstSide + 3;
		planeNum = LittleLong( sides[ sideNum ].planeNum );
		out->bounds[1][1] = s_worldData.planes[ planeNum ].dist;

		sideNum = firstSide + 4;
		planeNum = LittleLong( sides[ sideNum ].planeNum );
		out->bounds[0][2] = -s_worldData.planes[ planeNum ].dist;

		sideNum = firstSide + 5;
		planeNum = LittleLong( sides[ sideNum ].planeNum );
		out->bounds[1][2] = s_worldData.planes[ planeNum ].dist;

		// get information from the shader for fog parameters
		shader = R_FindShader( fogs->shader, LIGHTMAP_NONE, qtrue );

		out->parms = shader->fogParms;

		out->colorInt = ColorBytes4 ( shader->fogParms.color[0],
			                          shader->fogParms.color[1],
			                          shader->fogParms.color[2], 1.0 );

		d = shader->fogParms.depthForOpaque < 1 ? 1 : shader->fogParms.depthForOpaque;
		out->tcScale = 1.0f / ( d * 8 );

		// set the gradient vector
		sideNum = LittleLong( fogs->visibleSide );

		if ( sideNum == -1 ) {
			out->hasSurface = qfalse;
		} else {
			out->hasSurface = qtrue;
			planeNum = LittleLong( sides[ firstSide + sideNum ].planeNum );
			VectorSubtract( vec3_origin, s_worldData.planes[ planeNum ].normal, out->surface );
			out->surface[3] = -s_worldData.planes[ planeNum ].dist;
		}

		out++;
	}

}


/*
================
R_LoadLightGrid

================
*/
void R_LoadLightGrid( lump_t *l ) {
	int		i;
	vec3_t	maxs;
	int		numGridPoints;
	world_t	*w;
	float	*wMins, *wMaxs;

	w = &s_worldData;

	w->lightGridInverseSize[0] = 1.0f / w->lightGridSize[0];
	w->lightGridInverseSize[1] = 1.0f / w->lightGridSize[1];
	w->lightGridInverseSize[2] = 1.0f / w->lightGridSize[2];

	wMins = w->bmodels[0].bounds[0];
	wMaxs = w->bmodels[0].bounds[1];

	for ( i = 0 ; i < 3 ; i++ ) {
		w->lightGridOrigin[i] = w->lightGridSize[i] * ceil( wMins[i] / w->lightGridSize[i] );
		maxs[i] = w->lightGridSize[i] * floor( wMaxs[i] / w->lightGridSize[i] );
		w->lightGridBounds[i] = (maxs[i] - w->lightGridOrigin[i])/w->lightGridSize[i] + 1;
	}

	numGridPoints = w->lightGridBounds[0] * w->lightGridBounds[1] * w->lightGridBounds[2];

	if ( l->filelen != numGridPoints * 8 ) {
		ri.Printf( PRINT_WARNING, "WARNING: light grid mismatch\n" );
		w->lightGridData = NULL;
		return;
	}

	w->lightGridData = ri.Hunk_Alloc( l->filelen, h_low );
	Com_Memcpy( w->lightGridData, (void *)(fileBase + l->fileofs), l->filelen );

	// deal with overbright bits
	for ( i = 0 ; i < numGridPoints ; i++ ) {
		R_ColorShiftLightingBytes( &w->lightGridData[i*8], &w->lightGridData[i*8] );
		R_ColorShiftLightingBytes( &w->lightGridData[i*8+3], &w->lightGridData[i*8+3] );
	}

	// load hdr lightgrid
	if (r_hdr->integer)
	{
		char filename[MAX_QPATH];
		float *hdrLightGrid;
		int size;

		Com_sprintf( filename, sizeof( filename ), "maps/%s/lightgrid.raw", s_worldData.baseName);
		//ri.Printf(PRINT_ALL, "looking for %s\n", filename);

		size = ri.FS_ReadFile(filename, (void **)&hdrLightGrid);

		if (hdrLightGrid)
		{
			//ri.Printf(PRINT_ALL, "found!\n");

			if (size != sizeof(float) * 6 * numGridPoints)
				ri.Error(ERR_DROP, "Bad size for %s (%i, expected %i)!", filename, size, (int)(sizeof(float)) * 6 * numGridPoints);

			w->lightGrid16 = ri.Hunk_Alloc(sizeof(w->lightGrid16) * 6 * numGridPoints, h_low);

			for (i = 0; i < numGridPoints ; i++)
			{
				vec4_t c;

				c[0] = hdrLightGrid[i * 6];
				c[1] = hdrLightGrid[i * 6 + 1];
				c[2] = hdrLightGrid[i * 6 + 2];
				c[3] = 1.0f;

				R_ColorShiftLightingFloats(c, c);
				ColorToRGB16(c, &w->lightGrid16[i * 6]);

				c[0] = hdrLightGrid[i * 6 + 3];
				c[1] = hdrLightGrid[i * 6 + 4];
				c[2] = hdrLightGrid[i * 6 + 5];
				c[3] = 1.0f;

				R_ColorShiftLightingFloats(c, c);
				ColorToRGB16(c, &w->lightGrid16[i * 6 + 3]);
			}
		}
		else if (0)
		{
			// promote 8-bit lightgrid to 16-bit
			w->lightGrid16 = ri.Hunk_Alloc(sizeof(w->lightGrid16) * 6 * numGridPoints, h_low);

			for (i = 0; i < numGridPoints; i++)
			{
				w->lightGrid16[i * 6]     = w->lightGridData[i * 8] * 257;
				w->lightGrid16[i * 6 + 1] = w->lightGridData[i * 8 + 1] * 257;
				w->lightGrid16[i * 6 + 2] = w->lightGridData[i * 8 + 2] * 257;
				w->lightGrid16[i * 6 + 3] = w->lightGridData[i * 8 + 3] * 257;
				w->lightGrid16[i * 6 + 4] = w->lightGridData[i * 8 + 4] * 257;
				w->lightGrid16[i * 6 + 5] = w->lightGridData[i * 8 + 5] * 257;
			}
		}

		if (hdrLightGrid)
			ri.FS_FreeFile(hdrLightGrid);
	}
}

/*
================
R_LoadEntities
================
*/
void R_LoadEntities( lump_t *l ) {
	char *p, *token, *s;
	char keyname[MAX_TOKEN_CHARS];
	char value[MAX_TOKEN_CHARS];
	world_t	*w;

	w = &s_worldData;
	w->lightGridSize[0] = 64;
	w->lightGridSize[1] = 64;
	w->lightGridSize[2] = 128;

	//
	// OPENMOHAA-specific stuff
	//=========================
    switch (map_version)
    {
    case 21:
        w->lightGridSize[0] = 80.0;
        w->lightGridSize[1] = 80.0;
        w->lightGridSize[2] = 80.0;
        break;
    case 20:
        w->lightGridSize[0] = 48.0;
        w->lightGridSize[1] = 48.0;
        w->lightGridSize[2] = 64.0;
        break;
    default:
        w->lightGridSize[0] = 32.0;
        w->lightGridSize[1] = 32.0;
        w->lightGridSize[2] = 32.0;
        break;
    }
    //=========================

	p = (char *)(fileBase + l->fileofs);

	// store for reference by the cgame
	w->entityString = ri.Hunk_Alloc( l->filelen + 1, h_low );
	strcpy( w->entityString, p );
	w->entityParsePoint = w->entityString;

	token = COM_ParseExt( &p, qtrue );
	if (!*token || *token != '{') {
		return;
	}

	// only parse the world spawn
	while ( 1 ) {	
		// parse key
		token = COM_ParseExt( &p, qtrue );

		if ( !*token || *token == '}' ) {
			break;
		}
		Q_strncpyz(keyname, token, sizeof(keyname));

		// parse value
		token = COM_ParseExt( &p, qtrue );

		if ( !*token || *token == '}' ) {
			break;
		}
		Q_strncpyz(value, token, sizeof(value));

		// check for remapping of shaders for vertex lighting
		s = "vertexremapshader";
		if (!Q_strncmp(keyname, s, strlen(s)) ) {
			s = strchr(value, ';');
			if (!s) {
				ri.Printf( PRINT_WARNING, "WARNING: no semi colon in vertexshaderremap '%s'\n", value );
				break;
			}
			*s++ = 0;
			if (r_vertexLight->integer) {
				R_RemapShader(value, s, "0");
			}
			continue;
		}
		// check for remapping of shaders
		s = "remapshader";
		if (!Q_strncmp(keyname, s, strlen(s)) ) {
			s = strchr(value, ';');
			if (!s) {
				ri.Printf( PRINT_WARNING, "WARNING: no semi colon in shaderremap '%s'\n", value );
				break;
			}
			*s++ = 0;
			R_RemapShader(value, s, "0");
			continue;
		}
		// check for a different grid size
		if (!Q_stricmp(keyname, "gridsize")) {
			sscanf(value, "%f %f %f", &w->lightGridSize[0], &w->lightGridSize[1], &w->lightGridSize[2] );
			continue;
		}

		// check for auto exposure
		if (!Q_stricmp(keyname, "autoExposureMinMax")) {
			sscanf(value, "%f %f", &tr.autoExposureMinMax[0], &tr.autoExposureMinMax[1]);
			continue;
		}
	}
}

/*
=================
R_GetEntityToken
=================
*/
qboolean R_GetEntityToken( char *buffer, int size ) {
	const char	*s;

	s = COM_Parse( &s_worldData.entityParsePoint );
	Q_strncpyz( buffer, s, size );
	if ( !s_worldData.entityParsePoint && !s[0] ) {
		s_worldData.entityParsePoint = s_worldData.entityString;
		return qfalse;
	} else {
		return qtrue;
	}
}

#ifndef MAX_SPAWN_VARS
#define MAX_SPAWN_VARS 64
#endif

// derived from G_ParseSpawnVars() in g_spawn.c
qboolean R_ParseSpawnVars( char *spawnVarChars, int maxSpawnVarChars, int *numSpawnVars, char *spawnVars[MAX_SPAWN_VARS][2] )
{
	char		keyname[MAX_TOKEN_CHARS];
	char		com_token[MAX_TOKEN_CHARS];
	int			numSpawnVarChars = 0;

	*numSpawnVars = 0;

	// parse the opening brace
	if ( !R_GetEntityToken( com_token, sizeof( com_token ) ) ) {
		// end of spawn string
		return qfalse;
	}
	if ( com_token[0] != '{' ) {
		ri.Printf( PRINT_ALL, "R_ParseSpawnVars: found %s when expecting {\n",com_token );
		return qfalse;
	}

	// go through all the key / value pairs
	while ( 1 ) {	
		int keyLength, tokenLength;

		// parse key
		if ( !R_GetEntityToken( keyname, sizeof( keyname ) ) ) {
			ri.Printf( PRINT_ALL, "R_ParseSpawnVars: EOF without closing brace\n" );
			return qfalse;
		}

		if ( keyname[0] == '}' ) {
			break;
		}
		
		// parse value	
		if ( !R_GetEntityToken( com_token, sizeof( com_token ) ) ) {
			ri.Printf( PRINT_ALL, "R_ParseSpawnVars: EOF without closing brace\n" );
			return qfalse;
		}

		if ( com_token[0] == '}' ) {
			ri.Printf( PRINT_ALL, "R_ParseSpawnVars: closing brace without data\n" );
			return qfalse;
		}

		if ( *numSpawnVars == MAX_SPAWN_VARS ) {
			ri.Printf( PRINT_ALL, "R_ParseSpawnVars: MAX_SPAWN_VARS\n" );
			return qfalse;
		}

		keyLength = strlen(keyname) + 1;
		tokenLength = strlen(com_token) + 1;

		if (numSpawnVarChars + keyLength + tokenLength > maxSpawnVarChars)
		{
			ri.Printf( PRINT_ALL, "R_ParseSpawnVars: MAX_SPAWN_VAR_CHARS\n" );
			return qfalse;
		}

		strcpy(spawnVarChars + numSpawnVarChars, keyname);
		spawnVars[ *numSpawnVars ][0] = spawnVarChars + numSpawnVarChars;
		numSpawnVarChars += keyLength;

		strcpy(spawnVarChars + numSpawnVarChars, com_token);
		spawnVars[ *numSpawnVars ][1] = spawnVarChars + numSpawnVarChars;
		numSpawnVarChars += tokenLength;

		(*numSpawnVars)++;
	}

	return qtrue;
}

void R_LoadEnvironmentJson(const char *baseName)
{
	char filename[MAX_QPATH];

	union {
		char *c;
		void *v;
	} buffer;
	char *bufferEnd;

	const char *cubemapArrayJson;
	int filelen, i;

	Com_sprintf(filename, MAX_QPATH, "cubemaps/%s/env.json", baseName);

	filelen = ri.FS_ReadFile(filename, &buffer.v);
	if (!buffer.c)
		return;
	bufferEnd = buffer.c + filelen;

	if (JSON_ValueGetType(buffer.c, bufferEnd) != JSONTYPE_OBJECT)
	{
		ri.Printf(PRINT_ALL, "Bad %s: does not start with a object\n", filename);
		ri.FS_FreeFile(buffer.v);
		return;
	}

	cubemapArrayJson = JSON_ObjectGetNamedValue(buffer.c, bufferEnd, "Cubemaps");
	if (!cubemapArrayJson)
	{
		ri.Printf(PRINT_ALL, "Bad %s: no Cubemaps\n", filename);
		ri.FS_FreeFile(buffer.v);
		return;
	}

	if (JSON_ValueGetType(cubemapArrayJson, bufferEnd) != JSONTYPE_ARRAY)
	{
		ri.Printf(PRINT_ALL, "Bad %s: Cubemaps not an array\n", filename);
		ri.FS_FreeFile(buffer.v);
		return;
	}

	tr.numCubemaps = JSON_ArrayGetIndex(cubemapArrayJson, bufferEnd, NULL, 0);
	tr.cubemaps = ri.Hunk_Alloc(tr.numCubemaps * sizeof(*tr.cubemaps), h_low);
	memset(tr.cubemaps, 0, tr.numCubemaps * sizeof(*tr.cubemaps));

	for (i = 0; i < tr.numCubemaps; i++)
	{
		cubemap_t *cubemap = &tr.cubemaps[i];
		const char *cubemapJson, *keyValueJson, *indexes[3];
		int j;

		cubemapJson = JSON_ArrayGetValue(cubemapArrayJson, bufferEnd, i);

		keyValueJson = JSON_ObjectGetNamedValue(cubemapJson, bufferEnd, "Name");
		if (!JSON_ValueGetString(keyValueJson, bufferEnd, cubemap->name, MAX_QPATH))
			cubemap->name[0] = '\0';

		keyValueJson = JSON_ObjectGetNamedValue(cubemapJson, bufferEnd, "Position");
		JSON_ArrayGetIndex(keyValueJson, bufferEnd, indexes, 3);
		for (j = 0; j < 3; j++)
			cubemap->origin[j] = JSON_ValueGetFloat(indexes[j], bufferEnd);

		cubemap->parallaxRadius = 1000.0f;
		keyValueJson = JSON_ObjectGetNamedValue(cubemapJson, bufferEnd, "Radius");
		if (keyValueJson)
			cubemap->parallaxRadius = JSON_ValueGetFloat(keyValueJson, bufferEnd);
	}

	ri.FS_FreeFile(buffer.v);
}

void R_LoadCubemapEntities(char *cubemapEntityName)
{
	char spawnVarChars[2048];
	int numSpawnVars;
	char *spawnVars[MAX_SPAWN_VARS][2];
	int numCubemaps = 0;

	// count cubemaps
	numCubemaps = 0;
	while(R_ParseSpawnVars(spawnVarChars, sizeof(spawnVarChars), &numSpawnVars, spawnVars))
	{
		int i;

		for (i = 0; i < numSpawnVars; i++)
		{
			if (!Q_stricmp(spawnVars[i][0], "classname") && !Q_stricmp(spawnVars[i][1], cubemapEntityName))
				numCubemaps++;
		}
	}

	if (!numCubemaps)
		return;

	tr.numCubemaps = numCubemaps;
	tr.cubemaps = ri.Hunk_Alloc(tr.numCubemaps * sizeof(*tr.cubemaps), h_low);
	memset(tr.cubemaps, 0, tr.numCubemaps * sizeof(*tr.cubemaps));

	numCubemaps = 0;
	while(R_ParseSpawnVars(spawnVarChars, sizeof(spawnVarChars), &numSpawnVars, spawnVars))
	{
		int i;
		char name[MAX_QPATH];
		qboolean isCubemap = qfalse;
		qboolean originSet = qfalse;
		vec3_t origin;
		float parallaxRadius = 1000.0f;

		name[0] = '\0';
		for (i = 0; i < numSpawnVars; i++)
		{
			if (!Q_stricmp(spawnVars[i][0], "classname") && !Q_stricmp(spawnVars[i][1], cubemapEntityName))
				isCubemap = qtrue;

			if (!Q_stricmp(spawnVars[i][0], "name"))
				Q_strncpyz(name, spawnVars[i][1], MAX_QPATH);

			if (!Q_stricmp(spawnVars[i][0], "origin"))
			{
				sscanf(spawnVars[i][1], "%f %f %f", &origin[0], &origin[1], &origin[2]);
				originSet = qtrue;
			}
			else if (!Q_stricmp(spawnVars[i][0], "radius"))
			{
				sscanf(spawnVars[i][1], "%f", &parallaxRadius);
			}
		}

		if (isCubemap && originSet)
		{
			cubemap_t *cubemap = &tr.cubemaps[numCubemaps];
			Q_strncpyz(cubemap->name, name, MAX_QPATH);
			VectorCopy(origin, cubemap->origin);
			cubemap->parallaxRadius = parallaxRadius;
			numCubemaps++;
		}
	}
}

/*
=================
R_PlaceEnvProbes

Added in OPM: where a map has no cubemaps of its own (misc_cubemap or an
env.json), put them where a player can be: at its path nodes and spawn
points, a little over the floor. The most open of them first (the middle
of a room or of a street), each one a probe unless one already there sees it
from near enough: a room off a street has its own, and a street one so far
along. Its parallax radius is how far its walls are.
=================
*/
#define ENV_PROBES_MAX 96
#define ENV_SPOTS_MAX  4096

typedef struct {
	vec3_t origin;
	float  open;  // to the nearest wall, across
	float  reach; // to the walls, all round
} envSpot_t;

static int R_EnvSpotCompare(const void *a, const void *b)
{
	const float fa = ((const envSpot_t *)a)->open, fb = ((const envSpot_t *)b)->open;
	return fa < fb ? 1 : fa > fb ? -1 : 0;
}

static float R_EnvTrace(const vec3_t start, const vec3_t dir, float most)
{
	trace_t trace;
	vec3_t  end;

	VectorMA(start, most, dir, end);
	ri.CM_BoxTrace(&trace, start, end, vec3_origin, vec3_origin, 0, CONTENTS_SOLID, qfalse);
	if (trace.startsolid)
		return -1.0f;
	return trace.fraction * most;
}

static qboolean R_EnvSpot(const vec3_t at, envSpot_t *spot)
{
	static const vec3_t down = { 0, 0, -1 }, up = { 0, 0, 1 };
	static const vec3_t sides[4] = { { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 } };
	vec3_t start;
	float  below, above, height, round = 0.0f;
	int    i;

	VectorCopy(at, start);
	start[2] += 16.0f;
	below = R_EnvTrace(start, down, 512.0f);
	if (below < 0.0f || below >= 512.0f)
		return qfalse;
	above  = Q_max(0.0f, R_EnvTrace(start, up, 1024.0f));
	height = below + above;

	// a little over the floor, or half way up a low room
	VectorCopy(start, spot->origin);
	spot->origin[2] += Q_min(64.0f, 0.5f * height) - below;

	spot->open = 2048.0f;
	for (i = 0; i < 4; i++)
	{
		const float d = R_EnvTrace(spot->origin, sides[i], 2048.0f);
		if (d < 0.0f)
			return qfalse;
		spot->open = Q_min(spot->open, d);
		round += d;
	}
	spot->reach = Q_max(128.0f, Q_min(0.2f * (0.5f * height + round), 1024.0f));
	return qtrue;
}

// what R_PlaceEnvProbes found, for reflectioninfo: the places, and the
// spots it could use of them
int r_envPlaces, r_envSpots, r_envDrawMsec;

void R_PlaceEnvProbes(const lump_t *entityLump)
{
	char      *text, *p, *token;
	char       classname[MAX_QPATH];
	vec3_t     origin;
	qboolean   originSet = qfalse;
	envSpot_t *spots;
	cubemap_t  probes[ENV_PROBES_MAX];
	int        numSpots = 0, numProbes = 0, i, j;

	r_envPlaces = r_envSpots = 0;

	// the map's entities, read from the file (the world keeps none of them)
	if (!entityLump || entityLump->filelen <= 0)
		return;
	text = ri.Hunk_AllocateTempMemory(entityLump->filelen + 1);
	Com_Memcpy(text, fileBase + entityLump->fileofs, entityLump->filelen);
	text[entityLump->filelen] = 0;
	spots = ri.Hunk_AllocateTempMemory(sizeof(*spots) * ENV_SPOTS_MAX);

	classname[0] = 0;
	for (p = text; ; )
	{
		token = COM_ParseExt(&p, qtrue);
		if (!token[0])
			break;
		if (token[0] == '{')
		{
			classname[0] = 0;
			originSet = qfalse;
		}
		else if (token[0] == '}')
		{
			if (originSet && (!Q_stricmp(classname, "info_pathnode") || !Q_stricmpn(classname, "info_player_", 12)))
			{
				r_envPlaces++;
				if (numSpots < ENV_SPOTS_MAX && R_EnvSpot(origin, &spots[numSpots]))
					numSpots++;
			}
		}
		else
		{
			char key[MAX_TOKEN_CHARS];

			Q_strncpyz(key, token, sizeof(key));
			token = COM_ParseExt(&p, qtrue);
			if (!Q_stricmp(key, "classname"))
				Q_strncpyz(classname, token, sizeof(classname));
			else if (!Q_stricmp(key, "origin"))
				originSet = sscanf(token, "%f %f %f", &origin[0], &origin[1], &origin[2]) == 3;
		}
	}
	r_envSpots = numSpots;
	qsort(spots, numSpots, sizeof(*spots), R_EnvSpotCompare);

	for (i = 0; i < numSpots && numProbes < ENV_PROBES_MAX; i++)
	{
		const envSpot_t *spot    = &spots[i];
		const float      spacing = Q_max(384.0f, Q_min(spot->reach * 1.5f, 1536.0f));
		qboolean         seen    = qfalse;

		for (j = 0; j < numProbes && !seen; j++)
		{
			trace_t trace;

			if (Distance(probes[j].origin, spot->origin) > spacing)
				continue;
			ri.CM_BoxTrace(&trace, spot->origin, probes[j].origin, vec3_origin, vec3_origin, 0, CONTENTS_SOLID, qfalse);
			seen = trace.fraction == 1.0f && !trace.startsolid;
		}
		if (seen)
			continue;

		Com_Memset(&probes[numProbes], 0, sizeof(probes[numProbes]));
		Com_sprintf(probes[numProbes].name, sizeof(probes[numProbes].name), "auto%d", numProbes);
		VectorCopy(spot->origin, probes[numProbes].origin);
		probes[numProbes].parallaxRadius = spot->reach;
		numProbes++;
	}
	ri.Hunk_FreeTempMemory(spots);
	ri.Hunk_FreeTempMemory(text);

	if (!numProbes)
		return;

	tr.numCubemaps = numProbes;
	tr.cubemaps = ri.Hunk_Alloc(numProbes * sizeof(*tr.cubemaps), h_low);
	Com_Memcpy(tr.cubemaps, probes, numProbes * sizeof(*tr.cubemaps));
	ri.Printf(PRINT_ALL, "reflections: %d probes placed at %d of the map's path nodes and spawns\n", numProbes, numSpots);
}

void R_AssignCubemapsToWorldSurfaces(void)
{
	world_t	*w;
	int i;

	w = &s_worldData;

	// Added in OPM: the area each is in, for R_CubemapForPoint
	for (i = 0; i < tr.numCubemaps; i++)
	{
		mnode_t *leaf = R_PointInLeaf(tr.cubemaps[i].origin);
		tr.cubemaps[i].area    = leaf->cluster >= 0 ? leaf->area : -1;
		tr.cubemaps[i].cluster = leaf->cluster;
	}

	for (i = 0; i < w->numsurfaces; i++)
	{
		msurface_t *surf = &w->surfaces[i];
		vec3_t surfOrigin;

		if (surf->cullinfo.type & CULLINFO_SPHERE)
		{
			VectorCopy(surf->cullinfo.localOrigin, surfOrigin);
		}
		else if (surf->cullinfo.type & CULLINFO_BOX)
		{
			surfOrigin[0] = (surf->cullinfo.bounds[0][0] + surf->cullinfo.bounds[1][0]) * 0.5f;
			surfOrigin[1] = (surf->cullinfo.bounds[0][1] + surf->cullinfo.bounds[1][1]) * 0.5f;
			surfOrigin[2] = (surf->cullinfo.bounds[0][2] + surf->cullinfo.bounds[1][2]) * 0.5f;
		}
		else
		{
			//ri.Printf(PRINT_ALL, "surface %d has no cubemap\n", i);
			continue;
		}

		surf->cubemapIndex = R_CubemapForPoint(surfOrigin);
		//ri.Printf(PRINT_ALL, "surface %d has cubemap %d\n", i, surf->cubemapIndex);
	}
}


void R_LoadCubemaps(void)
{
	int i;
	imgFlags_t flags = IMGFLAG_CLAMPTOEDGE | IMGFLAG_MIPMAP | IMGFLAG_NOLIGHTSCALE | IMGFLAG_CUBEMAP;

	for (i = 0; i < tr.numCubemaps; i++)
	{
		char filename[MAX_QPATH];
		cubemap_t *cubemap = &tr.cubemaps[i];

		Com_sprintf(filename, MAX_QPATH, "cubemaps/%s/%03d.dds", tr.world->baseName, i);

		cubemap->image = R_FindImageFile(filename, IMGTYPE_COLORALPHA, flags);
	}
}


void R_RenderMissingCubemaps(void)
{
	int i, j, rendered = 0;
	const int start = ri.Milliseconds();
	imgFlags_t flags = IMGFLAG_NO_COMPRESSION | IMGFLAG_CLAMPTOEDGE | IMGFLAG_MIPMAP | IMGFLAG_NOLIGHTSCALE | IMGFLAG_CUBEMAP;

	for (i = 0; i < tr.numCubemaps; i++)
	{
		if (!tr.cubemaps[i].image)
		{
			rendered++;
			tr.cubemaps[i].image = R_CreateImage(va("*cubeMap%d", i), NULL, r_cubemapSize->integer, r_cubemapSize->integer, IMGTYPE_COLORALPHA, flags, GL_RGBA8);

			for (j = 0; j < 6; j++)
			{
				RE_ClearScene();
				R_RenderCubemapSide(i, j, qfalse);
				R_IssuePendingRenderCommands();
				R_InitNextFrame();
			}
		}
	}

	// Added in OPM
	if (rendered)
	{
		R_IssuePendingRenderCommands();
		qglFinish();
		r_envDrawMsec = ri.Milliseconds() - start;
		ri.Printf(PRINT_ALL, "reflections: %d of %d probes drawn in %d ms\n", rendered, tr.numCubemaps, r_envDrawMsec);
	}
}


/*
=================
R_CalcVertexLightDirs

Each world vertex's light direction, for the specular of baked light.

Added in OPM: MOH:AA's R_LightDirForPoint traces to every light of the
vertex's leaf and to the sun, which on m1l1 took 7.4 s of the load with the
screen frozen. Where faces meet, their vertexes are at the same place, and
the traces depend on the place alone (the normal only chooses between their
result and itself afterwards), so each place is traced once: an open
addressed table keyed on the exact position. The result is the same.
=================
*/
typedef struct {
	vec3_t   xyz;
	vec3_t   dir;
	qboolean used;
} lightDirCache_t;

static unsigned R_LightDirHash( const vec3_t xyz )
{
	unsigned h = 2166136261u;
	const byte *b = (const byte *)xyz;
	int i;

	for ( i = 0; i < (int)sizeof( vec3_t ); i++ ) {
		h = ( h ^ b[i] ) * 16777619u;
	}
	return h;
}

void R_CalcVertexLightDirs( void )
{
	int i, k;
	msurface_t *surface;
	lightDirCache_t *cache;
	unsigned cacheSize, mask;
	int numVerts = 0, traced = 0;

	if ( s_worldData.lightGridData == NULL ) {
		// R_LightDirForPoint would leave every one alone
		return;
	}

	for(k = 0, surface = &s_worldData.surfaces[0]; k < s_worldData.numsurfaces; k++, surface++)
	{
		srfBspSurface_t *bspSurf = (srfBspSurface_t *) surface->data;

		if (bspSurf->surfaceType == SF_FACE || bspSurf->surfaceType == SF_GRID || bspSurf->surfaceType == SF_TRIANGLES)
			numVerts += bspSurf->numVerts;
	}

	// a power of two at least twice the vertexes, so probes stay short
	for (cacheSize = 1024; cacheSize < (unsigned)numVerts * 2; cacheSize <<= 1)
		;
	mask = cacheSize - 1;
	cache = ri.Hunk_AllocateTempMemory(cacheSize * sizeof(*cache));
	Com_Memset(cache, 0, cacheSize * sizeof(*cache));

	for(k = 0, surface = &s_worldData.surfaces[0]; k < s_worldData.numsurfaces /* s_worldData.numWorldSurfaces */; k++, surface++)
	{
		srfBspSurface_t *bspSurf = (srfBspSurface_t *) surface->data;

		switch(bspSurf->surfaceType)
		{
			case SF_FACE:
			case SF_GRID:
			case SF_TRIANGLES:
				for(i = 0; i < bspSurf->numVerts; i++)
				{
					vec3_t lightDir;
					vec3_t normal;
					const float *xyz = bspSurf->verts[i].xyz;
					unsigned slot = R_LightDirHash(xyz) & mask;
					lightDirCache_t *entry;

					// the loading screen kept alive through the traces
					if (ri.LoadingTick && !(traced & 1023))
						ri.LoadingTick();

					for (;;)
					{
						entry = &cache[slot];
						if (!entry->used)
						{
							entry->used = qtrue;
							VectorCopy(xyz, entry->xyz);
							R_LightDirSummed(xyz, &s_worldData, entry->dir);
							traced++;
							break;
						}
						if (!memcmp(entry->xyz, xyz, sizeof(vec3_t)))
							break;
						slot = (slot + 1) & mask;
					}

					R_VaoUnpackNormal(normal, bspSurf->verts[i].normal);

					// as R_LightDirForPoint
					if (DotProduct(entry->dir, normal) > 0.2f)
						VectorCopy(entry->dir, lightDir);
					else
						VectorCopy(normal, lightDir);

					R_VaoPackNormal(bspSurf->verts[i].lightdir, lightDir);
				}

				break;

			default:
				break;
		}
	}

	ri.Hunk_FreeTempMemory(cache);
	ri.Printf(PRINT_DEVELOPER, "vertex light directions: %d vertexes, %d places traced\n", numVerts, traced);
}

//
// OPENMOHAA-specific stuff
//=========================

/*
================
R_LoadSphereLights
================
*/
void R_LoadSphereLights(lump_t* l) {
    int				i, j;
    mapspherel_t* at;
    spherel_t* light;

    if (l->filelen % sizeof(mapspherel_t)) {
        Com_Error(ERR_DROP, "LoadMap: funny lump size in spherelight data for %s\n", s_worldData.name);
    }

    tr.numSLights = l->filelen / sizeof(mapspherel_t);

    if (tr.numSLights >= MAX_MAP_SPHERE_L_SIZE) {
        Com_Error(ERR_DROP, "LoadMap: Too many spherelights on map %s, limit is %d\n", s_worldData.name, MAX_MAP_SPHERE_L_SIZE);
    }

	at = (mapspherel_t*)(fileBase + l->fileofs);
    light = tr.sLights;

    for (i = 0; i < tr.numSLights; at++, light++, i++) {
        VectorCopy(at->origin, light->origin);
        VectorCopy(at->color, light->color);
        VectorCopy(at->spot_dir, light->spot_dir);

        for (j = 0; j < 3; j++) {
            light->origin[j] = LittleFloat(light->origin[j]);
            light->color[j] = LittleFloat(light->color[j]);
            light->spot_dir[j] = LittleFloat(light->spot_dir[j]);
        }

        light->spot_radiusbydistance = LittleFloat(at->spot_radiusbydistance);
        light->intensity = LittleFloat(at->intensity);
        light->spot_light = LittleLong(at->spot_light);
        light->needs_trace = LittleLong(at->needs_trace);
        light->leaf = &s_worldData.nodes[s_worldData.numDecisionNodes + LittleLong(at->leaf)];
    }
}

/*
================
R_LoadSphereLightVis
================
*/
void R_LoadSphereLightVis(lump_t* l) {
    int i;
    int j;
    int h;
    mnode_t* node;
    int numentries;
    int* entries;

    memset(&tr.sSunLight, 0, sizeof(spherel_t));

    if (l->filelen % 4) {
        ri.Error(ERR_DROP, "LoadMap: funny lump size in spherelight vis data for %s\n",
            s_worldData.name);
    }
    else {
        entries = (int*)(fileBase + l->fileofs);
        numentries = l->filelen / sizeof(int);

        if (numentries) {
            if (numentries != s_worldData.numnodes - s_worldData.numDecisionNodes) {
                for (i = 0; i < numentries; ++i)
                    entries[i] = LittleLong(entries[i]);

                for (node = &s_worldData.nodes[s_worldData.numDecisionNodes]; numentries; node++) {
                    j = 0;
                    if (entries[0] != -1) {
                        do
                            ++j;
                        while (entries[j] != -1);
                    }
                    if (j) {
                        node->lights = ri.Hunk_Alloc(j * sizeof(spherel_t*), h_dontcare);
                        node->numlights = j;
                        h = 0;
                        if (entries[0] == -2) {
                            node->lights[0] = &tr.sSunLight;
                            tr.sSunLight.leaf = (mnode_t*)-1;
                            h = 1;
                        }
                        while (entries[h] != -1) {
                            node->lights[h] = &tr.sLights[entries[h]];
                            h++;
                        }
                        entries += h + 1;
                        numentries = numentries - 1 - h;
                    }
                    else {
                        numentries--;
                        entries++;
                    }
                }
            }
        }
    }
}

/*
=================
R_LoadNodesAndLeafsOld
=================
*/
static	void R_LoadNodesAndLeafsOld(lump_t* nodeLump, lump_t* leafLump) {
    int			i, j, p;
    dnode_t* in;
    dleaf_t_ver17* inLeaf;
    mnode_t* out;
    int			numNodes, numLeafs;

    in = (dnode_t*)(fileBase + nodeLump->fileofs);
    if (nodeLump->filelen % sizeof(dnode_t) ||
        leafLump->filelen % sizeof(dleaf_t)) {
        ri.Error(ERR_DROP, "LoadMap: funny lump size in %s", s_worldData.name);
    }
    numNodes = nodeLump->filelen / sizeof(dnode_t);
    numLeafs = leafLump->filelen / sizeof(dleaf_t);

    out = ri.Hunk_Alloc((numNodes + numLeafs) * sizeof(*out), h_dontcare);

    s_worldData.nodes = out;
    s_worldData.numnodes = numNodes + numLeafs;
    s_worldData.numDecisionNodes = numNodes;

    // load nodes
    for (i = 0; i < numNodes; i++, in++, out++)
    {
        for (j = 0; j < 3; j++)
        {
            out->mins[j] = LittleLong(in->mins[j]);
            out->maxs[j] = LittleLong(in->maxs[j]);
        }

        p = LittleLong(in->planeNum);
        out->plane = s_worldData.planes + p;

        out->contents = CONTENTS_NODE;	// differentiate from leafs

        for (j = 0; j < 2; j++)
        {
            p = LittleLong(in->children[j]);
            if (p >= 0)
                out->children[j] = s_worldData.nodes + p;
            else
                out->children[j] = s_worldData.nodes + numNodes + (-1 - p);
        }
    }

    // load leafs
    inLeaf = (dleaf_t_ver17*)(fileBase + leafLump->fileofs);
    for (i = 0; i < numLeafs; i++, inLeaf++, out++)
    {
        for (j = 0; j < 3; j++)
        {
            out->mins[j] = LittleLong(inLeaf->mins[j]);
            out->maxs[j] = LittleLong(inLeaf->maxs[j]);
        }

        out->cluster = LittleLong(inLeaf->cluster);
        out->area = LittleLong(inLeaf->area);

        if (out->cluster >= s_worldData.numClusters) {
            s_worldData.numClusters = out->cluster + 1;
        }

        out->firstmarksurface = (int)(s_worldData.marksurfaces + LittleLong(inLeaf->firstLeafSurface));
        out->nummarksurfaces = LittleLong(inLeaf->numLeafSurfaces);

        out->firstTerraPatch = LittleLong(inLeaf->firstTerraPatch);
        out->numTerraPatches = LittleLong(inLeaf->numTerraPatches);
    }

    // chain decendants
    R_SetParent(s_worldData.nodes, NULL);
}

/*
================
R_UnpackTerraPatch
================
*/
/*
================
R_BuildTerraPatchNormals

A terrain patch is a 9x9 heightfield covering 512x512 units, so the samples are
64 units apart and the stored height is scaled by two. Central differences over
that give a normal per sample; the edges fall back to a one sided difference
rather than reaching into the neighbouring patch.

The texture axes are taken from the patch's own corner texture coordinates
rather than assumed, so patches whose UVs are rotated or mirrored still get a
tangent pointing the right way.
================
*/
static void R_BuildTerraPatchNormals(cTerraPatchUnpacked_t *pUnpacked)
{
    static const float TERRAIN_GRID_STEP   = 512.0f / 8.0f;
    static const float TERRAIN_HEIGHT_UNIT = 2.0f;
    static const float TERRAIN_PATCH_SIZE  = 512.0f;

    int   row, col;
    float dsdx, dsdy, dtdx, dtdy;

    // texCoord[0][0] is the corner at (x0, y0), [1][0] is +X from it and
    // [0][1] is +Y, so these give the texture axes across the patch.
    dsdx = (pUnpacked->texCoord[1][0][0] - pUnpacked->texCoord[0][0][0]) / TERRAIN_PATCH_SIZE;
    dtdx = (pUnpacked->texCoord[1][0][1] - pUnpacked->texCoord[0][0][1]) / TERRAIN_PATCH_SIZE;
    dsdy = (pUnpacked->texCoord[0][1][0] - pUnpacked->texCoord[0][0][0]) / TERRAIN_PATCH_SIZE;
    dtdy = (pUnpacked->texCoord[0][1][1] - pUnpacked->texCoord[0][0][1]) / TERRAIN_PATCH_SIZE;

    for (row = 0; row < 9; row++) {
        for (col = 0; col < 9; col++) {
            int    i = row * 9 + col;
            int    xPrev = (col > 0) ? col - 1 : col;
            int    xNext = (col < 8) ? col + 1 : col;
            int    yPrev = (row > 0) ? row - 1 : row;
            int    yNext = (row < 8) ? row + 1 : row;
            float  dzdx, dzdy;
            vec3_t normal;
            vec4_t tangent;

            dzdx = (float)(pUnpacked->heightmap[row * 9 + xNext] - pUnpacked->heightmap[row * 9 + xPrev])
                 * TERRAIN_HEIGHT_UNIT / ((xNext - xPrev) * TERRAIN_GRID_STEP);
            dzdy = (float)(pUnpacked->heightmap[yNext * 9 + col] - pUnpacked->heightmap[yPrev * 9 + col])
                 * TERRAIN_HEIGHT_UNIT / ((yNext - yPrev) * TERRAIN_GRID_STEP);

            VectorSet(normal, -dzdx, -dzdy, 1.0f);
            VectorNormalize(normal);
            R_VaoPackNormal(pUnpacked->normals[i], normal);

            {
                // The surface directions along the two texture axes, then the
                // standard Gram-Schmidt tangent from them.
                vec3_t sdir, tdir, bitangent;
                float  det = dsdx * dtdy - dsdy * dtdx;
                float  r   = (det != 0.0f) ? 1.0f / det : 0.0f;

                VectorSet(sdir,  dtdy * r, -dtdx * r, 0.0f);
                VectorSet(tdir, -dsdy * r,  dsdx * r, 0.0f);

                sdir[2] = dzdx * sdir[0] + dzdy * sdir[1];
                tdir[2] = dzdx * tdir[0] + dzdy * tdir[1];

                if (VectorLength(sdir) < 0.0001f) {
                    // degenerate UVs, fall back to the world X direction
                    VectorSet(sdir, 1.0f, 0.0f, dzdx);
                    VectorSet(tdir, 0.0f, 1.0f, dzdy);
                }

                // w carries the handedness the shader needs to rebuild the bitangent
                tangent[3] = R_CalcTangentSpace(tangent, bitangent, normal, sdir, tdir);
                R_VaoPackTangent(pUnpacked->tangents[i], tangent);
            }
        }
    }
}

void R_UnpackTerraPatch(cTerraPatch_t* pPacked, cTerraPatchUnpacked_t* pUnpacked) {
    int i, j;

    pUnpacked->byDirty = qfalse;
    pUnpacked->visCountCheck = 0;
    pUnpacked->visCountDraw = 0;
    pUnpacked->uiDistRecalc = 0;

    if (pPacked->lmapScale <= 0) {
        Com_Error(ERR_DROP, "invalid map: terrain has lmapScale <= 0");
    }

    pUnpacked->drawinfo.lmapStep = (float)(64 / pPacked->lmapScale);
    pUnpacked->drawinfo.lmapSize = pPacked->lmapScale * 8 + 1;
    // Terrain carries its own lightmap coordinates rather than going through
    // the surface loader, so the fat lightmap packing has to be applied here
    // too. Without it a patch samples its own 0-1 coordinates out of the
    // merged atlas and lands on the wrong page, which renders it black.
    pUnpacked->s = FatPackU(((float)pPacked->s + 0.5) / LIGHTMAP_SIZE, pPacked->iLightMap);
    pUnpacked->t = FatPackV(((float)pPacked->t + 0.5) / LIGHTMAP_SIZE, pPacked->iLightMap);
    pUnpacked->drawinfo.lmData = NULL;
    pUnpacked->drawinfo.lmapX = 0.0f;
    pUnpacked->drawinfo.lmapY = 0.0f;
    pUnpacked->drawinfo.dlightMap[0] = 0;
    pUnpacked->drawinfo.dlightMap[1] = 0;

    for (i = 0; i < 2; i++) {
        for (j = 0; j < 2; j++) {
            pUnpacked->texCoord[i][j][0] = pPacked->texCoord[i][j][0];
            pUnpacked->texCoord[i][j][1] = pPacked->texCoord[i][j][1];
        }
    }

    pUnpacked->x0 = ((int)pPacked->x << 6);
    pUnpacked->y0 = ((int)pPacked->y << 6);
    pUnpacked->z0 = pPacked->iBaseHeight;
    pUnpacked->shader = ShaderForShaderNum(pPacked->iShader, FatLightmap(pPacked->iLightMap));
    // Added in OPM: the rain wets it (R_WaterSetWet)
    if (pUnpacked->shader) {
        pUnpacked->shader->isTerrain = qtrue;
    }
    pUnpacked->iNorth = pPacked->iNorth;
    pUnpacked->iEast = pPacked->iEast;
    pUnpacked->iSouth = pPacked->iSouth;
    pUnpacked->iWest = pPacked->iWest;

    for (i = 0; i < MAX_TERRAIN_VARNODES; i++)
    {
        varnode_t *packedVarTree;

        packedVarTree = &pPacked->varTree[0][i];
        pUnpacked->varTree[0][i].fVariance = packedVarTree->flags & 0x7FF;
        pUnpacked->varTree[0][i].flags &= ~0xFF;
        pUnpacked->varTree[0][i].flags |= (packedVarTree->flags >> 12) & 0xFF;

        packedVarTree = &pPacked->varTree[1][i];
        pUnpacked->varTree[1][i].fVariance = packedVarTree->flags & 0x7FF;
        pUnpacked->varTree[1][i].flags &= ~0xFF;
        pUnpacked->varTree[1][i].flags |= (packedVarTree->flags >> 12) & 0xFF;
    }

    for (i = 0; i < ARRAY_LEN(pUnpacked->heightmap); i++) {
        pUnpacked->heightmap[i] = pPacked->heightmap[i];
    }

    pUnpacked->zmax = 0;
    pUnpacked->flags = pPacked->flags;

    for (i = 0; i < ARRAY_LEN(pUnpacked->heightmap); i++)
    {
        if (pUnpacked->zmax < pUnpacked->heightmap[i]) {
            pUnpacked->zmax = pUnpacked->heightmap[i];
        }
    }

    pUnpacked->frameCount = 0;
    pUnpacked->zmax += pUnpacked->zmax;

    R_BuildTerraPatchNormals(pUnpacked);
}

/*
================
R_LoadTerrain
================
IneQuation was here
*/
void R_LoadTerrain(lump_t* lump) {
    int		i;
    cTerraPatch_t* in;
    cTerraPatchUnpacked_t* out;

    if (!lump->filelen) {
        s_worldData.numTerraPatches = 0;
        s_worldData.terraPatches = NULL;
        return;
    }

    if (lump->filelen % sizeof(cTerraPatch_t)) {
        Com_Error(ERR_DROP, "R_LoadTerrain: funny lump size");
    }

    s_worldData.numTerraPatches = lump->filelen / sizeof(cTerraPatch_t);
    s_worldData.terraPatches = ri.Hunk_Alloc(s_worldData.numTerraPatches * sizeof(cTerraPatchUnpacked_t), h_dontcare);

    in = (cTerraPatch_t*)(fileBase + lump->fileofs);
    out = s_worldData.terraPatches;

    for (i = 0; i < s_worldData.numTerraPatches; in++, out++, i++) {
        R_SwapTerraPatch(in);
        R_UnpackTerraPatch(in, out);
    }
}

/*
================
R_LoadTerrainIndexes
================
*/
void R_LoadTerrainIndexes(lump_t* lump) {
    int		i;
    short* in;
    cTerraPatchUnpacked_t** out;

    if (!lump->filelen) {
        s_worldData.numVisTerraPatches = 0;
        s_worldData.visTerraPatches = NULL;
        return;
    }

    if (lump->filelen % sizeof(short)) {
        Com_Error(ERR_DROP, "R_LoadTerrainIndexes: funny lump size");
    }

    s_worldData.numVisTerraPatches = lump->filelen / sizeof(short);
    s_worldData.visTerraPatches = ri.Hunk_Alloc(s_worldData.numVisTerraPatches * sizeof(cTerraPatchUnpacked_t*), h_dontcare);

    in = (short*)(fileBase + lump->fileofs);
    out = s_worldData.visTerraPatches;

    for (i = 0; i < s_worldData.numVisTerraPatches; in++, out++, i++) {
        *out = &s_worldData.terraPatches[LittleShort(*in)];
    }
}

/*
================
R_LoadLightGrid2

================
*/
void R_LoadLightGrid2(lump_t* plPal, lump_t* plOffsets, lump_t* plData) {
    int		i;
    vec3_t	maxs;
    int		numGridPoints;
    world_t	*w;
    float	*wMins, *wMaxs;

    w = &s_worldData;

    if (!plPal->filelen || !plOffsets->filelen || !plData->filelen) {
        ri.Printf(PRINT_WARNING, "WARNING: No light grid data present\n");
        w->lightGridOffsets = 0;
        w->lightGridData = 0;
        return;
    }

    switch (map_version)
    {
    case 21:
        w->lightGridSize[0] = 80.0;
        w->lightGridSize[1] = 80.0;
        w->lightGridSize[2] = 80.0;
        break;
    case 20:
        w->lightGridSize[0] = 48.0;
        w->lightGridSize[1] = 48.0;
        w->lightGridSize[2] = 64.0;
        break;
    default:
        w->lightGridSize[0] = 32.0;
        w->lightGridSize[1] = 32.0;
        w->lightGridSize[2] = 32.0;
        break;
    }

    w->lightGridInverseSize[0] = 1.0f / w->lightGridSize[0];
    w->lightGridInverseSize[1] = 1.0f / w->lightGridSize[1];
    w->lightGridInverseSize[2] = 1.0f / w->lightGridSize[2];

    wMins = w->bmodels[0].bounds[0];
    wMaxs = w->bmodels[0].bounds[1];

	for ( i = 0 ; i < 3 ; i++ ) {
		w->lightGridOrigin[i] = w->lightGridSize[i] * ceil( wMins[i] / w->lightGridSize[i] );
		maxs[i] = w->lightGridSize[i] * floor( wMaxs[i] / w->lightGridSize[i] );
		w->lightGridBounds[i] = (maxs[i] - w->lightGridOrigin[i])/w->lightGridSize[i] + 1;
	}

    numGridPoints = w->lightGridBounds[0] * w->lightGridBounds[1] + w->lightGridBounds[0];

    if (plOffsets->filelen != numGridPoints * 2) {
        ri.Printf(PRINT_WARNING, "WARNING: light grid offset size mismatch\n");
        w->lightGridOffsets = NULL;
        w->lightGridData = NULL;
        return;
    }

    if (plPal->filelen != 768) {
        ri.Printf(PRINT_WARNING, "WARNING: light grid palette size mismatch\n");
        w->lightGridOffsets = NULL;
        w->lightGridData = NULL;
        return;
    }

    w->lightGridOffsets = ri.Hunk_Alloc(plOffsets->filelen, h_dontcare);
    for (i = 0; i < plOffsets->filelen / 2; i++) {
        w->lightGridOffsets[i] = LittleUnsignedShort(((short*)(fileBase + plOffsets->fileofs))[i]);
    }
    Com_Memcpy(w->lightGridPalette, fileBase + plPal->fileofs, sizeof(s_worldData.lightGridPalette));

    w->lightGridData = ri.Hunk_Alloc(plData->filelen, h_dontcare);
    Com_Memcpy(w->lightGridData, fileBase + plData->fileofs, plData->filelen);
}

/*
================
R_LoadStaticModelData
================
*/
void R_LoadStaticModelData(lump_t* lump) {
    int		i;
    byte* pDstColors;
    byte* pSrcColors;

    if (!lump->filelen) {
        s_worldData.numStaticModelData = 0;
        s_worldData.staticModelData = 0;
        return;
    }


    if (lump->filelen % (sizeof(byte) * 3)) {
        Com_Error(1, "R_LoadStaticModelData: funny lump size");
    }

    s_worldData.numStaticModelData = lump->filelen / (sizeof(byte) * 3);
    s_worldData.staticModelData = (byte*)ri.Hunk_Alloc(s_worldData.numStaticModelData * sizeof(color4ub_t), h_dontcare);

    pSrcColors = (byte*)(fileBase + lump->fileofs);
    pDstColors = s_worldData.staticModelData;

    for (i = 0; i < lump->filelen; i += sizeof(byte) * 3)
    { 
        // Colors are stored as integers
        pDstColors[0] = pSrcColors[0];
        pDstColors[1] = pSrcColors[1];
        pDstColors[2] = pSrcColors[2];
        pDstColors[3] = 0xFF;

        pSrcColors += sizeof(byte) * 3;
        pDstColors += sizeof(byte) * 4;
    }
}

/*
================
R_CopyStaticModel
================
*/
void R_CopyStaticModel(cStaticModel_t* pSM, cStaticModelUnpacked_t* pUnpackedSM) {
    pUnpackedSM->visCount = 0;
    pUnpackedSM->angles[0] = LittleFloat(pSM->angles[0]);
    pUnpackedSM->angles[1] = LittleFloat(pSM->angles[1]);
    pUnpackedSM->angles[2] = LittleFloat(pSM->angles[2]);
    pUnpackedSM->origin[0] = LittleFloat(pSM->origin[0]);
    pUnpackedSM->origin[1] = LittleFloat(pSM->origin[1]);
    pUnpackedSM->origin[2] = LittleFloat(pSM->origin[2]);
    pUnpackedSM->scale = LittleFloat(pSM->scale);
    pUnpackedSM->firstVertexData = LittleLong(pSM->firstVertexData) * sizeof(color4ub_t) / (sizeof(byte) * 3);
    pUnpackedSM->numVertexData = LittleLong(pSM->numVertexData);
    memcpy(pUnpackedSM->model, pSM->model, sizeof(pUnpackedSM->model));
}

/*
================
R_LoadStaticModelDefs
================
*/
void R_LoadStaticModelDefs(lump_t* lump, dheader_t* header) {
    int		i;
    int		numMap, numHedges;
    cStaticModel_t* in;
    cStaticModelUnpacked_t* out;

    if (lump->filelen % sizeof(cStaticModel_t)) {
        Com_Error(ERR_DROP, "R_LoadStaticModelDefs: funny lump size");
    }

    // Added in OPM: after the map's own, the leaves that stand along its hedge
    // walls (tr_hedges.c). The cgame and the server know nothing of them.
    numMap    = lump->filelen / sizeof(cStaticModel_t);
    numHedges = R_HedgesFind(fileBase, header, 4000 - numMap);

    if (!numMap && !numHedges) {
        s_worldData.numStaticModels = 0;
        s_worldData.staticModels = NULL;
        return;
    }

    s_worldData.numStaticModels = numMap + numHedges;
    s_worldData.staticModels = ri.Hunk_Alloc(s_worldData.numStaticModels * sizeof(cStaticModelUnpacked_t), h_dontcare);

    in = (cStaticModel_t*)(fileBase + lump->fileofs);
    out = s_worldData.staticModels;

    R_BeginModelSwaps();
    for (i = 0; i < numMap; in++, out++, i++) {
        R_CopyStaticModel(in, out);
        // (a big oak shown as a big oak's model, not a young one's blown up: tr_modelswaps.c)
        R_SwapStaticModel(out->model, sizeof(out->model), out->scale);
    }
    R_HedgesTake(out);
}

/*
================
R_LoadStaticModelIndexes
================
*/
void R_LoadStaticModelIndexes(lump_t* lump) {
    int i;
    unsigned short* in;
    cStaticModelUnpacked_t** out;

    if (lump->filelen % sizeof(short)) {
        Com_Error(ERR_DROP, "R_LoadStaticModelDefs: funny lump size");
    }

    s_worldData.numVisStaticModels = lump->filelen / sizeof(short);
    s_worldData.visStaticModels = ri.Hunk_Alloc(s_worldData.numVisStaticModels * sizeof(cStaticModelUnpacked_t*), h_dontcare);

    in = (unsigned short*)(fileBase + lump->fileofs);
    out = s_worldData.visStaticModels;

    for (i = 0; i < s_worldData.numVisStaticModels; in++, out++, i++) {
        unsigned short index = LittleUnsignedShort(*in);
        if (index >= s_worldData.numStaticModels) {
            // Added in OPM
            Com_Error(ERR_DROP, "R_LoadStaticModelIndexes: bad static model index %d", index);
        }

        *out = &s_worldData.staticModels[index];
    }
}

//=========================

/*
=================
R_SetupSunFromWorldspawn

ioq3 learns about the sun from a q3gl2_sun line in a sky shader. No MOH:AA map
has one, but every MOH:AA map describes its sun in worldspawn instead, through
suncolor/sunlight and sundirection, which R_Sphere_InitLights has already parsed
into s_sun. Bridging the two is what lets the cascaded shadow maps work on stock
maps without shipping modified assets.

A sky shader that does supply q3gl2_sun has already set tr.sunShadows, and wins.
=================
*/
static void R_SetupSunFromWorldspawn( void )
{
	if ( tr.sunShadows ) {
		// a q3gl2_sun line has already described the sun
		return;
	}

	if ( !s_sun.exists ) {
		return;
	}

	VectorCopy( s_sun.direction, tr.sunDirection );
	VectorNormalize( tr.sunDirection );

	// MOH:AA already bakes the sun into its lightmaps, so this pass must not add
	// a second helping of it. With r_sunlightMode 1 the shader multiplies lit
	// areas by sunCol and shadowed ones by sunShadowScale, so the useful setup
	// is sunCol == 1, leaving lit surfaces exactly as the lightmap had them and
	// only darkening what the sun cannot reach.
	//
	// RE_BeginScene computes sunCol as tr.sunLight * (1 << r_mapOverBrightBits) / 255,
	// so pick the intensity that lands on 1 while keeping the map's sun hue.
	{
		float maxChannel = Q_max( s_sun.color[0], Q_max( s_sun.color[1], s_sun.color[2] ) );
		float target     = 255.0f / (float)( 1 << r_mapOverBrightBits->integer );

		if ( maxChannel > 0.0f ) {
			VectorScale( s_sun.color, target / maxChannel, tr.sunLight );
		} else {
			VectorSet( tr.sunLight, target, target, target );
		}
	}

	if ( r_sunShadows->integer ) {
		tr.sunShadows = qtrue;

		// How much a shadowed surface is darkened. ioq3 takes this from the
		// q3gl2_sun line and defaults to 0.5, which suits a map whose lightmap
		// was built without the sun. MOH:AA's lightmaps already contain it, so
		// halving them again is far too strong; this only needs to suggest the
		// shadow, not create it.
		tr.sunShadowScale = r_sunShadowScale->value;
	}

	ri.Printf( PRINT_DEVELOPER, "Sun taken from worldspawn: dir %.2f %.2f %.2f, light %.1f %.1f %.1f%s\n",
		tr.sunDirection[0], tr.sunDirection[1], tr.sunDirection[2],
		tr.sunLight[0], tr.sunLight[1], tr.sunLight[2],
		tr.sunShadows ? ", casting shadows" : "" );
}

/*
=================
R_LoadStep

Added in OPM: with com_loadProfile on, how long each step of the world load
took, to go with the engine's load profile (which sees the renderer's world
load as one stage).
=================
*/
static int loadStepAt;

static void R_LoadStep( const char *step )
{
	static cvar_t *com_loadProfile;
	int            now = ri.Milliseconds();

	if ( !com_loadProfile ) {
		com_loadProfile = ri.Cvar_Get( "com_loadProfile", "0", 0 );
	}
	if ( step && com_loadProfile->integer && now - loadStepAt >= 50 ) {
		ri.Printf( PRINT_ALL, "LOADPROFILE_WORLD %5dms %s\n", now - loadStepAt, step );
	}
	loadStepAt = now;
}

/*
=================
RE_LoadWorldMap

Called directly from cgame
=================
*/

/*
=================
R_LoadSunProxy

Added in OPM. The world's solid brushes, every side of them, for the sun's
cascades (RB_DrawSunProxy). The compiler leaves out the sides against the
void, and the top of a building with nothing drawn above it had in the sun's
shadow only its ceiling's underside, a unit off a wall at the seam: the sun
lit a line along every seam where a wall on the void meets a ceiling. Left
out: brushes with a side of sky (the sky's own), see through or fence (the
sun comes through), and those nothing of is drawn (invisible walls).
=================
*/
#define SUNPROXY_MAX_POINTS 64

static int R_SunProxyClip(vec3_t *in, int n, const vec3_t normal, float dist, vec3_t *out)
{
	float d[SUNPROXY_MAX_POINTS + 1];
	int   i, o = 0;

	for (i = 0; i < n; i++) {
		d[i] = DotProduct(in[i], normal) - dist;
	}
	for (i = 0; i < n && o < SUNPROXY_MAX_POINTS - 1; i++) {
		const int j = (i + 1) % n;

		if (d[i] <= 0.01f) {
			VectorCopy(in[i], out[o]);
			o++;
		}
		if ((d[i] > 0.01f) != (d[j] > 0.01f)) {
			const float t = d[i] / (d[i] - d[j]);

			out[o][0] = in[i][0] + t * (in[j][0] - in[i][0]);
			out[o][1] = in[i][1] + t * (in[j][1] - in[i][1]);
			out[o][2] = in[i][2] + t * (in[j][2] - in[i][2]);
			o++;
		}
	}
	return o;
}

static void R_LoadSunProxy(lump_t *brushLump, lump_t *sideLump, lump_t *modelLump)
{
	const dbrush_t     *brushes = (const dbrush_t *)(fileBase + brushLump->fileofs);
	const dbrushside_t *sides   = (const dbrushside_t *)(fileBase + sideLump->fileofs);
	const dmodel_t     *models  = (const dmodel_t *)(fileBase + modelLump->fileofs);
	const int           numBrushes = brushLump->filelen / sizeof(dbrush_t);
	const int           numSides   = sideLump->filelen / sizeof(dbrushside_t);
	int                 first, count, b, s, k, maxVerts, numVerts = 0, used = 0;
	float              *verts;

	s_worldData.sunProxyVao   = 0;
	s_worldData.sunProxyVbo   = 0;
	s_worldData.sunProxyVerts = 0;
	if (!modelLump->filelen || !numBrushes || !numSides || !s_worldData.planes || !s_worldData.shaders) {
		return;
	}
	first = LittleLong(models[0].firstBrush);
	count = LittleLong(models[0].numBrushes);
	if (first < 0 || first + count > numBrushes) {
		return;
	}

	maxVerts = 0;
	for (b = first; b < first + count; b++) {
		const int n = LittleLong(brushes[b].numSides);
		// (a side is seldom cut to more than eight corners)
		maxVerts += Q_max(0, n) * 6 * 3;
	}
	maxVerts = Q_min(maxVerts, 2 * 1024 * 1024);
	verts    = ri.Malloc(sizeof(float) * 3 * maxVerts);

	for (b = first; b < first + count; b++) {
		const int firstSide = LittleLong(brushes[b].firstSide);
		const int n         = LittleLong(brushes[b].numSides);
		const int shaderNum = LittleLong(brushes[b].shaderNum);
		qboolean  keep, drawn = qfalse;

		if (shaderNum < 0 || shaderNum >= s_worldData.numShaders || firstSide < 0 || firstSide + n > numSides || n < 4) {
			continue;
		}
		keep = (s_worldData.shaders[shaderNum].contentFlags & CONTENTS_SOLID) ? qtrue : qfalse;
		for (s = 0; s < n && keep; s++) {
			const int sh = LittleLong(sides[firstSide + s].shaderNum);
			const dshader_t *ds;

			if (sh < 0 || sh >= s_worldData.numShaders) {
				continue;
			}
			ds = &s_worldData.shaders[sh];
			if ((ds->surfaceFlags & SURF_SKY) || (ds->contentFlags & (CONTENTS_TRANSLUCENT | CONTENTS_FENCE))) {
				keep = qfalse;
			}
			if (!(ds->surfaceFlags & SURF_NODRAW)) {
				drawn = qtrue;
			}
		}
		if (!keep || !drawn) {
			continue;
		}

		for (s = 0; s < n; s++) {
			const cplane_t *plane = &s_worldData.planes[LittleLong(sides[firstSide + s].planeNum)];
			vec3_t          a[SUNPROXY_MAX_POINTS], c[SUNPROXY_MAX_POINTS], up, right, org;
			int             np = 4, j;

			// a quad on the plane as large as the world, cut by the others
			PerpendicularVector(up, plane->normal);
			CrossProduct(plane->normal, up, right);
			VectorScale(plane->normal, plane->dist, org);
			VectorScale(up, 65536.0f, up);
			VectorScale(right, 65536.0f, right);
			VectorSubtract(org, right, a[0]);
			VectorAdd(a[0], up, a[0]);
			VectorAdd(org, right, a[1]);
			VectorAdd(a[1], up, a[1]);
			VectorAdd(org, right, a[2]);
			VectorSubtract(a[2], up, a[2]);
			VectorSubtract(org, right, a[3]);
			VectorSubtract(a[3], up, a[3]);

			for (j = 0; j < n && np >= 3; j++) {
				const cplane_t *cut;

				if (j == s) {
					continue;
				}
				cut = &s_worldData.planes[LittleLong(sides[firstSide + j].planeNum)];
				if (cut == plane) {
					continue;
				}
				np = R_SunProxyClip(a, np, cut->normal, cut->dist, c);
				Com_Memcpy(a, c, sizeof(vec3_t) * np);
			}
			for (k = 1; k + 1 < np && numVerts + 3 <= maxVerts; k++) {
				VectorCopy(a[0], &verts[numVerts * 3]);
				VectorCopy(a[k], &verts[(numVerts + 1) * 3]);
				VectorCopy(a[k + 1], &verts[(numVerts + 2) * 3]);
				numVerts += 3;
			}
		}
		used++;
	}

	if (numVerts) {
		R_BindNullVao();
		qglGenVertexArrays(1, &s_worldData.sunProxyVao);
		qglBindVertexArray(s_worldData.sunProxyVao);
		qglGenBuffers(1, &s_worldData.sunProxyVbo);
		qglBindBuffer(GL_ARRAY_BUFFER, s_worldData.sunProxyVbo);
		qglBufferData(GL_ARRAY_BUFFER, sizeof(float) * 3 * numVerts, verts, GL_STATIC_DRAW);
		qglEnableVertexAttribArray(ATTR_INDEX_POSITION);
		qglVertexAttribPointer(ATTR_INDEX_POSITION, 3, GL_FLOAT, GL_FALSE, sizeof(float) * 3, 0);
		qglBindVertexArray(0);
		qglBindBuffer(GL_ARRAY_BUFFER, 0);
		s_worldData.sunProxyVerts = numVerts;
	}
	ri.Free(verts);
	ri.Printf(PRINT_DEVELOPER, "the sun's brushes: %d of %d, %d triangles\n", used, count, numVerts / 3);
}

/*
=================
RB_DrawSunProxy

Added in OPM: the world's solid brushes into the sun cascade being drawn,
both sides, pushed r_sunShadowBrushes units from the sun
=================
*/
void RB_DrawSunProxy(void)
{
	mat4_t mvp;
	vec4_t push;

	if (!tr.world || !tr.world->sunProxyVerts || r_sunShadowBrushes->value <= 0 || !tr.sunProxyShader.program) {
		return;
	}
	Mat4Multiply(backEnd.viewParms.projectionMatrix, backEnd.viewParms.world.modelMatrix, mvp);
	VectorNormalize2(backEnd.refdef.sunDir, push);
	VectorScale(push, r_sunShadowBrushes->value, push);
	push[3] = 0;

	GL_State(GLS_DEPTHMASK_TRUE);
	GL_Cull(CT_TWO_SIDED);
	GLSL_BindProgram(&tr.sunProxyShader);
	GLSL_SetUniformMat4(&tr.sunProxyShader, UNIFORM_MODELVIEWPROJECTIONMATRIX, mvp);
	GLSL_SetUniformVec4(&tr.sunProxyShader, UNIFORM_SUNPROXYPUSH, push);
	R_BindNullVao();
	qglBindVertexArray(tr.world->sunProxyVao);
	qglDrawArrays(GL_TRIANGLES, 0, tr.world->sunProxyVerts);
	qglBindVertexArray(0);
	backEnd.pc.c_staticVaoDraws++;
}

void RE_LoadWorldMap( const char *name ) {
	int			i;
	dheader_t	*header;
	union {
		byte *b;
		void *v;
	} buffer;
	byte		*startMarker;

	if ( tr.worldMapLoaded ) {
		ri.Error( ERR_DROP, "ERROR: attempted to redundantly load world map" );
	}

	// Added in OPM: the step timer starts here (com_loadProfile)
	R_LoadStep( NULL );

	// set default map light scale
	tr.sunShadowScale = 0.5f;

	// set default sun direction to be used if it isn't
	// overridden by a shader
	tr.sunDirection[0] = 0.45f;
	tr.sunDirection[1] = 0.3f;
	tr.sunDirection[2] = 0.9f;

	VectorNormalize( tr.sunDirection );

	// set default autoexposure settings
	tr.autoExposureMinMax[0] = -2.0f;
	tr.autoExposureMinMax[1] = 2.0f;

	// set default tone mapping settings
	tr.toneMinAvgMaxLevel[0] = -8.0f;
	tr.toneMinAvgMaxLevel[1] = -2.0f;
	tr.toneMinAvgMaxLevel[2] = 0.0f;

	// reset last cascade sun direction so last shadow cascade is rerendered
	VectorClear(tr.lastCascadeSunDirection);

	//
	// OPENMOHAA-specific stuff
	//=========================
	// The renderer is not restarted between maps, so the previous map's sun
	// would otherwise carry over. A leftover tr.sunShadows makes
	// R_SetupSunFromWorldspawn think a sky shader already set the sun, and it
	// skips the new map's worldspawn sun, which leaves the shadows cast from
	// the default direction above. The cascade 2 cache would also hand back a
	// depth map of the old map's geometry.
	tr.sunShadows = qfalse;
	VectorClear(tr.sunLight);
	R_AtmosNewWorld();
	tr.haveCascade2Cache = qfalse;
	memset(tr.haveCascadeKept, 0, sizeof(tr.haveCascadeKept));

	R_FreeWorldImages();
	//=========================

	tr.worldMapLoaded = qtrue;

	// load it
    ri.FS_ReadFile( name, &buffer.v );
	if ( !buffer.b ) {
		ri.Error (ERR_DROP, "RE_LoadWorldMap: %s not found", name);
	}

	// clear tr.world so if the level fails to load, the next
	// try will not look at the partially loaded version
	tr.world = NULL;

	Com_Memset( &s_worldData, 0, sizeof( s_worldData ) );
	Q_strncpyz( s_worldData.name, name, sizeof( s_worldData.name ) );

	Q_strncpyz( s_worldData.baseName, COM_SkipPath( s_worldData.name ), sizeof( s_worldData.name ) );
	COM_StripExtension(s_worldData.baseName, s_worldData.baseName, sizeof(s_worldData.baseName));

	startMarker = ri.Hunk_Alloc(0, h_low);
	c_gridVerts = 0;

	header = (dheader_t *)buffer.b;
	fileBase = (byte *)header;

	i = LittleLong (header->version);
#if 0
	if ( i != BSP_VERSION ) {
		ri.Error (ERR_DROP, "RE_LoadWorldMap: %s has wrong version number (%i should be %i)", 
			name, i, BSP_VERSION);
	}
#endif
	//
	// OPENMOHAA-specific stuff
	//=========================
    if (i < BSP_MIN_VERSION || i > BSP_MAX_VERSION) {
        ri.Error(ERR_DROP, "RE_LoadWorldMap: %s has wrong version number (%i should be between %i and %i)",
            name, i, BSP_MIN_VERSION, BSP_MAX_VERSION);
    }
    //=========================

	// swap all the lumps
	for (i=0 ; i<sizeof(dheader_t)/4 ; i++) {
		((int *)header)[i] = LittleLong ( ((int *)header)[i]);
	}

	//
	// OPENMOHAA-specific stuff
	//=========================
    map_version = header->version;
    //=========================

	// load into heap
#if 0
	R_LoadEntities( &header->lumps[LUMP_ENTITIES] );
	R_LoadStep( "R_LoadEntities" );
	R_LoadShaders( &header->lumps[LUMP_SHADERS] );
	R_LoadStep( "R_LoadShaders" );
	R_LoadLightmaps( &header->lumps[LUMP_LIGHTMAPS], &header->lumps[LUMP_SURFACES] );
	R_LoadStep( "R_LoadLightmaps" );
	R_LoadPlanes (&header->lumps[LUMP_PLANES]);
	//R_LoadFogs( &header->lumps[LUMP_FOGS], &header->lumps[LUMP_BRUSHES], &header->lumps[LUMP_BRUSHSIDES] );
	R_LoadSurfaces( &header->lumps[LUMP_SURFACES], &header->lumps[LUMP_DRAWVERTS], &header->lumps[LUMP_DRAWINDEXES] );
	R_LoadStep( "R_LoadSurfaces" );
	R_LoadMarksurfaces (&header->lumps[LUMP_LEAFSURFACES]);
	R_LoadNodesAndLeafs (&header->lumps[LUMP_NODES], &header->lumps[LUMP_LEAFS]);
	R_LoadSubmodels (&header->lumps[LUMP_MODELS]);
	R_LoadVisibility( &header->lumps[LUMP_VISIBILITY] );
	R_LoadStep( "R_LoadVisibility" );
	R_LoadLightGrid( &header->lumps[LUMP_LIGHTGRID] );
#endif

	//
	// OPENMOHAA-specific stuff
	//=========================
	_R(53);
    _R(54);
    R_LoadShaders(Q_GetLumpByVersion(header, LUMP_SHADERS));
    R_LoadStep( "R_LoadShaders" );
    _R(55);
    _R(56);
    R_LoadPlanes(Q_GetLumpByVersion(header, LUMP_PLANES));
    R_LoadStep( "R_LoadPlanes" );
    _R(57);
    _R(58);
    _R(59);
    R_LoadLightmaps(Q_GetLumpByVersion(header, LUMP_LIGHTMAPS), Q_GetLumpByVersion(header, LUMP_SURFACES));
    R_LoadStep( "R_LoadLightmaps" );
    _R(60);
    _R(61);
    _R(62);
    _R(63);
    _R(64);
    R_LoadSurfaces(Q_GetLumpByVersion(header, LUMP_SURFACES), Q_GetLumpByVersion(header, LUMP_DRAWVERTS), Q_GetLumpByVersion(header, LUMP_DRAWINDEXES));
    R_LoadStep( "R_LoadSurfaces" );
    _R(65);
    _R(66);
    _R(67);
    _R(68);
    _R(69);
    R_LoadMarksurfaces(Q_GetLumpByVersion(header, LUMP_LEAFSURFACES));
    R_LoadStep( "R_LoadMarksurfaces" );
    _R(70);
    _R(71);
    _R(72);
    _R(73);
    if (header->version > BSP_BETA_VERSION) {
        R_LoadNodesAndLeafs(Q_GetLumpByVersion(header, LUMP_NODES), Q_GetLumpByVersion(header, LUMP_LEAFS));
        R_LoadStep( "R_LoadNodesAndLeafs" );
    } else {
        R_LoadNodesAndLeafsOld(Q_GetLumpByVersion(header, LUMP_NODES), Q_GetLumpByVersion(header, LUMP_LEAFS));
        R_LoadStep( "R_LoadNodesAndLeafsOld" );
    }
    _R(74);
    _R(75);
    _R(76);
    numFogs = 0;
    _R(77);
    R_LoadSubmodels(Q_GetLumpByVersion(header, LUMP_MODELS));
    R_LoadStep( "R_LoadSubmodels" );
    // Added in OPM: the world's solid brushes, for the sun's cascades
    R_LoadSunProxy(Q_GetLumpByVersion(header, LUMP_BRUSHES), Q_GetLumpByVersion(header, LUMP_BRUSHSIDES), Q_GetLumpByVersion(header, LUMP_MODELS));
    _R(78);
    _R(79);
    _R(80);
    R_LoadVisibility(Q_GetLumpByVersion(header, LUMP_VISIBILITY));
    R_LoadStep( "R_LoadVisibility" );
    _R(81);
    _R(82);
    _R(83);
    _R(84);
    _R(85);
    R_LoadLightGrid2(Q_GetLumpByVersion(header, LUMP_LIGHTGRIDPALETTE), Q_GetLumpByVersion(header, LUMP_LIGHTGRIDOFFSETS), Q_GetLumpByVersion(header, LUMP_LIGHTGRIDDATA));
    R_LoadStep( "R_LoadLightGrid2" );
    _R(86);
    _R(87);
    _R(88);
    _R(89);
    _R(90);
    R_LoadSphereLights(Q_GetLumpByVersion(header, LUMP_SPHERELIGHTS));
    R_LoadStep( "R_LoadSphereLights" );
    _R(91);
    _R(92);
    _R(93);
    R_LoadSphereLightVis(Q_GetLumpByVersion(header, LUMP_SPHERELIGHTVIS));
    R_LoadStep( "R_LoadSphereLightVis" );
    _R(94);
    _R(95);
    _R(96);
    R_LoadTerrain(Q_GetLumpByVersion(header, LUMP_TERRAIN));
    R_LoadStep( "R_LoadTerrain" );
    _R(97);
    _R(98);
    _R(99);
    R_LoadTerrainIndexes(Q_GetLumpByVersion(header, LUMP_TERRAININDEXES));
    R_LoadStep( "R_LoadTerrainIndexes" );
    _R(100);
    _R(101);
    if (header->version > BSP_BETA_VERSION)
    {
        _R(102);
        R_LoadStaticModelData(Q_GetLumpByVersion(header, LUMP_STATICMODELDATA));
        R_LoadStep( "R_LoadStaticModelData" );
        _R(103);
        _R(104);
        _R(105);
        R_LoadStaticModelDefs(Q_GetLumpByVersion(header, LUMP_STATICMODELDEF), header);
        R_LoadStep( "R_LoadStaticModelDefs" );
        _R(106);
        _R(107);
        _R(108);
        R_LoadStaticModelIndexes(Q_GetLumpByVersion(header, LUMP_STATICMODELINDEXES));
        R_LoadStep( "R_LoadStaticModelIndexes" );
        _R(109);
        _R(110);
    }
    else
    {
        g_nStaticModelData = 0;
        g_nStaticModels = 0;
        g_nStaticModelIndices = 0;
    }

    ri.UI_LoadResource("*111");
    R_Sphere_InitLights();
    R_LoadStep( "R_Sphere_InitLights" );
    R_SetupSunFromWorldspawn();
    R_LoadStep( "R_SetupSunFromWorldspawn" );
	//=========================

	// determine vertex light directions
	R_CalcVertexLightDirs();
	R_LoadStep( "R_CalcVertexLightDirs" );

	// determine which parts of the map are in sunlight
	if (0)
	{
		world_t	*w;
		uint8_t *primaryLightGrid, *data;
		int lightGridSize;
		int j;

		w = &s_worldData;

		lightGridSize = w->lightGridBounds[0] * w->lightGridBounds[1] * w->lightGridBounds[2];
		primaryLightGrid = ri.Malloc(lightGridSize * sizeof(*primaryLightGrid));

		memset(primaryLightGrid, 0, lightGridSize * sizeof(*primaryLightGrid));

		data = w->lightGridData;
		for (j = 0; j < lightGridSize; j++, data += 8)
		{
			int lat, lng;
			vec3_t gridLightDir, gridLightCol;

			// skip samples in wall
			if (!(data[0]+data[1]+data[2]+data[3]+data[4]+data[5]) )
				continue;

			gridLightCol[0] = ByteToFloat(data[3]);
			gridLightCol[1] = ByteToFloat(data[4]);
			gridLightCol[2] = ByteToFloat(data[5]);
			(void)gridLightCol; // Suppress unused-but-set-variable warning

			lat = data[7];
			lng = data[6];
			lat *= (FUNCTABLE_SIZE/256);
			lng *= (FUNCTABLE_SIZE/256);

			// decode X as cos( lat ) * sin( long )
			// decode Y as sin( lat ) * sin( long )
			// decode Z as cos( long )

			gridLightDir[0] = tr.sinTable[(lat+(FUNCTABLE_SIZE/4))&FUNCTABLE_MASK] * tr.sinTable[lng];
			gridLightDir[1] = tr.sinTable[lat] * tr.sinTable[lng];
			gridLightDir[2] = tr.sinTable[(lng+(FUNCTABLE_SIZE/4))&FUNCTABLE_MASK];

			// FIXME: magic number for determining if light direction is close enough to sunlight
			if (DotProduct(gridLightDir, tr.sunDirection) > 0.75f)
			{
				primaryLightGrid[j] = 1;
			}
			else
			{
				primaryLightGrid[j] = 255;
			}
		}

		if (0)
		{
			int k;
			byte *buf = ri.Malloc(w->lightGridBounds[0] * w->lightGridBounds[1] * 3 + 18);
			byte *out;
			uint8_t *in;
			char fileName[MAX_QPATH];
			
			Com_Memset (buf, 0, 18);
			buf[2] = 2;		// uncompressed type
			buf[12] = w->lightGridBounds[0] & 255;
			buf[13] = w->lightGridBounds[0] >> 8;
			buf[14] = w->lightGridBounds[1] & 255;
			buf[15] = w->lightGridBounds[1] >> 8;
			buf[16] = 24;	// pixel size

			in = primaryLightGrid;
			for (k = 0; k < w->lightGridBounds[2]; k++)
			{
				int l;

				sprintf(fileName, "primarylg%d.tga", k);

				out = buf + 18;
				for (l = 0; l < w->lightGridBounds[0] * w->lightGridBounds[1]; l++)
				{
					if (*in == 1)
					{
						*out++ = 255;
						*out++ = 255;
						*out++ = 255;
					}
					else if (*in == 255)
					{
						*out++ = 64;
						*out++ = 64;
						*out++ = 64;
					}
					else
					{
						*out++ = 0;
						*out++ = 0;
						*out++ = 0;
					}
					in++;
				}

				ri.FS_WriteFile(fileName, buf, w->lightGridBounds[0] * w->lightGridBounds[1] * 3 + 18);
			}

			ri.Free(buf);
		}

		for (j = 0; j < w->numWorldSurfaces; j++)
		{
			msurface_t *surf = w->surfaces + j;
			cullinfo_t *ci = &surf->cullinfo;

			if(ci->type & CULLINFO_PLANE)
			{
				if (DotProduct(ci->plane.normal, tr.sunDirection) <= 0.0f)
				{
					//ri.Printf(PRINT_ALL, "surface %d is not oriented towards sunlight\n", i);
					continue;
				}
			}

			if(ci->type & CULLINFO_BOX)
			{
				int ibounds[2][3], x, y, z, goodSamples, numSamples;
				vec3_t lightOrigin;

				VectorSubtract( ci->bounds[0], w->lightGridOrigin, lightOrigin );

				ibounds[0][0] = floor(lightOrigin[0] * w->lightGridInverseSize[0]);
				ibounds[0][1] = floor(lightOrigin[1] * w->lightGridInverseSize[1]);
				ibounds[0][2] = floor(lightOrigin[2] * w->lightGridInverseSize[2]);

				VectorSubtract( ci->bounds[1], w->lightGridOrigin, lightOrigin );

				ibounds[1][0] = ceil(lightOrigin[0] * w->lightGridInverseSize[0]);
				ibounds[1][1] = ceil(lightOrigin[1] * w->lightGridInverseSize[1]);
				ibounds[1][2] = ceil(lightOrigin[2] * w->lightGridInverseSize[2]);

				ibounds[0][0] = CLAMP(ibounds[0][0], 0, w->lightGridSize[0]);
				ibounds[0][1] = CLAMP(ibounds[0][1], 0, w->lightGridSize[1]);
				ibounds[0][2] = CLAMP(ibounds[0][2], 0, w->lightGridSize[2]);

				ibounds[1][0] = CLAMP(ibounds[1][0], 0, w->lightGridSize[0]);
				ibounds[1][1] = CLAMP(ibounds[1][1], 0, w->lightGridSize[1]);
				ibounds[1][2] = CLAMP(ibounds[1][2], 0, w->lightGridSize[2]);

				/*
				ri.Printf(PRINT_ALL, "surf %d bounds (%f %f %f)-(%f %f %f) ibounds (%d %d %d)-(%d %d %d)\n", i,
					ci->bounds[0][0], ci->bounds[0][1], ci->bounds[0][2],
					ci->bounds[1][0], ci->bounds[1][1], ci->bounds[1][2],
					ibounds[0][0], ibounds[0][1], ibounds[0][2],
					ibounds[1][0], ibounds[1][1], ibounds[1][2]);
				*/

				goodSamples = 0;
				numSamples = 0;
				for (x = ibounds[0][0]; x <= ibounds[1][0]; x++)
				{
					for (y = ibounds[0][1]; y <= ibounds[1][1]; y++)
					{
						for (z = ibounds[0][2]; z <= ibounds[1][2]; z++)
						{
							uint8_t primaryLight = primaryLightGrid[x * 8 + y * 8 * w->lightGridBounds[0] + z * 8 * w->lightGridBounds[0] * w->lightGridBounds[2]];

							if (primaryLight == 0)
								continue;

							numSamples++;

							if (primaryLight == 1)
								goodSamples++;
						}
					}
				}

				// FIXME: magic number for determining whether object is mostly in sunlight
				if (goodSamples > numSamples * 0.75f)
				{
					//ri.Printf(PRINT_ALL, "surface %d is in sunlight\n", i);
					//surf->primaryLight = 1;
				}
			}
		}

		ri.Free(primaryLightGrid);
	}

	// load cubemaps
	if (r_cubeMapping->integer)
	{
		// Try loading an env.json file first
		R_LoadEnvironmentJson(s_worldData.baseName);

		if (!tr.numCubemaps)
		{
			R_LoadCubemapEntities("misc_cubemap");
		}

		// Removed in OPM: deathmatch spawn points as cubemaps, at the
		// floor; they are among R_PlaceEnvProbes's places
	}

	s_worldData.dataSize = (byte *)ri.Hunk_Alloc(0, h_low) - startMarker;

	// only set tr.world now that we know the entire level has loaded properly
	tr.world = &s_worldData;

	// make sure the VAO glState entry is safe
	R_BindNullVao();

	// Added in OPM: a single player map has none of those: placed in its
	// rooms (R_PlaceEnvProbes), and each surface takes one in its own room
	if (r_cubeMapping->integer && glRefConfig.framebufferObject)
	{
		if (!tr.numCubemaps)
			R_PlaceEnvProbes(Q_GetLumpByVersion(header, LUMP_ENTITIES));
			R_LoadStep( "R_PlaceEnvProbes" );
		if (tr.numCubemaps)
			R_AssignCubemapsToWorldSurfaces();
			R_LoadStep( "R_AssignCubemapsToWorldSurfaces" );
	}

	// Added in OPM
	//  From the file as it is, before the lightmaps went into atlases.
	//  The atmosphere first: it says what the ground cover grows.
	R_AtmosLoadWorld(s_worldData.baseName);
	R_GroundCoverLoadWorld(fileBase, header);
	R_LoadStep( "R_GroundCoverLoadWorld" );
	R_WaterLoadWorld(s_worldData.baseName);
	R_LoadStep( "R_WaterLoadWorld" );
	R_FogLoadWorld(s_worldData.baseName);
	R_LoadStep( "R_FogLoadWorld" );

    ri.FS_FreeFile( buffer.v );

	//
	// OPENMOHAA-specific stuff
	//=========================
    ri.UI_LoadResource("*112");
    R_InitTerrain();
    R_LoadStep( "R_InitTerrain" );
    ri.UI_LoadResource("*113");
    R_InitStaticModels();
    R_LoadStep( "R_InitStaticModels" );

	// Render or load all cubemaps
	// Moved in OPM: after the terrain and the static models, which they
	// show, and before the realtime lights: they hold the map's own light
	if (r_cubeMapping->integer && tr.numCubemaps && glRefConfig.framebufferObject)
	{
		R_LoadCubemaps();
		R_LoadStep( "R_LoadCubemaps" );
		R_RenderMissingCubemaps();
		R_LoadStep( "R_RenderMissingCubemaps" );
	}

    // Added in OPM
    //  After the sun (R_Sphere_InitLights) and the static models.
    R_RtLoadWorld();
    R_LoadStep( "R_RtLoadWorld" );
    ri.UI_LoadResource("*114");
    R_LevelMarksLoad(name);
    R_LoadStep( "R_LevelMarksLoad" );
    ri.UI_LoadResource("*115");
    R_VisDebugLoad(name);
    R_LoadStep( "R_VisDebugLoad" );
    ri.UI_LoadResource("*116");
    //=========================
}

//
// OPENMOHAA-specific stuff
//

/*
=================
RE_MapVersion

=================
*/
int RE_MapVersion(void)
{
	return map_version;
}

/*
=================
RE_PrintBSPFileSizes

=================
*/
void RE_PrintBSPFileSizes(void)
{
  ri.Printf(PRINT_ALL, "%s: %i\n", s_worldData.name, map_length);
  ri.Printf(PRINT_ALL, "%6i   models                %7i\n", nummodels, 40 * nummodels);
  ri.Printf(PRINT_ALL, "%6i   shaders               %7i\n", numShaders, 140 * numShaders);
  ri.Printf(PRINT_ALL, "%6i   brushes               %7i\n", numbrushes, 12 * numbrushes);
  ri.Printf(PRINT_ALL, "%6i   brushsides            %7i\n", numbrushsides, 12 * numbrushsides);
  ri.Printf(PRINT_ALL, "%6i   fogs                  %7i\n", numFogs, 72 * numFogs);
  ri.Printf(PRINT_ALL, "%6i   planes                %7i\n", numplanes, 16 * numplanes);
  ri.Printf(PRINT_ALL, "%6i   nodes                 %7i\n", numnodes, 36 * numnodes);
  ri.Printf(PRINT_ALL, "%6i   leafs                 %7i\n", numleafs, numleafs << 6);
  ri.Printf(PRINT_ALL, "%6i   leafsurfaces          %7i\n", numleafsurfaces, 4 * numleafsurfaces);
  ri.Printf(PRINT_ALL, "%6i   drawverts             %7i\n", numDrawVerts, 44 * numDrawVerts);
  ri.Printf(PRINT_ALL, "%6i   drawindexes           %7i\n", numDrawIndexes, 4 * numDrawIndexes);
  ri.Printf(PRINT_ALL, "%6i   drawsurfaces          %7i\n", numDrawSurfaces, 108 * numDrawSurfaces);
  ri.Printf(PRINT_ALL, "%6i   lightdefs             %7i\n", numLightDefs, 52 * numLightDefs);
  ri.Printf(PRINT_ALL, "%6i   lightmaps             %7i\n", numLightBytes / 49152, numLightBytes);
  ri.Printf(PRINT_ALL, "         visibility            %7i\n", numVisBytes);
  ri.Printf(PRINT_ALL, "%6i   entitylights          %7i\n", numSLights, 56 * numSLights);
  ri.Printf(PRINT_ALL, "         entitylightvis        %7i\n", entLightVisSize);
  ri.Printf(PRINT_ALL, "         light grid palette    %7i\n", g_iGridPaletteBytes);
  ri.Printf(PRINT_ALL, "%6i   light grid offsets    %7i\n", g_iGridOffsets, 2 * g_iGridOffsets);
  ri.Printf(PRINT_ALL, "         light grid data       %7i\n", g_iGridDataSize);
  ri.Printf(PRINT_ALL, "%6i   terrain               %7i\n", g_nTerraPatches, 388 * g_nTerraPatches);
  ri.Printf(PRINT_ALL, "%6i   terrain indexes       %7i\n", g_nTerPatchIndices, 2 * g_nTerPatchIndices);
  ri.Printf(PRINT_ALL, "         static model data     %7i\n", g_nStaticModelData);
  ri.Printf(PRINT_ALL, "%6i   static models defs    %7i\n", g_nStaticModels, 164 * g_nStaticModels);
  ri.Printf(PRINT_ALL, "         static model indexes  %7i\n", g_nStaticModelIndices);
}

/*
=================
R_ClearWorld

Set the world to NULL to prevent anyone from accessing
freed world data
=================
*/
void R_ClearWorld(void) {
    // Added in OPM
    R_RtFreeWorld();
    R_GroundCoverFree();
    // the models they were of go with the level
    R_SkelPosesClear();

    if (tr.world) {
        if (tr.world->shaders) {
            ri.Hunk_FreeTempMemory(tr.world->shaders);
        }
        if (tr.world->bmodels) {
            ri.Hunk_FreeTempMemory(tr.world->bmodels);
        }
        if (tr.world->planes) {
            ri.Hunk_FreeTempMemory(tr.world->planes);
        }
        if (tr.world->nodes) {
            ri.Hunk_FreeTempMemory(tr.world->nodes);
        }
        if (tr.world->surfaces) {
            ri.Hunk_FreeTempMemory(tr.world->surfaces);
        }
        if (tr.world->surfacesViewCount) {
            ri.Hunk_FreeTempMemory(tr.world->surfacesViewCount);
        }
        if (tr.world->surfacesDlightBits) {
            ri.Hunk_FreeTempMemory(tr.world->surfacesDlightBits);
        }
        if (tr.world->surfacesPshadowBits) {
            ri.Hunk_FreeTempMemory(tr.world->surfacesPshadowBits);
        }
        if (tr.world->surfacesRtBits) {
            ri.Hunk_FreeTempMemory(tr.world->surfacesRtBits);
        }
        if (tr.world->marksurfaces) {
            ri.Hunk_FreeTempMemory(tr.world->marksurfaces);
        }
        if (tr.world->fogs) {
            ri.Hunk_FreeTempMemory(tr.world->fogs);
        }
        if (tr.world->lightGridData) {
            ri.Hunk_FreeTempMemory(tr.world->lightGridData);
        }
        if (tr.world->lightGrid16) {
            ri.Hunk_FreeTempMemory(tr.world->lightGrid16);
        }
        if (tr.world->vis) {
            ri.Hunk_FreeTempMemory(tr.world->vis);
        }
        if (tr.world->entityString) {
            ri.Hunk_FreeTempMemory(tr.world->entityString);
        }
        if (tr.world->lightGridOffsets) {
            ri.Hunk_FreeTempMemory(tr.world->lightGridOffsets);
        }
        if (tr.world->terraPatches) {
            ri.Hunk_FreeTempMemory(tr.world->terraPatches);
        }
        if (tr.world->visTerraPatches) {
            ri.Hunk_FreeTempMemory(tr.world->visTerraPatches);
        }
        if (tr.world->staticModelData) {
            ri.Hunk_FreeTempMemory(tr.world->staticModelData);
        }
        if (tr.world->staticModels) {
            ri.Hunk_FreeTempMemory(tr.world->staticModels);
        }
        if (tr.world->visStaticModels) {
            ri.Hunk_FreeTempMemory(tr.world->visStaticModels);
        }
    }

    tr.world          = NULL;
    tr.worldMapLoaded = qfalse;
}
