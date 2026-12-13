$input v_color0, v_color1, v_texcoord0, v_texcoord1, v_fog, v_world
#include <bgfx_shader.sh>
SAMPLER2D(s_tex0, 0);
uniform vec4 u_cutout;
void main()
{
	if (u_cutout.x >= 0.0 && texture2D(s_tex0, v_texcoord0.xy).a <= u_cutout.x)
		discard;
	gl_FragColor = vec4(1.0, 1.0, 1.0, 1.0);
}
