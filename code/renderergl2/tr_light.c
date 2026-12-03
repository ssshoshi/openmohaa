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
// tr_light.c

#include "tr_local.h"

#define	DLIGHT_AT_RADIUS		16
// at the edge of a dlight's influence, this amount of light will be added

#define	DLIGHT_MINIMUM_RADIUS	16		
// never calculate a range less than this to prevent huge light numbers


/*
===============
R_TransformDlights

Transforms the origins of an array of dlights.
Used by both the front end (for DlightBmodel) and
the back end (before doing the lighting calculation)
===============
*/
void R_TransformDlights( int count, dlight_t *dl, orientationr_t *or) {
	int		i;
	vec3_t	temp;

	for ( i = 0 ; i < count ; i++, dl++ ) {
		VectorSubtract( dl->origin, or->origin, temp );
		dl->transformed[0] = DotProduct( temp, or->axis[0] );
		dl->transformed[1] = DotProduct( temp, or->axis[1] );
		dl->transformed[2] = DotProduct( temp, or->axis[2] );
	}
}

/*
=============
R_DlightBmodel

Determine which dynamic lights may effect this bmodel
=============
*/
void R_DlightBmodel( bmodel_t *bmodel ) {
	int			i, j;
	dlight_t	*dl;
	int			mask;
	msurface_t	*surf;

	// transform all the lights
	R_TransformDlights( tr.refdef.num_dlights, tr.refdef.dlights, &tr.ori );

	mask = 0;
	for ( i=0 ; i<tr.refdef.num_dlights ; i++ ) {
		dl = &tr.refdef.dlights[i];

		// see if the point is close enough to the bounds to matter
		for ( j = 0 ; j < 3 ; j++ ) {
			if ( dl->transformed[j] - bmodel->bounds[1][j] > dl->radius ) {
				break;
			}
			if ( bmodel->bounds[0][j] - dl->transformed[j] > dl->radius ) {
				break;
			}
		}
		if ( j < 3 ) {
			continue;
		}

		// we need to check this light
		mask |= 1 << i;
	}

	tr.currentEntity->needDlights = (mask != 0);

	// set the dlight bits in all the surfaces
	for ( i = 0 ; i < bmodel->numSurfaces ; i++ ) {
		// Added in OPM: a model of detached world surfaces lists them.
		surf = tr.world->surfaces + ( bmodel->surfaceList ? bmodel->surfaceList[i] : bmodel->firstSurface + i );

		switch(*surf->data)
		{
			case SF_FACE:
			case SF_GRID:
			case SF_TRIANGLES:
				((srfBspSurface_t *)surf->data)->dlightBits = mask;
				break;

			default:
				break;
		}
	}
}


/*
=============================================================================

LIGHT SAMPLING

=============================================================================
*/

extern	cvar_t	*r_ambientScale;
extern	cvar_t	*r_directedScale;
extern	cvar_t	*r_debugLight;

/*
=================
R_SetupEntityLightingGrid

=================
*/
#if 0
static void R_SetupEntityLightingGrid( trRefEntity_t *ent, world_t *world ) {
	vec3_t	lightOrigin;
	int		pos[3];
	int		i, j;
	byte	*gridData;
	float	frac[3];
	int		gridStep[3];
	vec3_t	direction;
	float	totalFactor;

	if ( ent->e.renderfx & RF_LIGHTING_ORIGIN ) {
		// separate lightOrigins are needed so an object that is
		// sinking into the ground can still be lit, and so
		// multi-part models can be lit identically
		VectorCopy( ent->e.lightingOrigin, lightOrigin );
	} else {
		VectorCopy( ent->e.origin, lightOrigin );
	}

	VectorSubtract( lightOrigin, world->lightGridOrigin, lightOrigin );
	for ( i = 0 ; i < 3 ; i++ ) {
		float	v;

		v = lightOrigin[i]*world->lightGridInverseSize[i];
		pos[i] = floor( v );
		frac[i] = v - pos[i];
		if ( pos[i] < 0 ) {
			pos[i] = 0;
		} else if ( pos[i] > world->lightGridBounds[i] - 1 ) {
			pos[i] = world->lightGridBounds[i] - 1;
		}
	}

	VectorClear( ent->ambientLight );
	VectorClear( ent->directedLight );
	VectorClear( direction );

	assert( world->lightGridData ); // NULL with -nolight maps

	// trilerp the light value
	gridStep[0] = 8;
	gridStep[1] = 8 * world->lightGridBounds[0];
	gridStep[2] = 8 * world->lightGridBounds[0] * world->lightGridBounds[1];
	gridData = world->lightGridData + pos[0] * gridStep[0]
		+ pos[1] * gridStep[1] + pos[2] * gridStep[2];

	totalFactor = 0;
	for ( i = 0 ; i < 8 ; i++ ) {
		float	factor;
		byte	*data;
		int		lat, lng;
		vec3_t	normal;
		#if idppc
		float d0, d1, d2, d3, d4, d5;
		#endif
		factor = 1.0;
		data = gridData;
		for ( j = 0 ; j < 3 ; j++ ) {
			if ( i & (1<<j) ) {
				if ( pos[j] + 1 > world->lightGridBounds[j] - 1 ) {
					break; // ignore values outside lightgrid
				}
				factor *= frac[j];
				data += gridStep[j];
			} else {
				factor *= (1.0f - frac[j]);
			}
		}

		if ( j != 3 ) {
			continue;
		}

		if (world->lightGrid16)
		{
			uint16_t *data16 = world->lightGrid16 + (int)(data - world->lightGridData) / 8 * 6;
			if (!(data16[0]+data16[1]+data16[2]+data16[3]+data16[4]+data16[5])) {
				continue;	// ignore samples in walls
			}
		}
		else
		{
			if (!(data[0]+data[1]+data[2]+data[3]+data[4]+data[5]) ) {
				continue;	// ignore samples in walls
			}
		}
		totalFactor += factor;
		#if idppc
		d0 = data[0]; d1 = data[1]; d2 = data[2];
		d3 = data[3]; d4 = data[4]; d5 = data[5];

		ent->ambientLight[0] += factor * d0;
		ent->ambientLight[1] += factor * d1;
		ent->ambientLight[2] += factor * d2;

		ent->directedLight[0] += factor * d3;
		ent->directedLight[1] += factor * d4;
		ent->directedLight[2] += factor * d5;
		#else
		if (world->lightGrid16)
		{
			// FIXME: this is hideous
			uint16_t *data16 = world->lightGrid16 + (int)(data - world->lightGridData) / 8 * 6;

			ent->ambientLight[0] += factor * data16[0] / 257.0f;
			ent->ambientLight[1] += factor * data16[1] / 257.0f;
			ent->ambientLight[2] += factor * data16[2] / 257.0f;

			ent->directedLight[0] += factor * data16[3] / 257.0f;
			ent->directedLight[1] += factor * data16[4] / 257.0f;
			ent->directedLight[2] += factor * data16[5] / 257.0f;
		}
		else
		{
			ent->ambientLight[0] += factor * data[0];
			ent->ambientLight[1] += factor * data[1];
			ent->ambientLight[2] += factor * data[2];

			ent->directedLight[0] += factor * data[3];
			ent->directedLight[1] += factor * data[4];
			ent->directedLight[2] += factor * data[5];
		}
		#endif
		lat = data[7];
		lng = data[6];
		lat *= (FUNCTABLE_SIZE/256);
		lng *= (FUNCTABLE_SIZE/256);

		// decode X as cos( lat ) * sin( long )
		// decode Y as sin( lat ) * sin( long )
		// decode Z as cos( long )

		normal[0] = tr.sinTable[(lat+(FUNCTABLE_SIZE/4))&FUNCTABLE_MASK] * tr.sinTable[lng];
		normal[1] = tr.sinTable[lat] * tr.sinTable[lng];
		normal[2] = tr.sinTable[(lng+(FUNCTABLE_SIZE/4))&FUNCTABLE_MASK];

		VectorMA( direction, factor, normal, direction );
	}

	if ( totalFactor > 0 && totalFactor < 0.99 ) {
		totalFactor = 1.0f / totalFactor;
		VectorScale( ent->ambientLight, totalFactor, ent->ambientLight );
		VectorScale( ent->directedLight, totalFactor, ent->directedLight );
	}

	VectorScale( ent->ambientLight, r_ambientScale->value, ent->ambientLight );
	VectorScale( ent->directedLight, r_directedScale->value, ent->directedLight );

	VectorNormalize2( direction, ent->lightDir );
}
#endif

static void R_SetupEntityLightingGrid(trRefEntity_t* ent, world_t* world);


/*
===============
LogLight
===============
*/
static void LogLight( trRefEntity_t *ent ) {
	int	max1, max2;

	if ( !(ent->e.renderfx & RF_FIRST_PERSON ) ) {
		return;
	}

	max1 = ent->ambientLight[0];
	if ( ent->ambientLight[1] > max1 ) {
		max1 = ent->ambientLight[1];
	} else if ( ent->ambientLight[2] > max1 ) {
		max1 = ent->ambientLight[2];
	}

	max2 = ent->directedLight[0];
	if ( ent->directedLight[1] > max2 ) {
		max2 = ent->directedLight[1];
	} else if ( ent->directedLight[2] > max2 ) {
		max2 = ent->directedLight[2];
	}

	ri.Printf( PRINT_ALL, "amb:%i  dir:%i\n", max1, max2 );
}

/*
=================
R_SetupEntityLighting

Calculates all the lighting values that will be used
by the Calc_* functions
=================
*/
void R_SetupEntityLighting( const trRefdef_t *refdef, trRefEntity_t *ent ) {
	int				i;
	dlight_t		*dl;
	float			power;
	vec3_t			dir;
	float			d;
	vec3_t			lightDir;
	vec3_t			lightOrigin;

	// lighting calculations 
	if ( ent->lightingCalculated ) {
		return;
	}
	ent->lightingCalculated = qtrue;

	//
	// trace a sample point down to find ambient light
	//
	if ( ent->e.renderfx & RF_LIGHTING_ORIGIN ) {
		// separate lightOrigins are needed so an object that is
		// sinking into the ground can still be lit, and so
		// multi-part models can be lit identically
		VectorCopy( ent->e.lightingOrigin, lightOrigin );
	} else {
		VectorCopy( ent->e.origin, lightOrigin );
	}

	// if NOWORLDMODEL, only use dynamic lights (menu system, etc)
	if ( !(refdef->rdflags & RDF_NOWORLDMODEL ) 
		&& tr.world->lightGridData ) {
		R_SetupEntityLightingGrid( ent, tr.world );
	} else {
		ent->ambientLight[0] = ent->ambientLight[1] = 
			ent->ambientLight[2] = tr.identityLight * 150;
		ent->directedLight[0] = ent->directedLight[1] = 
			ent->directedLight[2] = tr.identityLight * 150;
		VectorCopy( tr.sunDirection, ent->lightDir );
	}

	// bonus items and view weapons have a fixed minimum add
	if ( 1 /* ent->e.renderfx & RF_MINLIGHT */ ) {
		// give everything a minimum light add
		ent->ambientLight[0] += tr.identityLight * 32;
		ent->ambientLight[1] += tr.identityLight * 32;
		ent->ambientLight[2] += tr.identityLight * 32;
	}

	//
	// modify the light by dynamic lights
	//
	d = VectorLength( ent->directedLight );
	VectorScale( ent->lightDir, d, lightDir );

	for ( i = 0 ; i < refdef->num_dlights ; i++ ) {
		dl = &refdef->dlights[i];
		VectorSubtract( dl->origin, lightOrigin, dir );
		d = VectorNormalize( dir );

		power = DLIGHT_AT_RADIUS * ( dl->radius * dl->radius );
		if ( d < DLIGHT_MINIMUM_RADIUS ) {
			d = DLIGHT_MINIMUM_RADIUS;
		}
		d = power / ( d * d );

		VectorMA( ent->directedLight, d, dl->color, ent->directedLight );
		VectorMA( lightDir, d, dir, lightDir );
	}

	// clamp lights
	// FIXME: old renderer clamps (ambient + NL * directed) per vertex
	//        check if that's worth implementing
	{
		float r, g, b, max;

		r = ent->ambientLight[0];
		g = ent->ambientLight[1];
		b = ent->ambientLight[2];

		max = MAX(MAX(r, g), b);

		if (max > 255.0f)
		{
			max = 255.0f / max;
			ent->ambientLight[0] *= max;
			ent->ambientLight[1] *= max;
			ent->ambientLight[2] *= max;
		}

		r = ent->directedLight[0];
		g = ent->directedLight[1];
		b = ent->directedLight[2];

		max = MAX(MAX(r, g), b);

		if (max > 255.0f)
		{
			max = 255.0f / max;
			ent->directedLight[0] *= max;
			ent->directedLight[1] *= max;
			ent->directedLight[2] *= max;
		}
	}


	if ( r_debugLight->integer ) {
		LogLight( ent );
	}

	// save out the byte packet version
	((byte *)&ent->ambientLightInt)[0] = ri.ftol(ent->ambientLight[0]);
	((byte *)&ent->ambientLightInt)[1] = ri.ftol(ent->ambientLight[1]);
	((byte *)&ent->ambientLightInt)[2] = ri.ftol(ent->ambientLight[2]);
	((byte *)&ent->ambientLightInt)[3] = 0xff;
	
	// transform the direction to local space
	VectorNormalize( lightDir );
	ent->modelLightDir[0] = DotProduct( lightDir, ent->e.axis[0] );
	ent->modelLightDir[1] = DotProduct( lightDir, ent->e.axis[1] );
	ent->modelLightDir[2] = DotProduct( lightDir, ent->e.axis[2] );

	VectorCopy(lightDir, ent->lightDir);
}

/*
=================
R_LightForPoint
=================
*/
int R_LightForPoint( vec3_t point, vec3_t ambientLight, vec3_t directedLight, vec3_t lightDir )
{
	trRefEntity_t ent;
	
	if ( tr.world->lightGridData == NULL )
	  return qfalse;

	Com_Memset(&ent, 0, sizeof(ent));
	VectorCopy( point, ent.e.origin );
	R_SetupEntityLightingGrid( &ent, tr.world );
	VectorCopy(ent.ambientLight, ambientLight);
	VectorCopy(ent.directedLight, directedLight);
	VectorCopy(ent.lightDir, lightDir);

	return qtrue;
}

#if 0
int R_LightDirForPoint( vec3_t point, vec3_t lightDir, vec3_t normal, world_t *world )
{
	trRefEntity_t ent;
	
	if ( world->lightGridData == NULL )
	  return qfalse;

	Com_Memset(&ent, 0, sizeof(ent));
	VectorCopy( point, ent.e.origin );
	R_SetupEntityLightingGrid( &ent, world );

	if (DotProduct(ent.lightDir, normal) > 0.2f)
		VectorCopy(ent.lightDir, lightDir);
	else
		VectorCopy(normal, lightDir);

	return qtrue;
}
#endif

int R_CubemapForPoint( vec3_t point )
{
	int cubemapIndex = -1;

	if (r_cubeMapping->integer && tr.numCubemaps)
	{
		int i, area = -1, sameArea = -1;
		vec_t shortest = (float)WORLD_SIZE * (float)WORLD_SIZE, shortestSame = shortest;
		const byte *vis = NULL;

		// Added in OPM: the nearest that the point's area holds and its
		// cluster can see (not one in the next room through the wall), the
		// nearest of all where none is
		if (tr.world)
		{
			mnode_t *leaf = R_PointInLeaf(point);
			if (leaf->cluster >= 0)
			{
				area = leaf->area;
				if (tr.world->vis && leaf->cluster < tr.world->numClusters)
					vis = tr.world->vis + leaf->cluster * tr.world->clusterBytes;
			}
		}

		for (i = 0; i < tr.numCubemaps; i++)
		{
			vec3_t diff;
			vec_t length;

			VectorSubtract(point, tr.cubemaps[i].origin, diff);
			length = DotProduct(diff, diff);

			if (shortest > length)
			{
				shortest = length;
				cubemapIndex = i;
			}
			if (area >= 0 && tr.cubemaps[i].area == area && shortestSame > length
				&& (!vis || (tr.cubemaps[i].cluster >= 0 && (vis[tr.cubemaps[i].cluster >> 3] & (1 << (tr.cubemaps[i].cluster & 7))))))
			{
				shortestSame = length;
				sameArea = i;
			}
		}
		if (sameArea >= 0)
			cubemapIndex = sameArea;
	}

	return cubemapIndex + 1;
}

// Added in OPM: the reflection probes (r_cubeMapping), and the one where the
// view is
void R_ReflectionInfo_f( void )
{
	int i, here;

	extern int r_envPlaces, r_envSpots, r_envDrawMsec;

	ri.Printf(PRINT_ALL, "placed from %d path nodes and spawns, %d of them over a floor; drawn at load in %d ms\n", r_envPlaces, r_envSpots, r_envDrawMsec);
	if (!r_cubeMapping->integer || !tr.numCubemaps)
	{
		ri.Printf(PRINT_ALL, "no reflection probes (r_cubeMapping %d)\n", r_cubeMapping->integer);
		return;
	}
	here = R_CubemapForPoint(tr.refdef.vieworg);
	for (i = 0; i < tr.numCubemaps; i++)
	{
		const cubemap_t *c = &tr.cubemaps[i];
		ri.Printf(PRINT_ALL, "%c%3d %-12s (%5.0f %5.0f %5.0f) radius %4.0f area %d%s\n", i + 1 == here ? '*' : ' ', i, c->name,
			c->origin[0], c->origin[1], c->origin[2], c->parallaxRadius, c->area, c->image ? "" : " (not drawn)");
	}
	ri.Printf(PRINT_ALL, "%d probes, %d px; the view takes %d\n", tr.numCubemaps, r_cubemapSize->integer, here - 1);
}

// Added in OPM: R_CubemapForPoint for a model drawn in this view; none in a
// view that draws no colour (it would only split the batches)
int R_ViewCubemapForPoint( const vec3_t point )
{
	vec3_t p;

	if (!r_cubeMapping->integer || !tr.numCubemaps
		|| (tr.viewParms.flags & (VPF_NOCUBEMAPS | VPF_SHADOWMAP | VPF_DEPTHSHADOW)))
		return 0;
	VectorCopy(point, p);
	return R_CubemapForPoint(p);
}

//
// OPENMOHAA-specific stuff
//

/*
===============
RB_SetupEntityGridLighting
===============
*/
/*
===============
R_GetLightingGridValueCombined

The GL1 renderer accumulated both light grid samples into a single value, while
this renderer keeps them apart as an ambient and a directed term. The MOH:AA
lighting below wants the combined value, so add them back together.
===============
*/
static void R_GetLightingGridValueCombined( const vec3_t vPos, vec3_t vLight )
{
	vec3_t ambient, directed;

	R_GetLightingGridValue( tr.world, vPos, ambient, directed );
	VectorAdd( ambient, directed, vLight );
}

/*
===============
R_AddDlightsToGridValue

Dynamic lights within radius add to a grid sample. Shared by the entity, static
model and smoke paths, which all did this identically.
===============
*/
static void R_AddDlightsToGridValue( const trRefdef_t *refdef, const vec3_t lightOrigin, vec3_t vLight )
{
	int       i;
	dlight_t *dl;
	float     power;
	vec3_t    dir;
	float     d;

	for ( i = 0; i < refdef->num_dlights; i++ ) {
		dl = &refdef->dlights[i];
		VectorSubtract( dl->origin, lightOrigin, dir );
		d = VectorLengthSquared( dir );

		power = dl->radius * dl->radius;
		if ( power >= d ) {
			d = dl->radius * 7500.0 / d;
			VectorMA( vLight, d, dl->color, vLight );
		}
	}
}

/*
===============
R_NormalizeGridLighting

Applies the map overbright scale, then normalizes by the brightest channel
rather than saturating to white, so bright light does not wash out to grey.
===============
*/
static void R_NormalizeGridLighting( vec3_t vLight )
{
	if ( tr.overbrightShift ) {
		VectorScale( vLight, tr.overbrightMult, vLight );
	}

	if ( vLight[0] > 255.0 || vLight[1] > 255.0 || vLight[2] > 255.0 ) {
		float scale = 255.0 / Q_max( vLight[0], Q_max( vLight[1], vLight[2] ) );
		VectorScale( vLight, scale, vLight );
	}
}

/*
===============
R_PackGridLighting
===============
*/
static int R_PackGridLighting( vec3_t vLight )
{
	int iColor = 0;
	int i;

	// clamp ambient
	for ( i = 0; i < 3; i++ ) {
		if ( vLight[i] > tr.identityLightByte ) {
			vLight[i] = tr.identityLightByte;
		}
	}

	( (byte *)&iColor )[0] = Q_ftol( vLight[0] );
	( (byte *)&iColor )[1] = Q_ftol( vLight[1] );
	( (byte *)&iColor )[2] = Q_ftol( vLight[2] );
	( (byte *)&iColor )[3] = 0xff;

	return iColor;
}

/*
===============
RB_GetEntityGridLighting
===============
*/
static int RB_GetEntityGridLighting( void )
{
	vec3_t vLight;
	float *lightOrigin = backEnd.currentSphere->traceOrigin;

	if ( !( backEnd.refdef.rdflags & RDF_NOWORLDMODEL ) && tr.world && tr.world->lightGridData ) {
		R_GetLightingGridValueCombined( lightOrigin, vLight );
	} else {
		vLight[0] = vLight[1] = vLight[2] = tr.identityLight * 150.0;
	}

	// Added in OPM: not when the realtime lights light the model, all of the
	// light live, the dynamic lights among them: it had them twice
	if ( !R_RtLitLive() || !R_RtTakesDlights() ) {
		R_AddDlightsToGridValue( &backEnd.refdef, lightOrigin, vLight );
	}
	R_NormalizeGridLighting( vLight );

	return R_PackGridLighting( vLight );
}

/*
===============
RB_SetupEntityGridLighting

Solves the light grid colour once for an entity and shares it with the whole
attachment chain, so a multi-part model is lit consistently.
===============
*/
void RB_SetupEntityGridLighting()
{
	trRefEntity_t *ent;
	int            iColor = 0;

	if ( backEnd.currentEntity->bLightGridCalculated ) {
		return;
	}

	for ( ent = backEnd.currentEntity; ent->e.parentEntity != ENTITYNUM_NONE;
		  ent = &backEnd.refdef.entities[ent->e.parentEntity] ) {
		trRefEntity_t *newref = &backEnd.refdef.entities[ent->e.parentEntity];

		if ( newref == ent ) {
			// a parent that refers to itself would loop forever
			iColor = newref->iGridLighting;
			break;
		}

		if ( newref->bLightGridCalculated ) {
			iColor = newref->iGridLighting;
			break;
		}
	}

	if ( ent->e.parentEntity == ENTITYNUM_NONE ) {
		iColor = RB_GetEntityGridLighting();
	}

	// push the result back down the chain
	ent = backEnd.currentEntity;
	for ( ;; ) {
		ent->bLightGridCalculated = qtrue;
		ent->iGridLighting        = iColor;

		if ( ent->e.parentEntity == ENTITYNUM_NONE ) {
			break;
		}

		if ( ent == &backEnd.refdef.entities[ent->e.parentEntity] ) {
			break;
		}

		ent = &backEnd.refdef.entities[ent->e.parentEntity];
	}
}

/*
===============
RB_SetupStaticModelGridLighting
===============
*/
void RB_SetupStaticModelGridLighting(trRefdef_t *refdef, cStaticModelUnpacked_t *ent, const vec3_t lightOrigin)
{
	vec3_t vLight;

	if ( ent->bLightGridCalculated ) {
		return;
	}
	ent->bLightGridCalculated = qtrue;

	if ( !( refdef->rdflags & RDF_NOWORLDMODEL ) && tr.world && tr.world->lightGridData ) {
		R_GetLightingGridValueCombined( lightOrigin, vLight );
	} else {
		vLight[0] = vLight[1] = vLight[2] = tr.identityLight * 150.0;
	}

	// Added in OPM: as for an entity (RB_GetEntityGridLighting)
	if ( !R_RtLitLive() || !R_RtTakesDlights() ) {
		R_AddDlightsToGridValue( refdef, lightOrigin, vLight );
	}
	R_NormalizeGridLighting( vLight );

	ent->iGridLighting = R_PackGridLighting( vLight );
}

/*
===============
R_PointInLeaf
===============
*/
mnode_t *R_FindPoint( world_t *world, const vec3_t p ) {
	mnode_t		*node;
	float		d;
	cplane_t	*plane;

	node = world->nodes;
	while( 1 ) {
		if (node->contents != -1) {
			break;
		}
		plane = node->plane;
		d = DotProduct (p,plane->normal) - plane->dist;
		if (d > 0) {
			node = node->children[0];
		} else {
			node = node->children[1];
		}
	}
	
	return node;
}

/*
===============
R_GetLightGridPalettedColor
===============
*/
static byte *R_GetLightGridPalettedColor(world_t *world, int iColor)
{
    return &world->lightGridPalette[iColor * 3];
}

/*
===============
R_GetLightingGridValue
===============
*/
void R_GetLightingGridValue(world_t *world, const vec3_t vPos, vec3_t vAmbientLight, vec3_t vDirectedLight)
{
    byte  *pColor;
    int    iBaseOffset;
    int    i;
    int    iOffset;
    int    iRowPos;
    int    iData;
    int    iLen;
    int    iGridPos[3];
    int    iArrayXStep;
    float  fV;
    float  fFrac[3];
    float  fOMFrac[3];
    float  fWeight, fWeight2;
    float  fTotalFactor;
    int    iCurData;
    vec3_t vLightOrigin;
    byte  *pCurData;

    if (!world || !world->lightGridData || !world->lightGridOffsets) {
		vDirectedLight[0] = vDirectedLight[1] = vDirectedLight[2] = tr.identityLightByte;
		vAmbientLight[0] = vAmbientLight[1] = vAmbientLight[2] = tr.identityLightByte;
        return;
    }

    VectorSubtract(vPos, world->lightGridOrigin, vLightOrigin);

    for (i = 0; i < 3; i++) {
        fV          = vLightOrigin[i] * world->lightGridInverseSize[i];
        iGridPos[i] = floor(fV);
        fFrac[i]    = fV - iGridPos[i];
        fOMFrac[i]  = 1.0 - fFrac[i];

        if (iGridPos[i] < 0) {
            iGridPos[i] = 0;
        } else if (iGridPos[i] > world->lightGridBounds[i] - 2) {
            iGridPos[i] = world->lightGridBounds[i] - 2;
        }
    }

    fTotalFactor = 0;
    iArrayXStep  = world->lightGridBounds[1];
    iBaseOffset  = world->lightGridBounds[0] + iGridPos[1] + iArrayXStep * iGridPos[0];
    VectorClear(vDirectedLight);
    VectorClear(vAmbientLight);

    for (i = 0; i < 4; i++) {
        qboolean bContinue = qfalse;

        switch (i) {
        case 0:
            fWeight  = fOMFrac[0] * fOMFrac[1] * fOMFrac[2];
            fWeight2 = fOMFrac[0] * fOMFrac[1] * fFrac[2];
            iOffset  = world->lightGridOffsets[iBaseOffset] + (world->lightGridOffsets[iGridPos[0]] << 8);
            break;
        case 1:
            fWeight  = fOMFrac[0] * fFrac[1] * fOMFrac[2];
            fWeight2 = fOMFrac[0] * fFrac[1] * fFrac[2];
            iOffset  = world->lightGridOffsets[iBaseOffset + 1] + (world->lightGridOffsets[iGridPos[0]] << 8);
            break;
        case 2:
            fWeight  = fFrac[0] * fOMFrac[1] * fOMFrac[2];
            fWeight2 = fFrac[0] * fOMFrac[1] * fFrac[2];
            iOffset  = world->lightGridOffsets[iBaseOffset + iArrayXStep]
                    + (world->lightGridOffsets[iGridPos[0] + 1] << 8);
            break;
        case 3:
            fWeight  = fFrac[0] * fFrac[1] * fOMFrac[2];
            fWeight2 = fFrac[0] * fFrac[1] * fFrac[2];
            iOffset  = world->lightGridOffsets[iBaseOffset + iArrayXStep + 1]
                    + (world->lightGridOffsets[iGridPos[0] + 1] << 8);
            break;
        }

        iRowPos  = iGridPos[2];
        pCurData = &world->lightGridData[iOffset];
        iData    = 0;

        while (1) {
            while (1) {
                iCurData = (char)pCurData[iData];
                iData++;
                if (iCurData >= 0) {
                    break;
                }

                iLen = -iCurData;
                if (iLen > iRowPos) {
                    iData += iRowPos;

                    if (pCurData[iData]) {
                        pColor = R_GetLightGridPalettedColor(world, pCurData[iData]);
                        VectorMA(vAmbientLight, fWeight, pColor, vAmbientLight);
                        fTotalFactor += fWeight;
                    }

                    iData++;
                    if (iLen - 1 == iRowPos) {
                        iData++;
                    }

                    if (pCurData[iData]) {
                        pColor = R_GetLightGridPalettedColor(world, pCurData[iData]);
                        VectorMA(vDirectedLight, fWeight2, pColor, vDirectedLight);
                        fTotalFactor += fWeight2;
                    }

                    bContinue = qtrue;
                    break;
                }

                iRowPos -= iLen;
                iData += iLen;
            }

            if (bContinue) {
                break;
            }

            iLen = iCurData + 2;
            if (iLen - 1 >= iRowPos) {
                break;
            }

            iRowPos -= iLen;
            iData++;
        }

        if (bContinue) {
            continue;
        }

        if (iLen - 1 > iRowPos) {
            if (!pCurData[iData]) {
                continue;
            }

            pColor = R_GetLightGridPalettedColor(world, pCurData[iData]);
            VectorMA(vAmbientLight, fWeight + fWeight2, pColor, vAmbientLight);
            VectorMA(vDirectedLight, fWeight + fWeight2, pColor, vDirectedLight);
            fTotalFactor += fWeight + fWeight2;
        } else {
            if (pCurData[iData]) {
                pColor = R_GetLightGridPalettedColor(world, pCurData[iData]);
                VectorMA(vAmbientLight, fWeight, pColor, vAmbientLight);
                fTotalFactor += fWeight;
            }

            iData += 2;
            if (pCurData[iData]) {
                pColor = R_GetLightGridPalettedColor(world, pCurData[iData]);
                VectorMA(vDirectedLight, fWeight2, pColor, vDirectedLight);
                fTotalFactor += fWeight2;
            }
        }
    }

    if (fTotalFactor > 0.0 && fTotalFactor < 0.99) {
        VectorScale(vAmbientLight, 1.0 / fTotalFactor, vAmbientLight);
        VectorScale(vDirectedLight, 1.0 / fTotalFactor, vDirectedLight);
    }

    if (fTotalFactor) {
		/*
        if (vLight[0] > 255.0 || vLight[1] > 255.0 || vLight[2] > 255.0) {
            float t;
            // normalize color values
            t = 255.0 / Q_max(vLight[0], Q_max(vLight[1], vLight[2]));
            VectorScale(vLight, t, vLight);
        }
		*/
    } else {
		vDirectedLight[0] = vDirectedLight[1] = vDirectedLight[2] = tr.identityLightByte;
		vAmbientLight[0] = vAmbientLight[1] = vAmbientLight[2] = tr.identityLightByte;
    }
}

/*
===============
R_GetLightingForDecal
===============
*/
void R_GetLightingForDecal(vec3_t vLight, const vec3_t vFacing, const vec3_t vOrigin)
{
	R_GetLightingGridValueCombined( vOrigin, vLight );

	if ( !tr.overbrightShift ) {
		return;
	}

	R_NormalizeGridLighting( vLight );
}

/*
===============
R_GetLightingForSmoke
===============
*/
void R_GetLightingForSmoke(vec3_t vLight, const vec3_t vOrigin)
{
	// GL1 picks between an interpolated and a single-sample grid lookup here
	// via r_smoothsmokelight. This renderer only has the interpolated one, so
	// smoke always gets the smoother result.
	R_GetLightingGridValueCombined( vOrigin, vLight );

	// Added in OPM: not when the realtime lights light dust and smoke, the
	// dynamic lights among them (RT_STAGE_PARTICLE): a muzzle flash lit the
	// gun's smoke twice, and the cgame keeps this light a while (vss_lighting_fps)
	if ( !R_RtLitLive() || !R_RtTakesDlights() ) {
		R_AddDlightsToGridValue( &backEnd.refdef, vOrigin, vLight );
	}
	R_NormalizeGridLighting( vLight );

	// callers in cgame expect this one normalized to 0-1
	VectorScale( vLight, 1.0f / 255.0f, vLight );
}

qboolean R_FindGridPointForSphere(world_t *world, const vec3_t sphereOrigin, const vec3_t point, vec3_t out) {
    int i, j, k;
    int gridStep[3][3];
	trace_t trace;

    for (i = 0; i < 3; i++) {
        gridStep[i][0] = 0;
        gridStep[i][1] = -world->lightGridSize[i];
        gridStep[i][2] = world->lightGridSize[i];
    }

	for (i = 0; i < 3; i++) {
		for (j = 0; j < 3; j++) {
			for (k = 0; k < 3; k++) {
				vec3_t vOffset;

                vOffset[0] = point[0] + gridStep[0][i];
                vOffset[1] = point[1] + gridStep[1][j];
                vOffset[2] = point[2] + gridStep[2][k];

				ri.CM_BoxTrace(&trace, point, sphereOrigin, vec3_origin, vec3_origin, 0, CONTENTS_SOLID, 0);

				if (trace.fraction == 1 || trace.surfaceFlags & SURF_SKY) {
					return qtrue;
				}
			}
		}
	}

	return qfalse;
}

/*
=================
R_LightDirSummed

Added in OPM (split out of R_LightDirForPoint): the direction the light at a
point comes from, the lights that reach it summed by brightness, normalised
(zero when none does). It depends on the point alone, so the world load's
per-vertex pass (R_CalcVertexLightDirs) works it out once for each place
several vertexes share.
=================
*/
void R_LightDirSummed( const vec3_t pointIn, world_t *world, vec3_t summedDir )
{
    vec3_t point;
    vec3_t vEnd;
    mnode_t* leaf;
    trace_t trace;
    float addSize;
    int iNumLights;
    int i;

    VectorCopy(pointIn, point);
    VectorClear(summedDir);
	leaf = NULL;
	iNumLights = 0;

    if (world->vis) {
        leaf = R_FindPoint(world, point);
        if (leaf->area == -1 || !leaf->numlights) {
            leaf = NULL;
        }
    }

    if (leaf && leaf->numlights) {
        spherel_t* sphere;

		for (i = (leaf->lights[0] == &tr.sSunLight ? 1 : 0); i < leaf->numlights; i++) {
			sphere = leaf->lights[i];
			if (sphere->leaf != (mnode_t*)-1) {
				byte mask = backEnd.refdef.areamask[sphere->leaf->area >> 3];

                if (!(mask & (1 << (sphere->leaf->area & 7)))) {

                    ri.CM_BoxTrace(&trace, point, sphere->origin, vec3_origin, vec3_origin, 0, CONTENTS_SOLID, 0);

                    if (trace.fraction == 1) {
                        vec3_t dir;

                        VectorSubtract(sphere->origin, point, dir);

                        addSize = VectorLength(sphere->color);
                        VectorMA(summedDir, addSize, dir, summedDir);

                        iNumLights++;
                    }
				}
			}
		}
	}
	
    if (s_sun.exists) {
        if (leaf && leaf->lights[0] == &tr.sSunLight) {
            vec3_t newPoint;

            VectorMA(point, 16384.0, s_sun.direction, vEnd);


            ri.CM_BoxTrace(&trace, point, vEnd, vec3_origin, vec3_origin, 0, CONTENTS_SOLID, 0);

            if (trace.surfaceFlags & SURF_SKY) {
                addSize = VectorLength(s_sun.color);

                VectorMA(summedDir, addSize, s_sun.direction, summedDir);

                iNumLights++;
            }
        }
    }

	VectorNormalize(summedDir);
}

int R_LightDirForPoint( vec3_t point, vec3_t lightDir, vec3_t normal, world_t *world )
{
    vec3_t summedDir;

	if ( world->lightGridData == NULL )
	  return qfalse;

    R_LightDirSummed(point, world, summedDir);

    if (DotProduct(summedDir, normal) > 0.2f)
        VectorCopy(summedDir, lightDir);
    else
        VectorCopy(normal, lightDir);

	return qtrue;
}

static void R_SetupEntityLightingGrid(trRefEntity_t* ent, world_t* world)
{
	vec3_t normal;

    R_GetLightingGridValue(world, ent->e.origin, ent->ambientLight, ent->directedLight);

	VectorSet(normal, 1, 0, 0);
    R_LightDirForPoint(ent->e.origin, ent->lightDir, normal, world);
}
