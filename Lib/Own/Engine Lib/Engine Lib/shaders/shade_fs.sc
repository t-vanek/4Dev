$input v_texcoord0
#include <bgfx_shader.sh>
#include "world.sh"
#include "landscape.sh"
SAMPLER2D(s_tex0, 0);
SAMPLER2D(s_tex1, 1);
SAMPLER2D(s_tex2, 2);
SAMPLER2D(s_tex3, 3);
uniform vec4 u_shadowOptions; // x: legacy UV offset, y: omit actor AO, z: refined shadows

vec3 samplePoint(vec2 uv)
{
	return relativePositionAt(uv, texture2D(s_tex1,uv).r);
}
vec3 shorter(vec3 a, vec3 b)
{
	return dot(a,a) < dot(b,b) ? a : b;
}
// Normalized weights for samples -1..2. The cubic near filter keeps
// narrow shadows legible while crossing texel boundaries smoothly.
vec4 shadowWeights(float t, bool nearMap)
{
	float s = 1.0-t;
	if (nearMap && u_shadowOptions.z > 0.5)
		return vec4(s*s*s,4.0-6.0*t*t+3.0*t*t*t,4.0-6.0*s*s+3.0*s*s*s,t*t*t) / 6.0;
	return vec4(s,1.0,1.0,t) / 3.0;
}
float visibility(vec3 coord, float bias, bool nearMap)
{
	// ffp_vs skips the camera half-pixel correction in the light pass.
	vec2 uv = coord.xy * vec2(0.5,-0.5) + 0.5 + u_shadowOptions.x*0.5*u_scene[12].xy;
	float pitch = u_scene[12].z;
	vec2 grid = uv / pitch - 0.5;
	vec2 start = floor(grid);
	vec2 blend = grid - start;
	vec4 wx = shadowWeights(blend.x,nearMap);
	vec4 wy = shadowWeights(blend.y,nearMap);
	float visible = 0.0;
	for (int x = -1; x <= 2; ++x)
	for (int y = -1; y <= 2; ++y)
	{
		vec2 offset = vec2(float(x),float(y));
		vec2 tap = (start + offset + 0.5) * pitch;
		float depth = nearMap ? texture2DLod(s_tex2,tap,0.0).r : texture2DLod(s_tex3,tap,0.0).r;
		visible += wx[x+1]*wy[y+1]*step(coord.z - bias,depth);
	}
	return visible;
}
vec3 shade(vec2 uv, vec3 p, vec3 color, bool actor, float ground)
{
	vec2 dx = vec2(u_scene[12].x,0.0);
	vec2 dy = vec2(0.0,u_scene[12].y);
	vec3 a = shorter(samplePoint(uv+dx)-p,p-samplePoint(uv-dx));
	vec3 b = shorter(samplePoint(uv+dy)-p,p-samplePoint(uv-dy));
	vec3 n = cross(a,b);
	n *= inversesqrt(max(dot(n,n),1e-16));
	vec3 eye = -p;
	float dist = max(length(eye),0.01);
	if (dot(eye,n)<0.0) n = -n;
	float ao = 0.0;
	if (u_scene[19].y > 0.0 && (!actor || u_shadowOptions.y < 0.5))
	{
		float pixelRadius = clamp(0.7 * u_scene[14].w / dist, 2.0, 42.0);
		vec2 axis = vec2(1.0,0.0);
		for (int i=0; i<10; ++i)
		{
			if (float(i) >= u_scene[19].y) break;
			vec2 offset = axis * u_scene[12].xy * (pixelRadius * (float(i)+1.0)/u_scene[19].y);
			vec3 v = samplePoint(uv+offset)-p;
			float r = max(length(v),0.001);
			ao += max(dot(n,v)/r-0.09,0.0) * max(1.0-r/0.85,0.0);
			axis = vec2(-0.737*axis.x - 0.676*axis.y,0.676*axis.x - 0.737*axis.y);
		}
	}
	ao *= 10.0 / max(1.0,u_scene[19].y);
	vec3 sun = u_scene[14].xyz;
	float diffuse = max(dot(n,sun),0.0);
	float shadow = 1.0;
	if (dist < u_scene[20].z && u_scene[19].x > 0.0)
	{
		vec4 q = vec4(p + u_scene[13].xyz,1.0);
		vec3 closeP = vec3(dot(q,u_scene[4]),dot(q,u_scene[5]),dot(q,u_scene[6]));
		vec3 farP = vec3(dot(q,u_scene[8]),dot(q,u_scene[9]),dot(q,u_scene[10]));
		float bias = 0.00018 + 0.00048 * (1.0-diffuse);
		float v0 = dist < 20.0 ? visibility(closeP,bias,true) : 1.0;
		float v1 = dist > 16.0 ? visibility(farP,bias*3.4,false) : 1.0;
		shadow = mix(mix(v0,v1,smoothstep(16.0,20.0,dist)),1.0,smoothstep(u_scene[20].z-min(16.0,u_scene[20].z*0.25),u_scene[20].z,dist));
	}
	// The character pass already lit interpolated skin normals. A second
	// specular term from depth normals would reveal individual triangles.
	if (actor)
	{
		// Avoid crushing folds and eye sockets where contact occlusion
		// overlaps a cast shadow. Preserve the first part of the AO curve.
		float occlusion = 0.06*ao;
		if (u_shadowOptions.z > 0.5)
			occlusion /= 1.0 + 4.0*occlusion;
		return color * mix(0.82,1.0,smoothstep(0.10,0.90,shadow)) * (1.0-occlusion);
	}
	// Retain ambient light under the canopy and attenuate direct sunlight.
	shadow = mix(0.08,1.0,shadow);
	vec3 hemi = mix(vec3(0.78,0.71,0.66),vec3(0.82,0.90,1.04),n.y*0.5+0.5);
	float sheen = pow(max(dot(reflect(-sun,n),eye/dist),0.0),32.0);
	sheen *= u_scene[20].w < 0.0 ? 0.0 : mix(1.0,u_scene[20].w,ground);
	vec3 light = hemi * (0.62 + 0.10*shadow) + vec3(1.0,0.94,0.82) * (0.18 + 0.41*diffuse) * shadow;
	vec3 lit = color * light * max(0.5,1.0-ao*0.16) + 0.085 * sheen * diffuse * shadow;
	return mix(lit,color,smoothstep(58.0,108.0,dist));
}
void main()
{
	vec2 uv = v_texcoord0.xy;
	float z = texture2D(s_tex1,uv).r;
	vec4 scene = texture2D(s_tex0,uv);
	vec3 c = max(scene.rgb,vec3(0.0,0.0,0.0));
	// Legacy materials are authored in display space. Light in linear space.
	c *= c;
	vec3 p = relativePositionAt(uv,z);
	if (z < 1.0)
	{
		float d = length(p);
		// Beyond this point shade() has fully faded out. Skip its depth taps.
		// 0 = actor, 191/255 = opaque ground, 1 = ordinary scenery.
		// Leave room for half precision and soften partially covered pixels.
		float ground = 1.0 - smoothstep(0.002,0.04,abs(scene.a - 191.0/255.0));
		if (d < 108.0) c = shade(uv,p,c,scene.a < 0.5,ground);
		if (u_landscape[1].w > 0.5 && d > 32.0)
		{
			vec3 haze = aerialColor(p,d);
			float amount = 0.40 * (1.0-exp(-0.006*(d-32.0)));
			c = mix(c,haze*haze,amount*smoothstep(32.0,68.0,d));
		}
		if (u_scene[20].w < -1.5)
			c = mix(c * 0.15,vec3(0.0,0.8,0.55),ground);
	}
	if (u_scene[12].w > 1.5)
	{
		float d = z < 1.0 ? min(60000.0,length(p)) : 60000.0;
		gl_FragColor = vec4(sqrt(max(c,vec3(0.0,0.0,0.0))),d);
	}
	else gl_FragColor = vec4(c,1.0);
}
