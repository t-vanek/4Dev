#pragma once
#include <cmath>

// Camera-relative receiver volume for the 0..20 near split. Sweep the
// caster's bounding sphere away from the sun, clipping its centre line
// against the expanded receiver sphere and the four camera side planes.
struct TShadowVolume
{
	float eye[3], sun[3], planes[4][3];

	// vp contains rows of the translation-free camera projection.
	void Set(const float* camera, const float* light, const float* vp)
	{
		for(int j=0; j<3; ++j) { eye[j]=camera[j]; sun[j]=light[j]; }
		for(int i=0; i<4; ++i)
		{
			float length2 = 0;
			for(int j=0; j<3; ++j)
			{
				const float v = vp[12+j] + (i%2 ? -1 : 1)*vp[(i/2)*4+j];
				planes[i][j] = v;
				length2 += v*v;
			}
			const float length = std::sqrt(length2);
			if(length > 0) for(float& v : planes[i]) v /= length;
		}
	}

	bool Reaches(float x, float y, float z, float radius) const
	{
		const float p[] = {x-eye[0],y-eye[1],z-eye[2]};
		const auto dot = [](const float* a, const float* b) {
			return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];
		};
		const float along = dot(p,sun);
		const float range = 20.0f+radius;
		const float disc = range*range - dot(p,p) + along*along;
		if(disc < 0 || along-radius > 140.0f) return false;
		const float extent = std::sqrt(disc);
		float lo = std::fmax(0.0f,along-extent), hi = along+extent;
		if(hi < lo) return false;
		for(const auto& plane : planes)
		{
			const float d = dot(plane,p)+radius;
			const float speed = dot(plane,sun);
			if(speed > 0.00001f) hi = std::fmin(hi,d/speed);
			else if(speed < -0.00001f) lo = std::fmax(lo,d/speed);
			else if(d < 0) return false;
			if(hi < lo) return false;
		}
		return true;
	}
};
