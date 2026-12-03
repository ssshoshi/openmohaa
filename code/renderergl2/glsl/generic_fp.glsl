uniform sampler2D u_DiffuseMap;

#if defined(USE_TCGEN)
// MOH:AA's nextBundle: 1 modulates the second texture in, 2 adds it
uniform sampler2D u_LightMap;
uniform int       u_Texture1Env;
varying vec2      var_Tex2;
#endif

uniform int       u_AlphaTest;

uniform vec4      u_GlobalFogColor;
uniform vec2      u_GlobalFogParams;

// Added in OPM: r_linearLighting. The colours read as linear light (gamma
// 2.2, as the display showed them), added up as light; the tone map shows the
// frame (GLSL_BindProgram sets it, for the world's view alone, not the 2D)
uniform float     u_Linear;

vec3 Lin(vec3 c)
{
	return u_Linear > 0.5 ? pow(max(c, vec3(0.0)), vec3(2.2)) : c;
}

// The map's distance fog, mixed as it was shown (the mix of a colour shown and
// the fog's): mixed as light, a dark wall took far more of a grey fog
vec3 Fog(vec3 c, vec3 fog, float f)
{
	if (u_Linear > 0.5)
		return Lin(mix(pow(max(c, vec3(0.0)), vec3(1.0 / 2.2)), fog, f));
	return mix(c, fog, f);
}

// Added in OPM: r_linearParticleBlend. Dust and smoke blended over the view
// (u_ParticleBlend 1) cover it as they did blended as shown: u_ParticleSceneMap
// is the view behind them, as light. Blended as light, a little white over a
// darker view adds far more than it showed, and thin smoke was a glowing cloud
uniform sampler2D u_ParticleSceneMap;
uniform float     u_ParticleBlend;

// How much of what is behind (as light) the fragment's colour (as light) is to
// cover, blended as light, to show as alpha of it blended as shown did. Of
// their brightness, as one cover takes all three colours
float ParticleShownAlpha(vec3 colour, float alpha)
{
	const vec3 lum   = vec3(0.2126, 0.7152, 0.0722);
	vec3  behind = texture2D(u_ParticleSceneMap, gl_FragCoord.xy * r_FBufScale).rgb;
	float d      = max(dot(behind, lum), 0.0);
	float c      = max(dot(colour, lum), 0.0);
	float shown  = pow(mix(pow(d, 1.0 / 2.2), pow(c, 1.0 / 2.2), alpha), 2.2);

	// as bright as what is behind it: any cover shows the same
	if (abs(c - d) < 0.0001)
		return alpha;
	return clamp((shown - d) / (c - d), 0.0, 1.0);
}

varying vec2      var_DiffuseTex;

varying vec4      var_Color;
varying float     var_FogDist;

#if defined(USE_RTLIGHT)
varying vec3      var_RtPos;
varying vec3      var_RtNormal;
#endif
#if defined(USE_RTLIGHT_PARTICLES)
varying vec3      var_RtParticleLight;
varying float     var_RtParticleLive;
#endif

// Added in OPM: soft particles. u_SoftParticle is the distance to fade over
// (0: none), 1 to fade the colour (added on top) rather than the alpha, and the
// view's near and far planes; u_ScreenDepthMap the view's depth after the prepass
#if defined(USE_SOFTPARTICLES)
uniform sampler2D u_ScreenDepthMap;
uniform vec4      u_SoftParticle;

float SoftLinearDepth(float d)
{
	float n = u_SoftParticle.z, f = u_SoftParticle.w;
	return 2.0 * n * f / (f + n - (2.0 * d - 1.0) * (f - n));
}
#endif


void main()
{
	vec4 color  = texture2D(u_DiffuseMap, var_DiffuseTex);
	vec3 vcol   = Lin(var_Color.rgb);
	color.rgb   = Lin(color.rgb);

	float alpha = color.a * var_Color.a;
	vec3  rgb   = color.rgb * vcol;

#if defined(USE_RTLIGHT)
	// Added in OPM: the realtime lights (see RT_STAGE_* in tr_local.h)
	vec3 rtLight = vec3(0.0);
	// a lightmap stage's sky is read at its lightmap texel (the second
	// texture's below); the second's lighting is worked out there alone.
	// The side that faces the normal is GL's back face: Q3 culls GL_FRONT.
	rt_skyLM = var_DiffuseTex;
  #if defined(USE_RTLIGHT_PARTICLES)
	// dust and smoke were lit at their corners: not the lights' loop again
	// for every pixel of every layer (the else is the next if's)
	if (u_RtStage == RT_STAGE_PARTICLE || u_RtStage == RT_STAGE_PARTICLE_LIT)
		rtLight = var_RtParticleLight;
    #if !defined(RT_NO_PIXEL_LOOP)
	else
    #endif
  #endif
  // the slim program (GLSL_InitGenericShader) is for what does not run the
  // loop: it is not in it at all, as its registers alone slowed every pixel
  #if !defined(RT_NO_PIXEL_LOOP)
	if (u_RtStage != RT_STAGE_NONE && u_RtStage != RT_STAGE_LIGHTING2)
		rtLight = RtLight(var_RtPos, normalize(!gl_FrontFacing ? var_RtNormal : -var_RtNormal),
			u_RtStage != RT_STAGE_LIT && u_RtParams.y < 1.5);
  #endif

	if (u_RtStage == RT_STAGE_LIGHTING)
	{
		// the texture is the lighting: all of it live, the ambient stands in
		if (u_RtParams.y > 1.5)
			color.rgb = u_RtAmbient.rgb * RtAmbientOcclusion();
		rgb = RtDelta(color.rgb, rtLight) * vcol;
	}
	else if (u_RtStage == RT_STAGE_LIT || u_RtStage == RT_STAGE_PARTICLE_LIT)
	{
		// lit by its colour, worked out at run time without the lights
		rgb = color.rgb * (vcol + rtLight);
	}
	else if (u_RtStage == RT_STAGE_PARTICLE)
	{
		// Dust, smoke and spray keep their own colour (their effect's, or the
		// grid's light where they are), and the live lights add to it, a
		// blast's flash brightening them by no more than so much of it. With
		// all of the light live they were the ambient and the sun at them
		// instead, dark under an overcast (m3l1a), and a blast's light near
		// them whited them out a moment.
		rgb = color.rgb * RtDelta(vcol, min(rtLight, vcol * 0.75));
  #if defined(USE_RTLIGHT_PARTICLES)
		// Added in OPM: lit by the live light where it hangs, the map's
		// baked light taken out of its colour (generic_vp.glsl)
		if (var_RtParticleLive > 0.5)
			rgb = color.rgb * vcol * rtLight;
  #endif
	}
	else if (u_RtStage == RT_STAGE_LIT_BAKED)
	{
		// lit by a colour the map baked: all of it live, the ambient stands in
		vec3 base = u_RtParams.y > 1.5 ? u_RtAmbient.rgb * RtAmbientOcclusion() : vcol;
		rgb = color.rgb * RtDelta(base, rtLight);
	}
#endif

#if defined(USE_TCGEN)
	// As GL1's texture environment does it: the first texture takes the
	// vertex colour, then the second is modulated or added on top. Adding
	// still multiplies alpha.
	if (u_Texture1Env != 0)
	{
		vec4 color2 = texture2D(u_LightMap, var_Tex2);
		color2.rgb  = Lin(color2.rgb);

  #if defined(USE_RTLIGHT) && !defined(RT_NO_PIXEL_LOOP)
		// the second texture is the lighting
		if (u_RtStage == RT_STAGE_LIGHTING2)
		{
			if (u_RtParams.y > 1.5)
				color2.rgb = u_RtAmbient.rgb * RtAmbientOcclusion();
			rt_skyLM   = var_Tex2;
			color2.rgb = RtDelta(color2.rgb, RtLight(var_RtPos, normalize(!gl_FrontFacing ? var_RtNormal : -var_RtNormal), u_RtParams.y < 1.5));
		}
  #endif

		if (u_Texture1Env == 2)
			rgb += color2.rgb;
		else
			rgb *= color2.rgb;

		alpha *= color2.a;
	}
#endif

	if (u_AlphaTest == 1)
	{
		if (alpha == 0.0)
			discard;
	}
	else if (u_AlphaTest == 2)
	{
		if (alpha >= 0.5)
			discard;
	}
	else if (u_AlphaTest == 3)
	{
		if (alpha < 0.5)
			discard;
	}
	// Added in OPM: alpha to coverage (RB_AlphaToCoverage): the same cut, as a
	// ramp a pixel wide that the samples it covers smooth
	else if (u_AlphaTest == 4)
	{
		alpha = clamp((alpha - 0.5) / max(fwidth(alpha), 0.0001) + 0.5, 0.0, 1.0);
		if (alpha <= 0.0)
			discard;
	}
	
#if defined(USE_SOFTPARTICLES)
	if (u_SoftParticle.x > 0.0)
	{
		float behind = SoftLinearDepth(texture2D(u_ScreenDepthMap, gl_FragCoord.xy * r_FBufScale).r);
		float fade   = clamp((behind - SoftLinearDepth(gl_FragCoord.z)) / u_SoftParticle.x, 0.0, 1.0);
		if (u_SoftParticle.y > 0.5)
			rgb *= fade;
		else
			alpha *= fade;
	}
#endif

	gl_FragColor.rgb = rgb;
	gl_FragColor.a = alpha;

	// MOH:AA global distance fog, linear between the two params. When it is off
	// the renderer sets the range scale to zero, so the factor stays at zero.
	float fogFactor = clamp((var_FogDist - u_GlobalFogParams.x) * u_GlobalFogParams.y, 0.0, 1.0);
	gl_FragColor.rgb = Fog(gl_FragColor.rgb, u_GlobalFogColor.rgb, fogFactor * u_GlobalFogColor.a);

#if defined(USE_FROXEL_FOG)
	// Added in OPM: the light in the air between it and the eye
	gl_FragColor.rgb = FroxelFog(gl_FragColor.rgb, gl_FragColor.a);
#endif

	// Added in OPM: blended as shown, from its colour as it is now (fogged)
	if (u_ParticleBlend > 0.5)
		gl_FragColor.a = ParticleShownAlpha(gl_FragColor.rgb, gl_FragColor.a);
}
