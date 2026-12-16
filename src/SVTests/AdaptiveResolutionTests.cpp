#include <cmath>

#include "SV/Graphics/AdaptiveResolution.hpp"
#include "Test.hpp"

using SV::AdaptiveResolution;

namespace
{
	// A ray march whose GPU time is `fixed` plus `marched` at full resolution, falling with the
	// resolution's pixels: runs `frames` frames at an 8.3 ms budget (120 Hz), High quality
	void Run(AdaptiveResolution& adaptive, uint64_t& frame, const int frames, const double fixed, const double marched,
			 const bool rayMarched = true)
	{
		for (int i = 0; i < frames; i++)
		{
			const double scale = adaptive.GetScale();
			adaptive.Update(true, ++frame, fixed + marched * scale * scale, 1000.0 / 120.0, 1.0f, rayMarched);
		}
	}
}

TEST(AdaptiveResolutionStepsDownToTheBudget)
{
	AdaptiveResolution adaptive;
	uint64_t frame = 0;
	// 16 ms at full resolution: about 0.7 of the pixels each way fits in 8.3 ms less the headroom
	Run(adaptive, frame, 600, 1.0, 15.0);
	const double time = 1.0 + 15.0 * adaptive.GetScale() * adaptive.GetScale();
	CHECK(adaptive.GetStep() > 0);
	CHECK(time < 1000.0 / 120.0 * 1.05);
	// And not lower than it needs: a step up would be over
	const double up = 1.0 + 15.0 * std::pow(adaptive.GetScale() / AdaptiveResolution::STEP, 2.0);
	CHECK(up > 1000.0 / 120.0 * 0.9);
}

TEST(AdaptiveResolutionStopsAtItsLowest)
{
	AdaptiveResolution adaptive;
	uint64_t frame = 0;
	Run(adaptive, frame, 600, 1.0, 1000.0);
	CHECK(adaptive.GetScale() >= AdaptiveResolution::MIN_FACTOR);
	CHECK(adaptive.GetScale() * AdaptiveResolution::STEP < AdaptiveResolution::MIN_FACTOR);
}

TEST(AdaptiveResolutionRisesWhenThereIsRoom)
{
	AdaptiveResolution adaptive;
	uint64_t frame = 0;
	Run(adaptive, frame, 300, 1.0, 40.0);
	CHECK(adaptive.GetStep() > 0);
	// The scene gets cheaper: back to full resolution
	Run(adaptive, frame, 2000, 1.0, 2.0);
	CHECK(adaptive.GetStep() == 0);
}

TEST(AdaptiveResolutionHoldsWithoutRayMarching)
{
	AdaptiveResolution adaptive;
	uint64_t frame = 0;
	Run(adaptive, frame, 300, 1.0, 40.0);
	const int step = adaptive.GetStep();
	// Frames with no ray march (whatever their time) leave it be
	Run(adaptive, frame, 2000, 0.5, 0.0, false);
	CHECK(adaptive.GetStep() == step);
	// Turned off: full resolution
	adaptive.Update(false, ++frame, 1.0, 8.3, 1.0f, true);
	CHECK(adaptive.GetScale() == 1.0f);
}

TEST(AdaptiveResolutionDoesNotOscillateOften)
{
	// Just over the budget at full resolution, just under one step down: steps up keep failing,
	// and are tried less and less often
	AdaptiveResolution adaptive;
	uint64_t frame = 0;
	int changes = 0, last = 0;
	for (int i = 0; i < 6000; i++)
	{
		Run(adaptive, frame, 1, 0.0, 9.0);
		if (adaptive.GetStep() != last)
			changes++;
		last = adaptive.GetStep();
	}
	// 6000 frames (50 s at 120 Hz): a handful of tries, not one a second
	CHECK(changes <= 12);
}
