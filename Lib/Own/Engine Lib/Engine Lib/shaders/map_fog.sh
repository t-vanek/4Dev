// Fog mode in w: 0 disabled, 1 original, 2 outdoor map with depth haze.
vec3 mapFog(vec3 rgb, vec4 fog, float visibility)
{
	if (fog.w < 1.5)
		return mix(fog.rgb,rgb,visibility);
	// Let distant surfaces retain contrast when legacy visibility reaches
	// zero. The lighting pass adds depth haze even beyond the map fog end.
	float t = clamp(1.0-visibility,0.0,1.0);
	float amount = 0.56*t*t*(3.0-2.0*t);
	float luminance = dot(fog.rgb,vec3(0.26,0.61,0.13));
	vec3 neutral = luminance*vec3(0.98,1.04,1.14);
	vec3 tint = mix(fog.rgb,neutral,0.68);
	return mix(rgb,tint,amount);
}
