// Added in OPM: the depth what is blended over r_taa's blend is tested
// against (tr_taa.c, RB_TaaOpaqueDone).
//
// The blend is of frames each drawn from a camera nudged a fraction of a
// pixel; the depth is this frame's alone, nudged. Water, glass and smoke drawn
// after, without the nudge, were cut by it up to a pixel short of the blended
// edge of everything in front of them, and there the blend of what is behind
// them showed: a thin bright line round a rifle over water or smoke. Each pixel
// takes the farthest depth round it instead, so they reach in under the edge.
//
// Not where the thing in front is three pixels or less across (a wire, a twig,
// a rifle's front sight): taken in from both sides it would be all but gone
// from the depth, and the smoke behind it drawn over it.

uniform sampler2D u_ScreenDepthMap; // this frame's depth (the soft particles' copy)
uniform vec4      u_BloomTexel;     // one over the image's width and height, its width and height

varying vec2 var_Tex;
varying vec2 var_View;

float DepthAt(float x, float y)
{
	return texture2D(u_ScreenDepthMap, var_Tex + vec2(x, y) * u_BloomTexel.xy).r;
}

// how many pixels one way until it is farther than past, 4 for three or more
float Until(vec2 way, float past)
{
	if (DepthAt(way.x, way.y) > past)
		return 1.0;
	if (DepthAt(2.0 * way.x, 2.0 * way.y) > past)
		return 2.0;
	return DepthAt(3.0 * way.x, 3.0 * way.y) > past ? 3.0 : 4.0;
}

void main()
{
	float own = DepthAt(0.0, 0.0);
	float far = own;

	for (int y = -1; y <= 1; y++)
	{
		for (int x = -1; x <= 1; x++)
			far = max(far, DepthAt(float(x), float(y)));
	}

	// one less the depth goes as one over the distance: a tenth farther than the pixel
	float past = 1.0 - (1.0 - own) / 1.1;
	if (far > past)
	{
		float across = Until(vec2(-1.0, 0.0), past) + Until(vec2(1.0, 0.0), past);
		float up     = Until(vec2(0.0, -1.0), past) + Until(vec2(0.0, 1.0), past);
		if (min(across, up) <= 4.0)
			far = own;
	}

	gl_FragDepth = far;
	gl_FragColor = vec4(0.0);
}
