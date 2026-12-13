$input v_texcoord0
#include <bgfx_shader.sh>
#include "world.sh"
SAMPLER2D(s_tex0, 0);
void main()
{
	vec3 glow = vec3(0.0,0.0,0.0);
	for (int x=-1; x<=1; ++x)
	for (int y=-1; y<=1; ++y)
	{
		vec3 c = texture2D(s_tex0,v_texcoord0.xy+vec2(float(x),float(y))*1.6*u_scene[12].xy).rgb;
		glow += c * smoothstep(0.72,1.28,max(c.x,max(c.y,c.z)));
	}
	gl_FragColor = vec4(glow/9.0,1.0);
}
