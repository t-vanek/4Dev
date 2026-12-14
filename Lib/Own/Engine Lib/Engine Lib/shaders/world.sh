// Camera matrices omit translation. Reconstructed vectors are eye-relative
// in world axes. Only the two light projections take absolute world points.
// [0..3] inverse camera, [4..11] sun, [12] viewport, [13] eye/time,
// [14] direction to sun/projection scale, [15..18] camera projection.
// [19] CSM enabled, SSAO samples, bloom strength, FXAA enabled.
// [20] reflection steps, exposure, CSM fade end, terrain sheen scale
// (-1 disables world sheen for diagnosis, -2 visualizes the terrain tag).
uniform vec4 u_scene[21];

vec3 relativePositionAt(vec2 uv, float z)
{
	vec4 p = vec4((uv - u_scene[12].xy * 0.5) * vec2(2.0, -2.0) + vec2(-1.0, 1.0), z, 1.0);
	vec4 q = vec4(dot(p, u_scene[0]), dot(p, u_scene[1]), dot(p, u_scene[2]), dot(p, u_scene[3]));
	return q.xyz / max(q.w, 0.000001);
}
