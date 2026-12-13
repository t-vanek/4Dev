// Eye and material (0 opaque, 1 distant skyline, 2 cutout foliage),
// direction to the sun and exterior flag, authored map fog tint.
uniform vec4 u_landscape[3];

vec3 aerialColor(vec3 relativePos, float dist)
{
	vec3 ray = relativePos / max(dist,0.001);
	vec3 fog = u_landscape[2].rgb;
	float brightness = smoothstep(0.03,0.54,dot(fog,vec3(0.26,0.61,0.13)));
	vec3 sky = mix(vec3(0.14,0.22,0.32),vec3(0.64,0.80,0.93),brightness);
	float altitude = smoothstep(-0.02,0.42,ray.y);
	sky *= mix(vec3(1.0,1.0,1.0),vec3(0.64,0.77,0.96),altitude);
	float forwardLight = pow(clamp(dot(ray,u_landscape[1].xyz),0.0,1.0),6.0);
	return mix(sky,fog,0.28) + vec3(0.11,0.072,0.036)*forwardLight*brightness;
}

#if defined(LANDSCAPE)
vec3 landscapeMaterial(vec3 color, vec3 worldPos)
{
	vec3 p = worldPos-u_landscape[0].xyz;
	float d = max(length(p),0.001);
	if (u_landscape[0].w < 1.5)
	{
		// Skyline meshes have no depth attachment contribution. Use their
		// actual distance and a denser layer of air at the valley floor.
		float valley = 1.0-smoothstep(-0.03,0.22,p.y/d);
		float haze = 1.0-exp(-d*0.0048);
		vec3 rock = color * vec3(0.94,0.89,1.08);
		return mix(rock,aerialColor(p,d),clamp(haze+0.12*valley,0.0,0.9));
	}
	// The map also uses cutouts for props. Only lift green leaf pixels.
	float value = max(max(color.r,color.g),color.b);
	float green = smoothstep(0.04,0.35,(color.g-color.b)/max(value,0.025));
	green *= 1.0-smoothstep(0.95,1.36,color.r/max(color.g,0.025));
	float shade = 1.0-smoothstep(0.13,0.56,value);
	float backlight = pow(max(dot(p/d,u_landscape[1].xyz),0.0),3.0);
	vec3 skylight = vec3(0.73,0.95,0.75) * (0.32 + 0.48*backlight);
	return color + sqrt(max(color,vec3(0.0,0.0,0.0))) * skylight *
		(green*shade*0.55*(1.0-smoothstep(38.0,88.0,d)));
}
#endif
