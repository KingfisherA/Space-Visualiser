#include <cmath>

#include "SV/Universe/Sgp4.hpp"
#include "Test.hpp"

using namespace SV::Universe;

namespace
{
	// Vanguard 1, the first case of Vallado et al.'s verification set ("Revisiting Spacetrack
	// Report #3", 2006): a near-Earth orbit with drag
	constexpr const char* VANGUARD_LINE_1 = "1 00005U 58002B   00179.78495062  .00000023  00000-0  28098-4 0  4753";
	constexpr const char* VANGUARD_LINE_2 = "2 00005  34.2682 348.7242 1859667 331.7664  19.3264 10.82419157413667";
}

TEST(TwoLineElementsParse)
{
	const std::optional<TwoLineElements> elements = ParseTwoLineElements("VANGUARD 1", VANGUARD_LINE_1, VANGUARD_LINE_2);
	CHECK(elements.has_value());
	if (!elements)
		return;
	CHECK(elements->name == "VANGUARD 1");
	CHECK(elements->catalogueNumber == 5);
	// 2000 day 179.78495062: 2000-06-27 18:50:19.7 UTC
	CHECK_NEAR(elements->epoch, 178.28495062, 1e-8);
	CHECK_NEAR(elements->bstar, 0.28098e-4, 1e-12);
	CHECK_NEAR(elements->eccentricity, 0.1859667, 1e-9);
	CHECK_NEAR(elements->meanMotion, 10.82419157, 1e-8);

	// A wrong checksum, or a line cut short, isn't a TLE
	std::string corrupt = VANGUARD_LINE_1;
	corrupt[68] = '4';
	CHECK(!ParseTwoLineElements("", corrupt, VANGUARD_LINE_2).has_value());
	CHECK(!ParseTwoLineElements("", std::string(VANGUARD_LINE_1).substr(0, 60), VANGUARD_LINE_2).has_value());

	// A file of them, as CelesTrak gives it
	const std::string file = std::string("VANGUARD 1\r\n") + VANGUARD_LINE_1 + "\r\n" + VANGUARD_LINE_2 + "\r\n";
	const std::vector<TwoLineElements> sets = ParseTwoLineElementFile(file);
	CHECK(sets.size() == 1 && sets[0].name == "VANGUARD 1");
}

// Against Vallado et al.'s published positions (km) and velocities (km/s) in TEME
TEST(Sgp4MatchesVallado)
{
	const Sgp4 model(*ParseTwoLineElements("", VANGUARD_LINE_1, VANGUARD_LINE_2));
	CHECK(model.IsValid());
	struct Expected
	{
		double minutes;
		glm::dvec3 position, velocity;
	};
	const Expected expected[] = {
		{ 0.0, { 7022.46529266, -1400.08296755, 0.03995155 }, { 1.893841015, 6.405893759, 4.534807250 } },
		{ 360.0, { -7154.03120202, -3783.17682504, -3536.19412294 }, { 4.741887409, -4.151817765, -2.093935425 } },
	};
	for (const Expected& e : expected)
	{
		glm::dvec3 position, velocity;
		CHECK(model.Propagate(e.minutes, position, velocity));
		CHECK_NEAR(glm::distance(position, e.position), 0.0, 1e-3);       // Within a metre
		CHECK_NEAR(glm::distance(velocity, e.velocity), 0.0, 1e-6);       // And a millimetre a second
	}
}

TEST(Sgp4LeavesOutDeepSpace)
{
	// A geostationary orbit (one turn a day): SDP4's, not modelled
	TwoLineElements elements = *ParseTwoLineElements("", VANGUARD_LINE_1, VANGUARD_LINE_2);
	elements.meanMotion = 1.0027;
	elements.eccentricity = 0.0002;
	CHECK(!Sgp4(elements).IsValid());
}

TEST(GreenwichSiderealTime)
{
	// 2000-01-01 12:00 UT1: 18h 41m 50.548s (280.46062 degrees)
	CHECK_NEAR(GreenwichMeanSiderealTime(0.0) * 180.0 / 3.141592653589793, 280.46061837, 1e-6);
}
