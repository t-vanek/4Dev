#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>

class CTachyonMesh;

// Per instance and mesh, never shared by two characters with the same model.
struct TVisualLod
{
	const CTachyonMesh* mesh;
	uint64_t frame = 0;
	unsigned serial = 0;
	float scale = 0;
	int raw = 0, shown = 0;

	template<class Distances>
	static int Select(const Distances& thresholds, float factor, float distance, int current, int previous)
	{
		// First sight, discontinuities and jumps over an entire level use the authored choice.
		if((current != previous+1 && current != previous-1) || !(factor > 0)) return current;
		float last = 0;
		for(float d : thresholds)
		{
			if(!(d > last)) return current;
			last = d;
		}
		const int i = (std::min)(current,previous);
		if(i < 0 || i >= int(thresholds.size())) return current;
		const float boundary = factor * thresholds[i];
		float gap = boundary - (i ? factor * thresholds[i-1] : 0);
		if(i+1 < int(thresholds.size())) gap = (std::min)(gap,factor * thresholds[i+1] - boundary);
		const float margin = (std::min)({0.75f,0.03f * boundary,0.25f * gap});
		if(current > previous ? distance < boundary + margin : distance > boundary - margin)
			return previous;
		return current;
	}
};
