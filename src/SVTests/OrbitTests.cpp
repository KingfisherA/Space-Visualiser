#include <cmath>

#include "SV/Universe/OrbitLines.hpp"
#include "SV/Universe/PlanetarySystem.hpp"
#include "SV/Universe/SolarSystem.hpp"
#include "Test.hpp"

using namespace SV;

namespace
{
	constexpr double SUN_MU = 1.32712440018e20; // m^3/s^2
	constexpr double AU_METRES = 149597870700.0;
}

TEST(OsculatingEllipseOfACircle)
{
	// A circular orbit of 1 AU: a year long
	const double speed = std::sqrt(SUN_MU / AU_METRES);
	const auto ellipse = OsculatingEllipse({ Universe::AU_IN_UNITS, 0.0, 0.0 }, { 0.0, 0.0, -speed }, SUN_MU);
	CHECK(ellipse.has_value());
	if (!ellipse)
		return;
	CHECK_NEAR(ellipse->semiMajorAxis / Universe::AU_IN_UNITS, 1.0, 1e-9);
	CHECK_NEAR(ellipse->eccentricity, 0.0, 1e-9);
	CHECK_NEAR(ellipse->period / 86400.0, 365.2569, 0.01);
}

TEST(OsculatingEllipseOfAnEllipse)
{
	// From perihelion at 0.5 AU, at the speed of an orbit with its aphelion at 1.5 AU
	const double a = 1.0 * AU_METRES, q = 0.5 * AU_METRES;
	const double speed = std::sqrt(SUN_MU * (2.0 / q - 1.0 / a));
	const auto ellipse = OsculatingEllipse({ 0.5 * Universe::AU_IN_UNITS, 0.0, 0.0 }, { 0.0, 0.0, -speed }, SUN_MU);
	CHECK(ellipse.has_value());
	if (!ellipse)
		return;
	CHECK_NEAR(ellipse->semiMajorAxis / Universe::AU_IN_UNITS, 1.0, 1e-9);
	CHECK_NEAR(ellipse->eccentricity, 0.5, 1e-9);
	// At perihelion, towards +X
	CHECK_NEAR(ellipse->trueAnomaly, 0.0, 1e-6);
	CHECK_NEAR(ellipse->majorAxis.x / Universe::AU_IN_UNITS, 1.0, 1e-6);
}

TEST(OsculatingEllipseOfAnEscape)
{
	// Faster than the escape speed: unbound
	const double speed = 1.5 * std::sqrt(2.0 * SUN_MU / AU_METRES);
	CHECK(!OsculatingEllipse({ Universe::AU_IN_UNITS, 0.0, 0.0 }, { 0.0, 0.0, -speed }, SUN_MU).has_value());
}
