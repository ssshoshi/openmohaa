attribute vec3 attr_Position;
attribute vec3 attr_Normal;

#if defined(USE_VERTEX_ANIMATION)
attribute vec3 attr_Position2;
attribute vec3 attr_Normal2;
#elif defined(USE_BONE_ANIMATION)
attribute vec4 attr_BoneIndexes;
attribute vec4 attr_BoneWeights;
#endif

attribute vec4 attr_Color;
attribute vec4 attr_TexCoord0;

#if defined(USE_TCGEN)
attribute vec4 attr_TexCoord1;
#endif

#if defined(USE_TCMOD)
uniform vec4   u_DiffuseTexMatrix0;
uniform vec4   u_DiffuseTexMatrix1;
uniform vec4   u_DiffuseTexMatrix2;
uniform vec4   u_DiffuseTexMatrix3;
uniform vec4   u_DiffuseTexMatrix4;
uniform vec4   u_DiffuseTexMatrix5;
uniform vec4   u_DiffuseTexMatrix6;
uniform vec4   u_DiffuseTexMatrix7;
#endif

// Also used unconditionally by the MOH:AA global fog below, so it cannot be
// guarded by the tcgen and rgbagen defines any more.
uniform vec3   u_LocalViewOrigin;

#if defined(USE_TCGEN)
uniform int    u_TCGen0;
uniform vec3   u_TCGen0Vector0;
uniform vec3   u_TCGen0Vector1;

// MOH:AA's nextBundle: a second texture with coordinates of its own
uniform int    u_Texture1Env;
uniform int    u_TCGen1;
uniform vec4   u_Texture1Matrix0;
uniform vec4   u_Texture1Matrix1;
uniform vec4   u_Texture1Matrix2;
uniform vec4   u_Texture1Matrix3;
uniform vec4   u_Texture1Matrix4;
uniform vec4   u_Texture1Matrix5;
uniform vec4   u_Texture1Matrix6;
uniform vec4   u_Texture1Matrix7;
#endif

#if defined(USE_FOG)
uniform vec4   u_FogDistance;
uniform vec4   u_FogDepth;
uniform float  u_FogEyeT;
uniform vec4   u_FogColorMask;
#endif

#if defined(USE_DEFORM_VERTEXES)
uniform int    u_DeformGen;
uniform float  u_DeformParams[5];
uniform float  u_Time;
#endif

uniform mat4   u_ModelViewProjectionMatrix;
uniform vec4   u_BaseColor;
uniform vec4   u_VertColor;

// Added in OPM: the realtime lights light the surface in world space
#if defined(USE_RTLIGHT)
uniform mat4   u_ModelMatrix;
varying vec3   var_RtPos;
varying vec3   var_RtNormal;
#endif
// and dust and smoke at their corners (RtLightParticle)
#if defined(USE_RTLIGHT_PARTICLES)
varying vec3   var_RtParticleLight;
varying float  var_RtParticleLive;
#endif

#if defined(USE_RGBAGEN)
uniform int    u_ColorGen;
uniform int    u_AlphaGen;
uniform vec3   u_AmbientLight;
uniform vec3   u_DirectedLight;
uniform vec3   u_ModelLightDir;
uniform float  u_PortalRange;
uniform vec4   u_AlphaGenParams;
#endif

#if defined(USE_VERTEX_ANIMATION)
uniform float  u_VertexLerp;
#elif defined(USE_BONE_ANIMATION)
uniform mat4 u_BoneMatrix[MAX_GLSL_BONES];
#endif

varying vec2   var_DiffuseTex;
varying vec4   var_Color;
varying float  var_FogDist;

#if defined(USE_TCGEN)
varying vec2   var_Tex2;
#endif

#if defined(USE_DEFORM_VERTEXES)
vec3 DeformPosition(const vec3 pos, const vec3 normal, const vec2 st)
{
	float base =      u_DeformParams[0];
	float amplitude = u_DeformParams[1];
	float phase =     u_DeformParams[2];
	float frequency = u_DeformParams[3];
	float spread =    u_DeformParams[4];

	if (u_DeformGen == DGEN_BULGE)
	{
		phase *= st.x;
	}
	else // if (u_DeformGen <= DGEN_WAVE_INVERSE_SAWTOOTH)
	{
		phase += dot(pos.xyz, vec3(spread));
	}

	float value = phase + (u_Time * frequency);
	float func;

	if (u_DeformGen == DGEN_WAVE_SIN)
	{
		func = sin(value * 2.0 * M_PI);
	}
	else if (u_DeformGen == DGEN_WAVE_SQUARE)
	{
		func = sign(fract(0.5 - value));
	}
	else if (u_DeformGen == DGEN_WAVE_TRIANGLE)
	{
		func = abs(fract(value + 0.75) - 0.5) * 4.0 - 1.0;
	}
	else if (u_DeformGen == DGEN_WAVE_SAWTOOTH)
	{
		func = fract(value);
	}
	else if (u_DeformGen == DGEN_WAVE_INVERSE_SAWTOOTH)
	{
		func = (1.0 - fract(value));
	}
	else // if (u_DeformGen == DGEN_BULGE)
	{
		func = sin(value);
	}

	return pos + normal * (base + func * amplitude);
}
#endif

#if defined(USE_TCGEN)
vec2 GenTexCoords(int TCGen, vec3 position, vec3 normal, vec3 TCGenVector0, vec3 TCGenVector1)
{
	vec2 tex = attr_TexCoord0.st;

	if (TCGen == TCGEN_LIGHTMAP)
	{
		tex = attr_TexCoord1.st;
	}
	else if (TCGen == TCGEN_ENVIRONMENT_MAPPED)
	{
		vec3 viewer = normalize(u_LocalViewOrigin - position);
		vec2 ref = reflect(viewer, normal).yz;
		tex.s = ref.x * -0.5 + 0.5;
		tex.t = ref.y *  0.5 + 0.5;
	}
	else if (TCGen == TCGEN_ENVIRONMENT_MAPPED2)
	{
		// MOH:AA's environmentmodel, as GL1 has it: where the surface faces
		// the viewer the view direction itself is used, not its reflection
		vec3 viewer = normalize(u_LocalViewOrigin - position);
		float d = dot(normal, viewer);
		vec3 ref = (d > 0.0) ? viewer : viewer - 2.0 * d * normal;
		tex.s = 0.5 + ref.y * 0.5;
		tex.t = 0.5 - ref.z * 0.5;
	}
	else if (TCGen == TCGEN_VECTOR)
	{
		tex = vec2(dot(position, TCGenVector0), dot(position, TCGenVector1));
	}
	
	return tex;
}
#endif

#if defined(USE_TCMOD)
vec2 ModTexCoords(vec2 st, vec3 position, vec4 texMatrix[8])
{
	vec2 st2 = st;
	vec2 offsetPos = vec2(position.x + position.z, position.y);

	st2 = vec2(st2.x * texMatrix[0].x + st2.y * texMatrix[0].y + texMatrix[0].z,
	           st2.x * texMatrix[1].x + st2.y * texMatrix[1].y + texMatrix[1].z);
	st2 += texMatrix[0].w * sin(offsetPos * (2.0 * M_PI / 1024.0) + vec2(texMatrix[1].w * 2.0 * M_PI));

	st2 = vec2(st2.x * texMatrix[2].x + st2.y * texMatrix[2].y + texMatrix[2].z,
	           st2.x * texMatrix[3].x + st2.y * texMatrix[3].y + texMatrix[3].z);
	st2 += texMatrix[2].w * sin(offsetPos * (2.0 * M_PI / 1024.0) + vec2(texMatrix[3].w * 2.0 * M_PI));

	st2 = vec2(st2.x * texMatrix[4].x + st2.y * texMatrix[4].y + texMatrix[4].z,
	           st2.x * texMatrix[5].x + st2.y * texMatrix[5].y + texMatrix[5].z);
	st2 += texMatrix[4].w * sin(offsetPos * (2.0 * M_PI / 1024.0) + vec2(texMatrix[5].w * 2.0 * M_PI));

	st2 = vec2(st2.x * texMatrix[6].x + st2.y * texMatrix[6].y + texMatrix[6].z,
	           st2.x * texMatrix[7].x + st2.y * texMatrix[7].y + texMatrix[7].z);
	st2 += texMatrix[6].w * sin(offsetPos * (2.0 * M_PI / 1024.0) + vec2(texMatrix[7].w * 2.0 * M_PI));

	return st2;
}
#endif

#if defined(USE_RGBAGEN)
vec4 CalcColor(vec3 position, vec3 normal)
{
	vec4 color = u_VertColor * attr_Color + u_BaseColor;
	
	if (u_ColorGen == CGEN_LIGHTING_DIFFUSE)
	{
		float incoming = clamp(dot(normal, u_ModelLightDir), 0.0, 1.0);

		color.rgb = clamp(u_DirectedLight * incoming + u_AmbientLight, 0.0, 1.0);
	}
	
	vec3 viewer = u_LocalViewOrigin - position;

	if (u_AlphaGen == AGEN_LIGHTING_SPECULAR)
	{
		vec3 lightDir = normalize(vec3(-960.0, 1980.0, 96.0) - position);
		vec3 reflected = -reflect(lightDir, normal);
		
		color.a = clamp(dot(reflected, normalize(viewer)), 0.0, 1.0);
		color.a *= color.a;
		color.a *= color.a;
	}
	else if (u_AlphaGen == AGEN_PORTAL)
	{
		color.a = clamp(length(viewer) / u_PortalRange, 0.0, 1.0);
	}
	else if (u_AlphaGen == AGEN_SCOORD || u_AlphaGen == AGEN_TCOORD)
	{
		// MOH:AA's ramp along the surface's own texture coordinates, which
		// is how the shorelines fade the sea out onto the sand. GL1's
		// arithmetic, whole steps and caps (in 0-255) included.
		float f = (u_AlphaGen == AGEN_SCOORD) ? attr_TexCoord0.s : attr_TexCoord0.t;

		f = ((u_AlphaGenParams.y - u_AlphaGenParams.x) * f + u_AlphaGenParams.x) * 255.0;
		f = f - max(floor(f - u_AlphaGenParams.w), 0.0);
		f = u_AlphaGenParams.z + max(floor(f - u_AlphaGenParams.z), 0.0);

		color.a = clamp(floor(f) / 255.0, 0.0, 1.0);
	}

	// MOH:AA's dot gens: the squared cosine between the normal and the
	// direction to the viewer, ramped between min and max, which is what makes
	// the truck headlight beams fade out when seen from the side. GL1 writes
	// the colour for alphaGen dot too and leaves the alpha alone, and the alpha
	// gen wins over the colour gen when a stage has both.
	if (u_ColorGen == CGEN_DOT || u_ColorGen == CGEN_ONE_MINUS_DOT
		|| u_AlphaGen == AGEN_DOT || u_AlphaGen == AGEN_ONE_MINUS_DOT)
	{
		bool oneMinus = (u_AlphaGen == AGEN_DOT || u_AlphaGen == AGEN_ONE_MINUS_DOT)
			? (u_AlphaGen == AGEN_ONE_MINUS_DOT) : (u_ColorGen == CGEN_ONE_MINUS_DOT);
		float d = dot(normal, normalize(viewer));
		float f = oneMinus ? 1.0 - d * d : d * d;

		f = ((u_AlphaGenParams.y - u_AlphaGenParams.x) * f + u_AlphaGenParams.x) * 255.0;

		color.rgb = u_BaseColor.rgb * (clamp(floor(f), 0.0, 255.0) / 255.0);
	}

	return color;
}
#endif

#if defined(USE_FOG)
float CalcFog(vec3 position)
{
	float s = dot(vec4(position, 1.0), u_FogDistance) * 8.0;
	float t = dot(vec4(position, 1.0), u_FogDepth);

	float eyeOutside = float(u_FogEyeT < 0.0);
	float fogged = float(t >= eyeOutside);

	t += 1e-6;
	t *= fogged / (t - u_FogEyeT * eyeOutside);

	return s * t;
}
#endif

void main()
{
#if defined(USE_VERTEX_ANIMATION)
	vec3 position  = mix(attr_Position, attr_Position2, u_VertexLerp);
	vec3 normal    = mix(attr_Normal,   attr_Normal2,   u_VertexLerp);
#elif defined(USE_BONE_ANIMATION)
	mat4 vtxMat  = u_BoneMatrix[int(attr_BoneIndexes.x)] * attr_BoneWeights.x;
	     vtxMat += u_BoneMatrix[int(attr_BoneIndexes.y)] * attr_BoneWeights.y;
	     vtxMat += u_BoneMatrix[int(attr_BoneIndexes.z)] * attr_BoneWeights.z;
	     vtxMat += u_BoneMatrix[int(attr_BoneIndexes.w)] * attr_BoneWeights.w;
	mat3 nrmMat = mat3(cross(vtxMat[1].xyz, vtxMat[2].xyz), cross(vtxMat[2].xyz, vtxMat[0].xyz), cross(vtxMat[0].xyz, vtxMat[1].xyz));

	vec3 position  = vec3(vtxMat * vec4(attr_Position, 1.0));
	vec3 normal    = normalize(nrmMat * attr_Normal);
#else
	vec3 position  = attr_Position;
	vec3 normal    = attr_Normal;
#endif

#if defined(USE_DEFORM_VERTEXES)
	position = DeformPosition(position, normal, attr_TexCoord0.st);
#endif

	gl_Position = u_ModelViewProjectionMatrix * vec4(position, 1.0);

#if defined(USE_RTLIGHT)
	var_RtPos    = (u_ModelMatrix * vec4(position, 1.0)).xyz;
	var_RtNormal = (u_ModelMatrix * vec4(normal,   0.0)).xyz;
#endif
#if defined(USE_RTSKY_VERTEX)
	// Added in OPM: the sky's light, soft: at the vertexes, but for lightmaps
	var_RtSky = vec3(0.0);
	if (u_RtSurface.y > 0.5 && u_RtSkyColor.w > 0.0)
		var_RtSky = RtSky(var_RtPos, normalize(var_RtNormal));
#endif
#if defined(USE_RTLIGHT_PARTICLES)
	var_RtParticleLight = vec3(0.0);
	var_RtParticleLive  = 0.0;
	// Added in OPM: a sprite to be lit by the live light where it hangs, as
	// the map round it is (R_RtParticleLive, RB_DrawSprite): its normal is the
	// map's baked light in its colour, halved (shorter than a normal). What
	// it is lit by is the live light over that baked light: its colour times
	// the live light then, the baked taken out. Never more than its colour
	// and three quarters again (as the live lights' add was kept to, below):
	// a blast's light near it whited it out a moment
	if (u_RtStage == RT_STAGE_PARTICLE && u_RtParams.y > 1.5 && dot(attr_Normal, attr_Normal) < 0.81)
	{
		vec3 baked = max(attr_Normal * 2.0, vec3(0.004));
		vec3 live  = u_RtAmbient.rgb + RtLightParticle(var_RtPos, gl_Position.xy / max(gl_Position.w, 0.0001) * 0.5 + 0.5, false);
		vec3 lit   = max(live, vec3(0.0)) / baked;
		float most = max(lit.r, max(lit.g, lit.b));
		var_RtParticleLight = most > 1.75 ? lit * (1.75 / most) : lit;
		var_RtParticleLive  = 1.0;
	}
	else if (u_RtStage == RT_STAGE_PARTICLE || u_RtStage == RT_STAGE_PARTICLE_LIT)
		// what the live lights add to its own colour, with all of them live
		// too (see generic_fp.glsl)
		var_RtParticleLight = RtLightParticle(var_RtPos, gl_Position.xy / max(gl_Position.w, 0.0001) * 0.5 + 0.5,
			u_RtStage == RT_STAGE_PARTICLE);
#endif

	// MOH:AA global fog. u_LocalViewOrigin is in the same space as position.
	var_FogDist = distance(position, u_LocalViewOrigin);

#if defined(USE_TCGEN)
	vec2 tex = GenTexCoords(u_TCGen0, position, normal, u_TCGen0Vector0, u_TCGen0Vector1);
#else
	vec2 tex = attr_TexCoord0.st;
#endif

#if defined(USE_TCMOD)
	vec4 diffuseTexMatrix[8];
	diffuseTexMatrix[0] = u_DiffuseTexMatrix0;
	diffuseTexMatrix[1] = u_DiffuseTexMatrix1;
	diffuseTexMatrix[2] = u_DiffuseTexMatrix2;
	diffuseTexMatrix[3] = u_DiffuseTexMatrix3;
	diffuseTexMatrix[4] = u_DiffuseTexMatrix4;
	diffuseTexMatrix[5] = u_DiffuseTexMatrix5;
	diffuseTexMatrix[6] = u_DiffuseTexMatrix6;
	diffuseTexMatrix[7] = u_DiffuseTexMatrix7;
	var_DiffuseTex = ModTexCoords(tex, position, diffuseTexMatrix);
#else
    var_DiffuseTex = tex;
#endif

#if defined(USE_TCGEN)
	if (u_Texture1Env != 0)
	{
		vec4 texture1Matrix[8];
		texture1Matrix[0] = u_Texture1Matrix0;
		texture1Matrix[1] = u_Texture1Matrix1;
		texture1Matrix[2] = u_Texture1Matrix2;
		texture1Matrix[3] = u_Texture1Matrix3;
		texture1Matrix[4] = u_Texture1Matrix4;
		texture1Matrix[5] = u_Texture1Matrix5;
		texture1Matrix[6] = u_Texture1Matrix6;
		texture1Matrix[7] = u_Texture1Matrix7;
		var_Tex2 = ModTexCoords(GenTexCoords(u_TCGen1, position, normal, vec3(0.0), vec3(0.0)), position, texture1Matrix);
	}
	else
	{
		var_Tex2 = vec2(0.0);
	}
#endif

#if defined(USE_RGBAGEN)
	var_Color = CalcColor(position, normal);
#else
	var_Color = u_VertColor * attr_Color + u_BaseColor;
#endif

#if defined(USE_FOG)
	var_Color *= vec4(1.0) - u_FogColorMask * sqrt(clamp(CalcFog(position), 0.0, 1.0));
#endif
}
