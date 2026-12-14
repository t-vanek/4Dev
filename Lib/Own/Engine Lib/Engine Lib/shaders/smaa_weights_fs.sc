$input v_texcoord0
#include <bgfx_shader.sh>
#include "world.sh"
#include "smaa.sh"
SAMPLER2D(s_tex0, 0);
SAMPLER2D(s_tex1, 1);
SAMPLER2D(s_tex2, 2);
void main()
{
	vec4 offset[3];
	vec2 pixel;
	SMAABlendingWeightCalculationVS(v_texcoord0.xy,pixel,offset);
	gl_FragColor = SMAABlendingWeightCalculationPS(v_texcoord0.xy,pixel,offset,
		s_tex0,s_tex1,s_tex2,vec4(0.0,0.0,0.0,0.0));
}
