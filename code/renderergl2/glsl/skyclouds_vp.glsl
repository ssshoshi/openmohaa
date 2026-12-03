// Added in OPM: the sky's clouds (tr_skyclouds.c): a quad over the sky's dome
// image (SKY_BAKE) or over the view, at the far plane, where only the sky is
// left at the depth of it (the composite)
attribute vec4 attr_Position;
attribute vec4 attr_TexCoord0;

void main()
{
	gl_Position = vec4(attr_Position.xy, 1.0, 1.0);
}
