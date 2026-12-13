$input v_color0, v_color1, v_texcoord0, v_texcoord1, v_fog, v_world
#include <bgfx_shader.sh>
SAMPLER2D(s_tex0, 0);
uniform vec4 u_cutout;
void main()
{
	if (u_cutout.x >= 0.0)
	{
		float a = texture2DBias(s_tex0, v_texcoord0.xy, u_cutout.z).a;
		if (u_cutout.y >= 0.0)
		{
			// Match the camera's modulated 8-bit alpha test for character materials.
			float coverage = floor(clamp(a * u_cutout.y, 0.0, 1.0) * 255.0 + 0.5);
			if (coverage < u_cutout.x + u_cutout.w) discard;
		}
		else if (a <= u_cutout.x) discard;
	}
	gl_FragColor = vec4(1.0, 1.0, 1.0, 1.0);
}
