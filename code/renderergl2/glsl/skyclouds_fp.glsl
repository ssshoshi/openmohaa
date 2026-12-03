// Added in OPM: the sky's clouds (tr_skyclouds.c).
//
// SKY_BAKE: each texel of the dome image is a way to look (round the
// horizon across it, from a little under the horizon up to straight up
// along it, the rows thick near the horizon), marched through a layer of
// cloud over a round earth: the weather (where there is cloud, drifting with
// the wind) times a shape of cloud by height, eaten into by billows and
// wisps. Lit by the sun through the cloud toward it and by the sky's light,
// fading into the horizon's haze far off. Out: the light it sends this way
// and how much of the sky behind still shows.
//
// Otherwise the composite: each pixel where only the sky is (at the far
// plane) looks the dome up, and lays the clouds over the map's sky, or over
// a sky of the map's own colours where it is replaced.

#define PI 3.14159265

uniform vec4 u_SkyDome;      // width, height, how far under the horizon the dome starts (radians), one over its height

#if defined(SKY_BAKE)
uniform sampler2D u_SkyWeatherMap; // where there is cloud (tr.cloudShadowImage, the clouds' shadows read it so)
uniform sampler3D u_SkyShapeMap;   // billows
uniform sampler3D u_SkyDetailMap;  // wisps

uniform vec4 u_SkyCam;       // the eye, the ground's level
uniform vec4 u_SkyLayer;     // the layer's bottom and top over the ground, the earth's radius, the longest march
uniform vec4 u_SkyShape;     // the weather's cut (as the shadows), how tall the clouds grow (0-1 of the layer), extinction per unit, wisps
uniform vec4 u_SkyWeather;   // the weather's drift (image), one over the weather's size, steps
uniform vec4 u_SkyNoise;     // one over the billows' size, the wisps', how drawn out along the wind they are (streaks), the wind's yaw
uniform vec4 u_SkyNoiseOff;
uniform vec4 u_SkySunDir;    // toward the sun, how dark the bottoms are
uniform vec4 u_SkySun;       // its light, how much of the sky's light reaches into a cloud
uniform vec4 u_SkyAmbTop;    // the sky's light on the clouds' tops, how far the haze swallows them
uniform vec4 u_SkyAmbBottom; // on their bottoms (the ground's), how much they glow toward the sun (1 as a fair sky, less under a deck)
uniform vec4 u_SkyHorizon;   // the haze far off, a number a frame (the jitter's)

float Ign(vec2 p)
{
	return fract(52.9829189 * fract(dot(p, vec2(0.06711056, 0.00583715))));
}

// how far from the eye along dir the ray leaves the sphere at height h over
// the ground (the eye is under it): with the earth's radius in units the
// usual sums lose everything to cancellation, so they are done apart
float Shell(float camH, float dz, float h)
{
	float R    = u_SkyLayer.z;
	float b    = (R + camH) * dz;
	float c    = (camH - h) * (2.0 * R + camH + h);  // < 0: the eye is inside
	float disc = sqrt(max(b * b - c, 0.0));
	return b > 0.0 ? -c / (b + disc) : disc - b;
}

// a point's height over the round ground, from the ground under the eye
float Height(vec3 p)
{
	float R  = u_SkyLayer.z;
	vec2  d  = p.xy - u_SkyCam.xy;
	float z  = p.z - u_SkyCam.w;
	float d2 = dot(d, d);
	return (d2 + z * z + 2.0 * R * z) / (sqrt(d2 + (R + z) * (R + z)) + R);
}

// streaks: a place as the weather and billows have it, drawn out along the wind
vec2 Streak(vec2 xy)
{
	if (u_SkyNoise.z <= 0.0)
		return xy;
	vec2 w = vec2(cos(u_SkyNoise.w), sin(u_SkyNoise.w));
	vec2 n = vec2(-w.y, w.x);
	return w * (dot(xy, w) / (1.0 + u_SkyNoise.z)) + n * dot(xy, n);
}

// the weather image, smoothed between its texels: read straight, its few
// texels' straight lines from one to the next, cut sharply by the coverage,
// showed as a grid of diamonds
float WeatherTex(vec2 at)
{
	vec2 n = vec2(textureSize(u_SkyWeatherMap, 0));
	vec2 x = at * n - 0.5;
	vec2 i = floor(x);
	vec2 f = x - i;
	f = f * f * (3.0 - 2.0 * f);
	return texture(u_SkyWeatherMap, (i + f + 0.5) / n).r;
}

// where there is cloud, 0-1: the shadows read the same (shadowmask_fp.glsl),
// but for streaks
float Weather(vec2 xy)
{
	vec2  at = Streak(xy) * u_SkyWeather.z;
	float c  = WeatherTex(at + u_SkyWeather.xy) * 0.7
	         + WeatherTex(at * 2.6 + u_SkyWeather.xy * 1.7 + vec2(0.37, 0.61)) * 0.3;
	return smoothstep(u_SkyShape.x - 0.1, u_SkyShape.x + 0.1, c);
}

// how much cloud there is by height (0 the layer's bottom, 1 its top): flat
// bottoms, and the thicker the weather the taller they grow
float Profile(float h, float wm)
{
	float top = u_SkyShape.y * mix(0.5, 1.0, wm);
	// flat bottoms, rounding in toward the top
	return smoothstep(0.0, 0.05, h) * pow(clamp(1.0 - h / top, 0.0, 1.0), 0.65);
}

float Remap(float x, float a, float b)
{
	return clamp((x - a) / max(b - a, 1e-4), 0.0, 1.0);
}

float Density(vec3 p, float h, bool wisps)
{
	float wm = Weather(p.xy);
	float a  = wm * Profile(h, wm);
	if (a < 0.002)
		return 0.0;
	vec3  q     = vec3(Streak(p.xy), p.z) * u_SkyNoise.x;
	float shape = texture(u_SkyShapeMap, vec3(q.xy + u_SkyNoiseOff.xy, q.z)).r;
	float d     = Remap(shape, 1.0 - a, 1.0) * a;
	if (wisps && d > 0.0) {
		vec3  r   = p * u_SkyNoise.y;
		float det = texture(u_SkyDetailMap, vec3(r.xy + u_SkyNoiseOff.zw, r.z)).r;
		// wisps under them, billows over them
		float e   = mix(1.0 - det, det, clamp(h * 4.0, 0.0, 1.0)) * u_SkyShape.w;
		d = Remap(d, e, 1.0);
	}
	return d;
}

// Henyey-Greenstein, 1 where it scatters as much each way
float HG(float c, float g)
{
	float gg = g * g;
	return (1.0 - gg) / pow(1.0 + gg - 2.0 * g * c, 1.5);
}

void main()
{
	vec2 texel = gl_FragCoord.xy;
	vec2  uv  = texel / u_SkyDome.xy;
	float az  = uv.x * 2.0 * PI - PI;
	float el  = uv.y * uv.y * (0.5 * PI + u_SkyDome.z) - u_SkyDome.z;
	vec3  dir = vec3(cos(el) * cos(az), cos(el) * sin(az), sin(el));

	float camH = clamp(u_SkyCam.z - u_SkyCam.w, -20000.0, u_SkyLayer.x * 0.9);
	vec3  eye  = vec3(u_SkyCam.xy, u_SkyCam.w + camH);
	float base = u_SkyLayer.x, top = u_SkyLayer.y;

	float t0 = Shell(camH, dir.z, base);
	float t1 = Shell(camH, dir.z, top);
	// the ray under the horizon that never comes up to the layer
	if (t1 <= t0 || t0 > u_SkyLayer.w * 4.0) {
		gl_FragColor = vec4(0.0, 0.0, 0.0, 1.0);
		return;
	}
	t1 = min(t1, t0 + u_SkyLayer.w);

	float steps = u_SkyWeather.w;
	float ds    = (t1 - t0) / steps;
	// (a new jitter each time a texel is marched: the dome keeps a blend of them)
	float t     = t0 + ds * fract(Ign(texel) + u_SkyHorizon.w * 0.618034);
	vec3  L     = u_SkySunDir.xyz;
	float cosT  = dot(dir, L);
	// a bright edge toward the sun, a little back toward the eye
	float phase = mix(HG(cosT, 0.6 * u_SkyAmbBottom.w), HG(cosT, -0.2), 0.4);
	float thick = top - base;

	vec3  S = vec3(0.0);
	float T = 1.0;
	float wsum = 0.0, tsum = 0.0;

	for (int i = 0; i < 256; i++) {
		if (float(i) >= steps || T < 0.01)
			break;
		vec3  p = eye + dir * t;
		float h = (Height(p) - base) / thick;
		float d = Density(p, h, true);
		if (d > 0.0) {
			float sigma = d * u_SkyShape.z;
			// toward the sun: the cloud in the way, longer and longer strides
			float od = 0.0, stride = thick * 0.05;
			vec3  lp = p;
			for (int j = 0; j < 6; j++) {
				lp += L * stride;
				float lh = (Height(lp) - base) / thick;
				if (lh > 1.0)
					break;
				od += Density(lp, lh, j < 2) * stride;
				stride *= 1.7;
			}
			od *= u_SkyShape.z;
			// light scattered more than once (octaves, as Wrenninge's): it
			// gets deeper into a cloud and comes out duller and all round
			float sun = 0.0, k = 1.0;
			for (int o = 0; o < 3; o++) {
				sun += k * exp(-od * k) * mix(1.0, phase, k);
				k *= 0.5;
			}
			// a little dark where the light has not built up yet (the
			// cauliflower edges): seen only with the sun behind the eye, so
			// thin edges toward it, or across, do not go grey
			float powder = 1.0 - 0.4 * exp(-sigma * thick * 0.04) * clamp(0.5 - 0.5 * cosT, 0.0, 1.0);
			vec3  amb    = mix(u_SkyAmbBottom.rgb * u_SkySunDir.w, u_SkyAmbTop.rgb, clamp(h * 1.3, 0.0, 1.0))
			             * mix(u_SkySun.w, 1.0, clamp(h * 2.0, 0.0, 1.0));
			// thin cloud (its edges, wisps) is open to the sky all round, not
			// shut in under the rest: lit as by the sky over it
			amb = mix(amb, max(amb, u_SkyAmbTop.rgb), exp(-sigma * thick * 0.1));
			vec3  light  = u_SkySun.rgb * sun * powder + amb;
			float Ts     = exp(-sigma * ds);
			float took   = T * (1.0 - Ts);
			S    += light * took;
			wsum += took;
			tsum += took * t;
			T    *= Ts;
			t    += ds;
		} else {
			// nothing here: on a little faster
			t += ds * (Weather(p.xy) > 0.0 ? 1.0 : 1.6);
		}
		if (t > t1)
			break;
	}

	// far off they go into the haze over the horizon
	if (wsum > 0.0) {
		float dist = tsum / wsum;
		float f    = exp(-dist / u_SkyAmbTop.w);
		S = mix(u_SkyHorizon.rgb * (1.0 - T), S, f);
		T = mix(1.0 - (1.0 - T) * 0.95, T, f);
	}

	gl_FragColor = vec4(S, T);
}

#else

uniform sampler2D u_SkyDomeMap;
uniform sampler2D u_SkyGradientMap; // the map's sky round the horizon (across, wrapping) and up it

uniform vec3 u_ViewForward;
uniform vec3 u_ViewLeft;
uniform vec3 u_ViewUp;
uniform vec4 u_SkyView;      // the viewport's corner, one over its size
uniform vec4 u_SkyBlend;     // how much of the map's sky is replaced, the horizon (radians) under which the map's sky stays, over which the new one is whole, lightning
uniform vec4 u_SkySunDir;    // toward the sun, how big (cos)
uniform vec4 u_SkySun;       // the sun's disc, how much of its glow there is
uniform vec4 u_SkyTint;      // how grey the rain makes the sky, its light under the rain, the stars' brightness, the time

uniform float u_Linear;

uniform vec4 u_SkyFog;       // the map's distance fog: its colour, how high it reaches (a share of its distance; 0 none)

vec3 Lin(vec3 c)
{
	return u_Linear > 0.5 ? pow(max(c, vec3(0.0)), vec3(2.2)) : c;
}

// the dome read through a smooth (B-spline) filter, four reads: read
// straight, each of its texels is a few pixels across and the grain left
// in it shows as squares
vec4 Dome(vec2 uv)
{
	vec2 n  = u_SkyDome.xy;
	vec2 x  = uv * n - 0.5;
	vec2 i  = floor(x);
	vec2 f  = x - i;
	vec2 f2 = f * f, f3 = f2 * f;
	vec2 w0 = (1.0 - 3.0 * f + 3.0 * f2 - f3) / 6.0;
	vec2 w1 = (4.0 - 6.0 * f2 + 3.0 * f3) / 6.0;
	vec2 w2 = (1.0 + 3.0 * f + 3.0 * f2 - 3.0 * f3) / 6.0;
	vec2 w3 = f3 / 6.0;
	vec2 g0 = w0 + w1, g1 = w2 + w3;
	vec2 a  = (i - 0.5 + w1 / g0) / n;
	vec2 b  = (i + 1.5 + w3 / g1) / n;
	// (round the horizon it wraps; up it, kept off the ends)
	float lo = 0.5 * u_SkyDome.w, hi = 1.0 - 0.5 * u_SkyDome.w;
	a.y = clamp(a.y, lo, hi);
	b.y = clamp(b.y, lo, hi);
	return g0.y * (g0.x * textureLod(u_SkyDomeMap, a, 0.0) + g1.x * textureLod(u_SkyDomeMap, vec2(b.x, a.y), 0.0))
	     + g1.y * (g0.x * textureLod(u_SkyDomeMap, vec2(a.x, b.y), 0.0) + g1.x * textureLod(u_SkyDomeMap, b, 0.0));
}

float Hash3(vec3 p)
{
	p = fract(p * vec3(0.1031, 0.1030, 0.0973));
	p += dot(p, p.yxz + 33.33);
	return fract((p.x + p.y) * p.z);
}

// a night's stars: a point in a few of the cells of a grid round the eye,
// some brighter, a few warmer or bluer, twinkling a little
vec3 Stars(vec3 dir, float el)
{
	vec3  q    = dir * 420.0;
	vec3  cell = floor(q);
	float h    = Hash3(cell);
	if (h < 0.93)
		return vec3(0.0);
	vec3  at   = cell + 0.25 + 0.5 * vec3(Hash3(cell + 7.1), Hash3(cell + 13.7), Hash3(cell + 29.3));
	float d    = length(q - at);
	float mag  = pow((h - 0.93) / 0.07, 3.0);
	float size = 0.22 + 0.25 * mag;
	float b    = smoothstep(size, 0.0, d) * (0.25 + 1.75 * mag);
	float tw   = 0.75 + 0.25 * sin(u_SkyTint.w * (2.0 + 5.0 * Hash3(cell + 3.3)) + h * 60.0);
	vec3  tint = mix(vec3(0.75, 0.85, 1.0), vec3(1.0, 0.9, 0.75), Hash3(cell + 41.0));
	// thinner down at the horizon, through more air
	return tint * b * tw * smoothstep(0.02, 0.3, el);
}

void main()
{
	vec2  ndc = (gl_FragCoord.xy - u_SkyView.xy) * u_SkyView.zw * 2.0 - 1.0;
	vec3  dir = normalize(u_ViewForward - u_ViewLeft * ndc.x + u_ViewUp * ndc.y);
	float el  = asin(clamp(dir.z, -1.0, 1.0));
	float az  = atan(dir.y, dir.x);
	vec2  uv  = vec2(az / (2.0 * PI) + 0.5, sqrt(clamp((el + u_SkyDome.z) / (0.5 * PI + u_SkyDome.z), 0.0, 1.0)));
	uv.y = clamp(uv.y, 0.5 * u_SkyDome.w, 1.0 - 0.5 * u_SkyDome.w);
	vec4  c   = Dome(uv);

	// under the horizon the map's sky stays as it was painted (its hills, its trees)
	float band = smoothstep(u_SkyBlend.y, u_SkyBlend.z, el);
	vec3  S    = c.rgb * band;
	float T    = 1.0 - (1.0 - c.a) * band;

	// lightning, inside the clouds
	S += vec3(0.8, 0.85, 1.0) * u_SkyBlend.w * (1.0 - T) * 1.6;

	// the map's own sky, by height, with the sun in it
	float w    = u_SkyBlend.x * band;
	vec3  sky  = textureLod(u_SkyGradientMap, vec2(uv.x, clamp(el / (0.5 * PI), 0.5 / 32.0, 1.0 - 0.5 / 32.0)), 0.0).rgb;
	float grey = dot(sky, vec3(0.3, 0.55, 0.15));
	sky = mix(sky, vec3(grey), u_SkyTint.x) * u_SkyTint.y;
	float cs   = dot(dir, u_SkySunDir.xyz);
	vec3  glow = u_SkySun.rgb * (pow(max(cs, 0.0), 12.0) * 0.12 + pow(max(cs, 0.0), 300.0) * 0.5) * u_SkySun.w;
	vec3  disc = u_SkySun.rgb * smoothstep(u_SkySunDir.w - 0.00004, u_SkySunDir.w, cs) * 4.0 * u_SkySun.w;
	sky += glow + disc + vec3(0.8, 0.85, 1.0) * u_SkyBlend.w * 0.25;
	if (u_SkyTint.z > 0.0)
		sky += Stars(dir, el) * u_SkyTint.z;

	vec3  rgb = Lin(S) + T * w * Lin(sky);
	float a   = T * (1.0 - w);

	// the map's distance fog (its farplane): the world fades into it far
	// off, so the sky does at the horizon, as through a layer of it so
	// high (how far the eye sees through it, as the world's fog has it)
	if (u_SkyFog.w > 0.0) {
		float through = u_SkyFog.w / max(dir.z, 1e-3);
		float f       = dir.z <= 0.0 ? 1.0 : clamp(through, 0.0, 1.0);
		rgb = mix(rgb, Lin(u_SkyFog.rgb), f);
		a  *= 1.0 - f;
	}
	gl_FragColor = vec4(rgb, a);
}
#endif
