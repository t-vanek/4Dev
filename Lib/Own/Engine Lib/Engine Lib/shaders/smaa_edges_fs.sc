$input v_texcoord0
#include <bgfx_shader.sh>
#include "world.sh"
#include "smaa.sh"
SAMPLER2D(s_tex0, 0);
void main()
{
	vec4 offset[3];
	SMAAEdgeDetectionVS(v_texcoord0.xy,offset);
	gl_FragColor = vec4(SMAALumaEdgeDetectionPS(v_texcoord0.xy,offset,s_tex0),0.0,1.0);
}
