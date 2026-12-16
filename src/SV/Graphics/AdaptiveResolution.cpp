#include "AdaptiveResolution.hpp"

#include <algorithm>
#include <cmath>

namespace SV
{
	namespace
	{
		// GPU times averaged after a change before acting on them (they arrive a few frames late)
		constexpr int SETTLE_SAMPLES = 8;
		// Over the budget by this much: step down
		constexpr double OVER = 1.05;
		// A step up is tried when the frame, at STEP squared more cost, would still be this far
		// within the budget
		constexpr double ROOM = 0.9;
		constexpr int MIN_RAISE_WAIT = 60;
		constexpr int MAX_RAISE_WAIT = 960;
		// Stepping back down this soon after a step up counts as a failed step up
		constexpr int FAILED_RAISE = 30;
	}

	void AdaptiveResolution::SetStep(const int newStep)
	{
		step = newStep;
		scale = std::pow(STEP, (float)step);
		average = 0.0;
		samples = 0;
		affordable = 0;
	}

	void AdaptiveResolution::Update(const bool enabled, const uint64_t gpuFrame, const double gpuMilliseconds,
									const double budgetMilliseconds, const float qualityFactor, const bool rayMarched,
									const bool exact)
	{
		const bool newTime = gpuFrame != lastGpuFrame;
		lastGpuFrame = gpuFrame;
		if (!enabled)
		{
			if (step != 0)
				SetStep(0);
			raiseWait = MIN_RAISE_WAIT;
			return;
		}
		// The lowest step whose resolution is at least MIN_FACTOR (none below the quality's own
		// when that is already lower)
		const int maxStep = qualityFactor > MIN_FACTOR
			? (int)std::floor(std::log(MIN_FACTOR / qualityFactor) / std::log(STEP))
			: 0;
		if (step > maxStep)
			SetStep(maxStep);
		if (!rayMarched || !newTime || gpuMilliseconds <= 0.0 || budgetMilliseconds <= 0.0)
			return;

		samples++;
		sinceRaise++;
		average = samples == 1 ? gpuMilliseconds : average + (gpuMilliseconds - average) * 0.2;
		if (samples < SETTLE_SAMPLES)
			return;

		if (average > budgetMilliseconds * OVER && step < maxStep)
		{
			// Far over: two steps at once
			const int steps = average > budgetMilliseconds * 1.5 ? 2 : 1;
			if (sinceRaise < FAILED_RAISE)
				raiseWait = std::min(raiseWait * 2, MAX_RAISE_WAIT);
			SetStep(std::min(step + steps, maxStep));
			return;
		}
		const bool room = exact ? average / (STEP * STEP) < budgetMilliseconds * ROOM
								: average < budgetMilliseconds * OVER;
		if (step > 0 && room)
		{
			if (++affordable >= raiseWait)
			{
				SetStep(step - 1);
				sinceRaise = 0;
			}
		}
		else
			affordable = 0;
		// Holding steady for long: give steps up their shortest wait again
		if (sinceRaise > MAX_RAISE_WAIT * 2)
			raiseWait = MIN_RAISE_WAIT;
	}
}
