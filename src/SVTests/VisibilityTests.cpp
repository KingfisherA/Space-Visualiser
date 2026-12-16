#include <cmath>
#include <cstdio>
#include <iterator>

#include "SV/Universe/Coordinates.hpp"
#include "SV/Universe/Sgp4.hpp"
#include "SV/Universe/Visibility.hpp"
#include "Test.hpp"

using namespace SV::Universe;

namespace
{
	constexpr double MINUTE = 1.0 / 1440.0;

	// Rises, transits and sets from a time over the following day, as PyEphem 4.2 gives them (days since
	// J2000.0, UTC; upper limb at -34', no other refraction, topocentric)
	struct Expected
	{
		const char* body;
		double rise, transit, set;
	};

	void CheckDay(const Observer& observer, const double from, std::initializer_list<Expected> expected, const double tolerance)
	{
		for (const Expected& e : expected)
		{
			const std::string name = e.body;
			const SkyTrack track = name == "Sun" ? GetSunTrack() : name == "Moon" ? GetMoonTrack() : *GetPlanetTrack(name);
			const RiseTransitSet times = FindRiseTransitSet(track, observer, from, from + 1.0);
			CHECK(times.rise.has_value() && times.set.has_value() && times.transit.has_value());
			if (!times.rise || !times.set || !times.transit)
				continue;
			CHECK_NEAR(*times.rise, e.rise, tolerance);
			CHECK_NEAR(*times.transit, e.transit, tolerance);
			CHECK_NEAR(*times.set, e.set, tolerance);
		}
	}
}

TEST(PrecessionFromJ2000)
{
	// Meeus' example 21.b: Theta Persei from J2000.0 to 2028 November 13.19 TD
	const double ra = 41.054063 * DEGREES, dec = 49.227750 * DEGREES;
	const glm::dvec3 j2000(std::cos(dec) * std::cos(ra), std::cos(dec) * std::sin(ra), std::sin(dec));
	const glm::dvec3 date = PrecessFromJ2000(j2000, 10543.69);
	CHECK_NEAR(std::atan2(date.y, date.x) / DEGREES, 41.547214, 2e-5);
	CHECK_NEAR(std::asin(date.z) / DEGREES, 49.348483, 2e-5);
}

TEST(SunAndMoonRiseAndSet)
{
	// Greenwich at the solstices of 2024, from noon UTC
	const Observer greenwich{ 51.4779, -0.0015, 0.0 };
	CheckDay(greenwich, 8938.0,
			 { { "Sun", 8938.654969, 8938.001339, 8938.347871 }, { "Moon", 8938.363387, 8938.499659, 8938.635605 } },
			 MINUTE);
	CheckDay(greenwich, 9121.0,
			 { { "Sun", 9121.835954, 9121.999163, 9121.162011 }, { "Moon", 9121.455891, 9121.730137, 9121.993325 } }, MINUTE);
	// Sydney, from its local noon
	const Observer sydney{ -33.8688, 151.2093, 0.0 };
	CheckDay(sydney, 9199.0 + 14.0 / 24.0,
			 { { "Sun", 9200.327149, 9199.587116, 9199.847256 }, { "Moon", 9199.763883, 9199.973700, 9200.187399 } }, MINUTE);
}

TEST(PlanetRiseAndSet)
{
	// The planets' elements are good to arcminutes (Jupiter's to about 10'), so to a couple of minutes
	const Observer greenwich{ 51.4779, -0.0015, 0.0 };
	CheckDay(greenwich, 9121.0,
			 { { "Mars", 9121.262828, 9121.601966, 9121.941408 }, { "Jupiter", 9121.113999, 9121.450414, 9121.786791 } },
			 2.0 * MINUTE);
}

TEST(NightAndTwilight)
{
	// Greenwich on the night of 2024-12-21: astronomical twilight ends at 17:57:32 UTC
	const Night december = FindNight({ 51.4779, -0.0015, 0.0 }, 9121.2);
	CHECK_NEAR(december.from, 9121.0, 1e-4);
	CHECK(december.sunset && december.astronomicalDusk && december.sunrise);
	if (december.sunset && december.astronomicalDusk && december.sunrise)
	{
		CHECK_NEAR(*december.sunset, 9121.162011, MINUTE);
		CHECK_NEAR(*december.astronomicalDusk, 9121.0 + (5.0 + 57.0 / 60.0 + 32.0 / 3600.0) / 24.0, MINUTE);
		CHECK_NEAR(*december.sunrise, 9121.835954, MINUTE);
	}

	// Midsummer: no astronomical darkness at Greenwich, and the midnight sun at Tromsø
	const Night june = FindNight({ 51.4779, -0.0015, 0.0 }, 8938.1);
	CHECK(june.sunset.has_value() && !june.astronomicalDusk.has_value());
	const Night tromso = FindNight({ 69.6492, 18.9553, 0.0 }, 8938.1);
	CHECK(!tromso.sunset.has_value() && tromso.sunUp);
}

TEST(ApparentMagnitudes)
{
	// The full Moon of 2024-12-15 09:02 UTC, Jupiter at opposition on 2024-12-07 and Venus at its
	// greatest brilliancy on 2025-02-14 (almanac values -12.7, -2.8 and -4.9)
	CHECK_NEAR(*GetApparentMagnitude("Moon", 9114.876), -12.7, 0.25);
	CHECK_NEAR(*GetApparentMagnitude("Jupiter", 9107.0), -2.8, 0.1);
	CHECK_NEAR(*GetApparentMagnitude("Venus", 9176.0), -4.9, 0.1);
	CHECK_NEAR(*GetApparentMagnitude("Sun", 9121.0), -26.76, 0.05);
	CHECK(!GetApparentMagnitude("Earth", 0.0).has_value());
}

TEST(SatellitePassesMatchPyEphem)
{
	// The ISS over Greenwich on the night of 2026-12-16, against PyEphem 4.2's passes (its own SGP4)
	const std::optional<TwoLineElements> iss =
		ParseTwoLineElements("ISS (ZARYA)", "1 25544U 98067A   26350.35357959  .00004895  00000+0  94037-4 0  9994",
							 "2 25544  51.6313 118.5015 0007032 134.3916 225.7650 15.49892512599995");
	CHECK(iss.has_value());
	if (!iss)
		return;
	const Sgp4 model(*iss);
	const Observer greenwich{ 51.4779, -0.0015, 0.0 };
	const std::vector<SatellitePass> passes = FindSatellitePasses(model, greenwich, 9846.0, 9847.0, 10.0);
	// Rise, highest, set (days since J2000.0), the highest altitude and whether it can be seen (sunlit
	// with the Sun below civil twilight)
	struct Expected
	{
		double rise, highest, set, altitude;
		bool visible;
	};
	const Expected expected[] = {
		{ 9846.699708, 9846.703160, 9846.706619, 20.4, true },  // Out of Earth's shadow after its highest
		{ 9846.766313, 9846.770075, 9846.773840, 66.6, true },
		{ 9846.833484, 9846.837270, 9846.841036, 86.0, false }, // At sunrise
		{ 9846.900675, 9846.904405, 9846.908108, 48.5, false },
		{ 9846.968012, 9846.971181, 9846.974336, 13.0, false },
	};
	CHECK(passes.size() == std::size(expected));
	for (size_t i = 0; i < std::min(passes.size(), std::size(expected)); i++)
	{
		CHECK_NEAR(passes[i].rise, expected[i].rise, 5.0 / 86400.0);
		CHECK_NEAR(passes[i].highest, expected[i].highest, 5.0 / 86400.0);
		CHECK_NEAR(passes[i].set, expected[i].set, 5.0 / 86400.0);
		CHECK_NEAR(passes[i].highestAt.altitude, expected[i].altitude, 0.2);
		CHECK(passes[i].visible == expected[i].visible);
	}
}
