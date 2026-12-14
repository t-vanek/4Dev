$input v_color0, v_color1, v_texcoord0, v_texcoord1, v_fog, v_world
#include <bgfx_shader.sh>
#include "world.sh"
#include "landscape.sh"
SAMPLER2D(s_waterScene, 4);

vec3 projectRay(vec3 rayPoint)
{
	vec4 p = vec4(rayPoint, 1.0);
	float w = dot(p, u_scene[18]);
	vec2 uv = vec2(dot(p, u_scene[15]), dot(p, u_scene[16])) / max(w, 0.0001);
	return vec3(uv * vec2(0.5, -0.5) + 0.5 + u_scene[12].xy * 0.5, w);
}
void main()
{
	float t = u_scene[13].w;
	vec3 surface = v_world - u_scene[13].xyz;
	float d = length(surface);
	vec3 incident = surface / max(d, 0.001);
	// Filter each wave by its pixel footprint before it can alias at the
	// horizon. Keep slope changes below the grazing angle of the incoming ray.
	vec2 phase = vec2(dot(v_world.xz,vec2(2.3,1.8)),dot(v_world.xz,vec2(1.1,-3.3)));
	vec2 footprint = abs(dFdx(phase)) + abs(dFdy(phase));
	vec2 wave = vec2(sin(phase.x + 1.8*t), cos(phase.y - 1.4*t));
	wave *= 1.0 - smoothstep(vec2(0.35,0.35),vec2(2.7,2.7),footprint);
	float grazing = smoothstep(0.0,0.16,abs(incident.y));
	float strength = grazing * (1.0 - smoothstep(8.0,42.0,d));
	vec3 n = normalize(vec3(0.024*wave.x*strength, 1.0, 0.021*wave.y*strength));
	if (incident.y > 0.0) n = -n;
	vec2 uv = gl_FragCoord.xy * u_scene[12].xy;
	vec3 transmitted = refract(incident, n, 0.752);
	vec4 straight = texture2D(s_waterScene, uv);
	// A fixed ray length moves nearby silhouettes by dozens of pixels.
	// Limit distortion in screen space and reject taps on another surface.
	float thickness = max(0.0,straight.a - d);
	vec2 offset = (projectRay(surface + transmitted * min(0.25,thickness*0.25)).xy - uv) / u_scene[12].xy;
	// Even at a contact edge two surfaces can have almost equal depth.
	// Keep the near field anchored, then allow wider ripples farther away.
	float limit = mix(1.5,clamp(0.0035 / u_scene[12].y,2.0,8.0),smoothstep(5.0,12.0,d));
	offset *= min(1.0,limit / max(0.001,length(offset)));
	vec2 bent = uv + offset * u_scene[12].xy;
	vec4 refracted = texture2D(s_waterScene,bent);
	float tolerance = max(0.04,0.015 * min(straight.a,refracted.a));
	float sameLayer = 1.0 - smoothstep(tolerance,2.0*tolerance,abs(straight.a-refracted.a));
	float valid = sameLayer * smoothstep(0.0,0.16,refracted.a - d);
	vec4 below = mix(straight,refracted,valid);
	vec3 absorb = exp(-vec3(0.34, 0.15, 0.10) * clamp(below.a - d, 0.0, 5.0));
	vec3 base = mix(vec3(0.08,0.38,0.43), below.rgb, absorb);
	vec3 ray = reflect(incident, n);
	vec3 sky = mix(vec3(0.76,0.84,0.88), vec3(0.30,0.56,0.83), clamp(ray.y,0.0,1.0));
	// Match distant haze where the reflected ray meets the horizon.
	// Both the snapshot and aerialColor are in display space here.
	if (u_landscape[1].w > 0.5 && u_landscape[0].w >= 0.0 && incident.y < 0.0)
		sky = mix(sky, aerialColor(ray,1.0), 1.0 - smoothstep(0.0,0.45,ray.y));
	vec3 reflected = sky;
	// Refine the first depth crossing instead of jumping between coarse
	// taps. Reject large depth gaps and fade to sky at the edge of coverage.
	float confidence = 1.0 - smoothstep(24.0,56.0,d);
	float previous = 0.0;
	for (int i = 1; i <= 16; ++i)
	{
		if (confidence <= 0.0 || float(i) > u_scene[20].x) break;
		float travel = 0.17 * float(i*i);
		vec3 rayPoint = surface + ray * travel;
		vec3 hit = projectRay(rayPoint);
		vec2 edge = min(hit.xy, 1.0 - hit.xy);
		if (hit.z <= 0.0 || min(edge.x,edge.y) < 0.0) break;
		vec4 value = texture2DLod(s_waterScene, hit.xy, 0.0);
		float delta = length(rayPoint) - value.a;
		if (delta >= 0.0)
		{
			float stepSize = travel - previous;
			for (int j = 0; j < 4; ++j)
			{
				float mid = 0.5 * (previous + travel);
				vec3 probe = surface + ray * mid;
				vec2 sampleUV = projectRay(probe).xy;
				vec4 tap = texture2DLod(s_waterScene, sampleUV, 0.0);
				float gap = length(probe) - tap.a;
				if (gap < 0.0) previous = mid;
				else
				{
					travel = mid;
					delta = gap;
					value = tap;
					edge = min(sampleUV,1.0-sampleUV);
				}
			}
			float tolerance = 0.10 + stepSize * 0.10;
			confidence *= 1.0 - smoothstep(tolerance, 2.0*tolerance,delta);
			confidence *= smoothstep(0.03,0.24,travel) * (1.0 - smoothstep(32.0,43.5,travel));
			reflected = mix(sky, value.rgb, confidence * smoothstep(0.0, 0.08, min(edge.x,edge.y)));
			break;
		}
		previous = travel;
	}
	float fresnel = 0.025 + 0.975 * pow(1.0 - clamp(dot(-incident,n),0.0,1.0),5.0);
	float glint = pow(max(dot(ray,u_scene[14].xyz),0.0),160.0);
	vec3 color = mix(base, reflected, fresnel) + vec3(2.0,1.8,1.5) * glint;
	gl_FragColor = vec4(mix(straight.rgb, color, v_fog), 1.0);
}
