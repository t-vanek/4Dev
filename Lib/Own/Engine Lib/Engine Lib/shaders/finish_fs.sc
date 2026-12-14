$input v_texcoord0
#include <bgfx_shader.sh>
#include "world.sh"
SAMPLER2D(s_tex0, 0);
SAMPLER2D(s_tex1, 1);

#if defined(SMAA_BLEND)
#include "smaa.sh"
SAMPLER2D(s_tex2, 2);
vec3 antialias(vec2 uv)
{
	vec4 offset;
	SMAANeighborhoodBlendingVS(uv,offset);
	return SMAANeighborhoodBlendingPS(uv,offset,s_tex0,s_tex2).rgb;
}
#else
float luma(vec3 c)
{
	return dot(c,vec3(0.299,0.587,0.114));
}
vec3 antialias(vec2 uv)
{
	vec2 px = u_scene[12].xy;
	vec3 c = texture2D(s_tex0,uv).rgb;
	if (u_scene[19].w <= 0.0) return c;
	float nw = luma(texture2D(s_tex0,uv-px).rgb);
	float ne = luma(texture2D(s_tex0,uv+vec2(px.x,-px.y)).rgb);
	float sw = luma(texture2D(s_tex0,uv+vec2(-px.x,px.y)).rgb);
	float se = luma(texture2D(s_tex0,uv+px).rgb);
	float lo = min(luma(c),min(min(nw,ne),min(sw,se)));
	float hi = max(luma(c),max(max(nw,ne),max(sw,se)));
	if (hi-lo < max(0.02,0.12*hi)) return c;
	vec2 dir = vec2(sw+se-nw-ne,nw+sw-ne-se);
	float reduce = max((nw+ne+sw+se)/32.0,0.0078125);
	// Thin lines and alternating texture detail have little coherent
	// gradient. Avoid blurring them across the entire search span.
	float strength = max(abs(dir.x),abs(dir.y)) / max(hi-lo,0.0001);
	float edge = smoothstep(0.35,1.2,strength);
	if (edge <= 0.0) return c;
	dir = clamp(dir/(min(abs(dir.x),abs(dir.y))+reduce),vec2(-3.0,-3.0),vec2(3.0,3.0))*px;
	vec3 a = 0.5*(texture2DLod(s_tex0,uv-dir/6.0,0.0).rgb + texture2DLod(s_tex0,uv+dir/6.0,0.0).rgb);
	vec3 b = 0.5*a + 0.25*(texture2DLod(s_tex0,uv-dir*0.5,0.0).rgb + texture2DLod(s_tex0,uv+dir*0.5,0.0).rgb);
	vec3 filtered = luma(b)<lo || luma(b)>hi ? a : b;
	return mix(c,filtered,min(1.0,0.78*edge*u_scene[19].w));
}
#endif
void main()
{
	vec2 uv = v_texcoord0.xy;
	// Quarter-resolution texture. Combine adjacent Gaussian taps with
	// linear filtering. Nine samples retain the old kernel's total energy.
	vec3 glow = vec3(0.0,0.0,0.0);
	if (u_scene[19].z > 0.0)
	{
		for (int x=-1; x<=1; ++x)
		for (int y=-1; y<=1; ++y)
		{
			vec2 offset = vec2(float(x),float(y));
			float weight = (x==0 ? 1.0 : 0.741866) * (y==0 ? 1.0 : 0.741866);
			glow += texture2D(s_tex1,uv+offset*4.729702*u_scene[12].xy).rgb * weight;
		}
	}
	vec3 c = max(antialias(uv) + glow * (0.018*u_scene[19].z),vec3(0.0,0.0,0.0)) * u_scene[20].y;
	// Preserve midtones and roll highlights above the knee into the SDR output.
	vec3 h = max(c - 0.58,vec3(0.0,0.0,0.0));
	c = min(c,vec3(0.58,0.58,0.58)) + 0.42*h/(0.42+h);
	gl_FragColor = vec4(sqrt(c),1.0);
}
