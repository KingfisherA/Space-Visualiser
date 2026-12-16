#pragma once
#include <cstdint>

namespace SV
{
	// Keeps the ray-marched scenes within the frame time: steps their resolution down while the
	// GPU's frame takes longer than the budget, and back up once a step up looks affordable. Each
	// step changes the resolution by STEP each way (its cost by about STEP squared); a change
	// re-creates the render targets, so steps wait for the GPU's times to settle, and a step up
	// that has to be undone waits twice as long before the next try.
	class AdaptiveResolution
	{
	public:
		static constexpr float STEP = 0.85f;
		// The lowest resolution, as a fraction of a pixel a point at the display's resolution
		// (Low's is 0.5)
		static constexpr float MIN_FACTOR = 0.35f;

		// Once a frame. `gpuFrame` counts the GPU's finished frames (its time `gpuMilliseconds`
		// is new when it changes); `budgetMilliseconds` is the frame time to keep within;
		// `qualityFactor` is the volumetric quality's (VolumetricQualityFactor); `rayMarched`,
		// whether the last frame ray-marched a scene (the resolution is held when not). Without the
		// GPU's times, `exact` is false and the times are whole frames': with v-sync they are never
		// under the refresh, so there is no telling the room for a step up, which is then tried
		// whenever frames keep up (and given up for longer each time it fails).
		void Update(bool enabled, uint64_t gpuFrame, double gpuMilliseconds, double budgetMilliseconds,
					float qualityFactor, bool rayMarched, bool exact = true);

		// The fraction of the volumetric quality's resolution to draw at
		[[nodiscard]] float GetScale() const { return scale; }
		[[nodiscard]] int GetStep() const { return step; }
		[[nodiscard]] double GetAverage() const { return average; }

	private:
		void SetStep(int newStep);

		int step = 0;
		float scale = 1.0f;
		uint64_t lastGpuFrame = 0;
		double average = 0.0;
		int samples = 0;        // GPU times averaged since the last change
		int affordable = 0;     // Samples in a row with room for a step up
		int raiseWait = 60;     // Samples with room needed before a step up
		int sinceRaise = 1000;  // Samples since the last step up
	};
}
