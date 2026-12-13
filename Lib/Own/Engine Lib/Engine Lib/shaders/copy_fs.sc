$input v_texcoord0
#include <bgfx_shader.sh>
#include "world.sh"
SAMPLER2D(s_tex0, 0);
void main()
{
	vec3 c = max(texture2D(s_tex0,v_texcoord0.xy).rgb,vec3(0.0,0.0,0.0));
	// Restore lit opaque color before drawing water, then convert the
	// composite to linear HDR for bloom. Depth and light are not sampled again.
	if (u_scene[12].w > 2.5) c *= c;
	gl_FragColor = vec4(c,1.0);
}
