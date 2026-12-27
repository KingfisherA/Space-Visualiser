#include <algorithm>
#include <cmath>

#include "SV/Universe/JupiterClouds.hpp"
#include "Test.hpp"

using namespace SV;

namespace
{
	constexpr double DEGREES = 3.14159265358979323846 / 180.0;

	size_t CountOf(const JupiterVortices& vortices, const JupiterVortexKind kind)
	{
		const std::vector<JupiterVortex>& list = vortices.Get();
		return (size_t)std::count_if(list.begin(), list.end(), [kind](const JupiterVortex& vortex) { return vortex.kind == kind; });
	}

	bool AreSame(const JupiterVortices& a, const JupiterVortices& b)
	{
		return std::equal(a.Get().begin(), a.Get().end(), b.Get().begin(), b.Get().end(), [](const JupiterVortex& x, const JupiterVortex& y)
						  { return x.longitude == y.longitude && x.latitude == y.latitude && x.radiusEast == y.radiusEast; });
	}
}

TEST(JupiterWindsAlternate)
{
	// Eastwards at the equator and in the North Temperate Belt's jet, westwards either side of the
	// Great Red Spot's north; 100 m/s is 0.005 of the radius an hour
	CHECK(GetJupiterWind(0.0) > 0.003);
	CHECK_NEAR(GetJupiterWind(23.7 * DEGREES), 0.0073, 0.0002);
	CHECK(GetJupiterWind(17.3 * DEGREES) < 0.0);
	CHECK(GetJupiterWind(-19.3 * DEGREES) < -0.002);
	CHECK(GetJupiterWind(-26.6 * DEGREES) > 0.002);
	CHECK_NEAR(GetJupiterWind(90.0 * DEGREES), 0.0, 1e-9);
}

TEST(JupiterVorticesRepeat)
{
	JupiterVortices a(11), b(11), c(12);
	for (int i = 0; i < 2000; i++)
	{
		a.Advance(0.4);
		b.Advance(0.4);
		c.Advance(0.4);
	}
	CHECK(AreSame(a, b));
	CHECK(!AreSame(a, c));
}

TEST(JupiterVorticesStayInBounds)
{
	JupiterVortices vortices;
	const size_t ovals = CountOf(vortices, JupiterVortexKind::WhiteOval);
	const size_t barges = CountOf(vortices, JupiterVortexKind::BrownBarge);
	for (int i = 0; i < 40000; i++) // Nearly two years
	{
		vortices.Advance(0.4);
		bool good = vortices.Get().size() <= JupiterVortices::MAX_VORTICES;
		for (const JupiterVortex& vortex : vortices.Get())
		{
			good &= std::abs(vortex.longitude) <= 180.001 * DEGREES && std::abs(vortex.latitude) <= 90.001 * DEGREES;
			good &= std::isfinite(vortex.radiusEast) && vortex.radiusNorth > 0.0f && vortex.radiusEast < 20.0 * DEGREES;
			good &= vortex.strength >= 0.0f && vortex.strength <= 1.0f;
		}
		CHECK(good);
		if (!good)
			return;
	}
	// The named ones last, and there are still small ones
	CHECK(CountOf(vortices, JupiterVortexKind::GreatRedSpot) == 1);
	CHECK(CountOf(vortices, JupiterVortexKind::WhiteOval) == ovals);
	CHECK(CountOf(vortices, JupiterVortexKind::BrownBarge) == barges);
	CHECK(CountOf(vortices, JupiterVortexKind::PolarCyclone) == 15);
	CHECK(CountOf(vortices, JupiterVortexKind::Small) > 5);
}

TEST(JupiterVorticesMerge)
{
	JupiterVortices vortices;
	// Into the Great Red Spot: a small one turning its way
	const JupiterVortex spot = vortices.Get().front();
	CHECK(spot.kind == JupiterVortexKind::GreatRedSpot);
	CHECK(spot.speed > 0.0f); // Anticlockwise
	JupiterVortex small = vortices.Get().back();
	small.longitude = spot.longitude;
	small.latitude = small.homeLatitude = spot.latitude;
	small.wander = 0.0f;
	small.speed = 0.5f * spot.speed;
	small.radiusEast = small.radiusNorth = 0.03f;
	small.restingArea = small.GetArea();
	small.lifetime = 1000.0;
	small.age = 500.0;
	vortices.Add(small);
	vortices.Advance(1e-6);
	CHECK_NEAR(vortices.Get().front().GetArea(), spot.GetArea() + small.GetArea(), 1e-6);
	// It settles back in time
	for (int i = 0; i < 1000; i++)
		vortices.Advance(4.0);
	CHECK_NEAR(vortices.Get().front().GetArea() / spot.GetArea(), 1.0, 0.2);
}
