#include <cmath>
#include <numbers>

#include "SV/Universe/TidalDisruption.hpp"
#include "Test.hpp"

using namespace SV;

namespace
{
	constexpr double GM = 0.5; // In Schwarzschild radii and the time light takes to cross one

	double Energy(const TidalParameters& p, const double share, const double time)
	{
		const double step = 1e-3;
		const glm::dvec2 position = TidalOrbit(p, share, time).position;
		const glm::dvec2 velocity = (TidalOrbit(p, share, time + step).position - TidalOrbit(p, share, time - step).position) / (2.0 * step);
		return 0.5 * glm::dot(velocity, velocity) - GM / glm::length(position);
	}
}

TEST(TidalDebrisKeepsItsEnergy)
{
	const TidalParameters p;
	for (const double share : { 1.0, 0.4, 0.0, -0.4, -1.0 })
	{
		for (const double time : { -200.0, -20.0, 15.0, 300.0, 900.0 })
			CHECK_NEAR(Energy(p, share, time), -share * GM / (2.0 * p.boundOrbit), 1e-6);
	}
}

TEST(TidalDebrisPassesTheNearestPoint)
{
	const TidalParameters p;
	for (const double share : { 1.0, 0.0, -1.0 })
	{
		const glm::dvec2 nearest = TidalOrbit(p, share, 0.0).position;
		CHECK_NEAR(glm::length(nearest), (double)p.pericentre, 1e-6);
		CHECK(glm::length(TidalOrbit(p, share, 5.0).position) > p.pericentre);
		CHECK(glm::length(TidalOrbit(p, share, -5.0).position) > p.pericentre);
	}
	// The most tightly bound comes back after its period, turned on by relativity
	const double period = 2.0 * std::numbers::pi * std::sqrt(std::pow((double)p.boundOrbit, 3.0) / GM);
	const TidalOrbitPoint back = TidalOrbit(p, 1.0, period);
	CHECK_NEAR(glm::length(back.position), (double)p.pericentre, 1e-3);
	CHECK_NEAR(back.turns, 1.0, 1e-9);
	const TidalOrbitPoint after = TidalOrbit(p, 1.0, 1.5 * period), before = TidalOrbit(p, 1.0, 0.5 * period);
	const double turned = std::acos(glm::dot(glm::normalize(after.position), glm::normalize(before.position)));
	CHECK_NEAR(turned, 3.0 * std::numbers::pi / (p.pericentre * (2.0 - p.pericentre / p.boundOrbit)), 1e-3);
}

TEST(TidalStoryIsSmooth)
{
	const TidalParameters p;
	double last = TidalTime(p, 0.0);
	for (double seconds = 0.05; seconds < TIDAL_STORY_LENGTH; seconds += 0.05)
	{
		const double time = TidalTime(p, seconds);
		CHECK(time > last);
		last = time;
		const TidalState state = GetTidalState(p, seconds);
		CHECK(state.disc >= 0.0f && state.disc <= 1.0f);
		CHECK(state.flare >= 0.0f && state.flare <= 1.0f);
		for (size_t i = 0; i < STREAM_POINTS && state.streamDensity > 0.0f; i++)
		{
			CHECK(std::isfinite(state.stream[i].x) && std::isfinite(state.stream[i].z) && state.stream[i].w > 0.0f);
			CHECK(state.gas[i].x >= 0.0f && state.gas[i].y > 0.0f);
		}
	}
	// Whole at first, gone by the end, and dark at both so it can start again
	CHECK(GetTidalState(p, 1.0).starRadius > 0.0f);
	CHECK(GetTidalState(p, 20.0).starRadius == 0.0f);
	CHECK(GetTidalState(p, 0.0).fade < 0.01f);
	CHECK(GetTidalState(p, TIDAL_STORY_LENGTH - 0.01).fade < 0.01f);
}
