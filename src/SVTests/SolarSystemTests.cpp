#include <cmath>
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "SV/Application/ApplicationInternal.hpp"
#include "SV/Universe/Coordinates.hpp"
#include "SV/Universe/PlanetarySystem.hpp"
#include "SV/Universe/SolarSystem.hpp"
#include "Test.hpp"

using namespace SV;
using namespace SV::Universe;

namespace
{
	// The solar system at a date, simulated only (no renderers, so no graphics device)
	struct System
	{
		PlanetarySystem system{ nullptr, nullptr };
		std::vector<SolarSystemBody> bodies;

		explicit System(const double days) : bodies(CreateSolarSystem(system, days)) {}

		[[nodiscard]] const CelestrialBody& Get(const std::string& name) const
		{
			for (const SolarSystemBody& body : bodies)
			{
				if (body.name == name)
					return *body.body;
			}
			throw std::runtime_error("No body named " + name);
		}

		// From the Sun, in ecliptic coordinates (AU)
		[[nodiscard]] glm::dvec3 Heliocentric(const std::string& name) const
		{
			const glm::dvec3 world = (Get(name).GetPosition() - Get("Sun").GetPosition()) / AU_IN_UNITS;
			return { world.x, -world.z, world.y }; // EclipticToWorld's inverse
		}

		// Where on the body the Sun is overhead: east longitude and latitude (degrees). The maps'
		// prime meridian is +Z in the body's space, east +X and north +Y.
		[[nodiscard]] glm::dvec2 Subsolar(const std::string& name) const
		{
			const CelestrialBody& body = Get(name);
			const glm::dmat3 rotation(body.GetRotationMatrix());
			const glm::dvec3 sun = glm::transpose(rotation) * glm::normalize(Get("Sun").GetPosition() - body.GetPosition());
			return { glm::degrees(std::atan2(sun.x, sun.z)), glm::degrees(std::asin(sun.y)) };
		}
	};

	double EclipticLongitude(const glm::dvec3& v)
	{
		return glm::degrees(std::atan2(v.y, v.x));
	}

	// The difference of two angles (degrees), within -180 to 180
	double AngleBetween(const double a, const double b)
	{
		return std::remainder(a - b, 360.0);
	}
}

TEST(SolarSystemHasItsBodies)
{
	const System system(0.0);
	CHECK(system.bodies.front().name == "Sun");
	for (const char* name : { "Mercury", "Venus", "Earth", "Mars", "Jupiter", "Saturn", "Uranus", "Neptune", "Pluto", "Moon", "Titan", "Charon" })
	{
		bool found = false;
		for (const SolarSystemBody& body : system.bodies)
			found |= body.name == name;
		CHECK(found);
	}
}

TEST(EarthAtJ2000)
{
	// JPL Horizons, 2000-01-01 12:00 TT: the Earth-Moon barycentre's heliocentric ecliptic longitude
	// is 100.38 degrees, 0.9833 AU from the Sun (Earth itself is within 5000 km of it)
	const System system(0.0);
	const glm::dvec3 earth = system.Heliocentric("Earth");
	CHECK_NEAR(AngleBetween(EclipticLongitude(earth), 100.38), 0.0, 0.05);
	CHECK_NEAR(glm::length(earth), 0.9833, 0.0005);
	CHECK_NEAR(earth.z, 0.0, 1e-3);
}

TEST(PlanetsKeepTheirDistances)
{
	// Each within its orbit's perihelion and aphelion (AU)
	const System system(DaysFromDate(2026, 3, 20, 12, 0));
	const struct { const char* name; double nearest, farthest; } ranges[] = {
		{ "Mercury", 0.307, 0.467 }, { "Venus", 0.718, 0.729 }, { "Earth", 0.983, 1.017 }, { "Mars", 1.381, 1.667 },
		{ "Jupiter", 4.95, 5.46 }, { "Saturn", 9.0, 10.1 }, { "Uranus", 18.2, 20.1 }, { "Neptune", 29.8, 30.4 } };
	for (const auto& range : ranges)
	{
		const double distance = glm::length(system.Heliocentric(range.name));
		CHECK(distance > range.nearest && distance < range.farthest);
	}
}

TEST(MoonIsAtTheMoonsDistance)
{
	const System system(DaysFromDate(2026, 3, 20, 12, 0));
	const double km = glm::length(system.Get("Moon").GetPosition() - system.Get("Earth").GetPosition()) * KM_PER_UNIT;
	CHECK(km > 356000.0 && km < 407000.0);
}

TEST(EarthTurnsWithTheDate)
{
	// At the March equinox of 2026 (20 March, 14:46 UTC) the Sun is over the equator; at 12:00 UTC it
	// is over the Greenwich meridian less the equation of time (7.4 minutes: 1.85 degrees east)
	const System system(DaysFromDate(2026, 3, 20, 12, 0));
	const glm::dvec2 subsolar = system.Subsolar("Earth");
	CHECK_NEAR(subsolar.x, 1.85, 0.3);
	CHECK_NEAR(subsolar.y, -0.05, 0.05);

	// Twelve hours on, over the date line
	const System later(DaysFromDate(2026, 3, 21, 0, 0));
	CHECK_NEAR(std::abs(later.Subsolar("Earth").x), 180.0, 2.5);
}

TEST(EarthsSeasons)
{
	// The solstices: the Sun over the tropics
	CHECK_NEAR(System(DaysFromDate(2026, 6, 21, 8, 0)).Subsolar("Earth").y, 23.44, 0.02);
	CHECK_NEAR(System(DaysFromDate(2026, 12, 21, 20, 0)).Subsolar("Earth").y, -23.44, 0.02);
}

TEST(EarthsAxisPrecesses)
{
	// The Gregorian calendar keeps the equinox on about 20 March: a thousand and four thousand years
	// back, the Sun is still near the equator then (without the precession of Earth's axis, it would
	// be 5 and 20 degrees off)
	CHECK_NEAR(System(DaysFromDate(1000, 3, 20, 12, 0)).Subsolar("Earth").y, 0.0, 0.5);
	CHECK_NEAR(System(DaysFromDate(-2000, 3, 21, 12, 0)).Subsolar("Earth").y, 0.0, 0.8);
}

TEST(ElementTablesAgreeWhereTheyMeet)
{
	// Either side of 1800, where the planets pass from the long range elements to the precise ones:
	// two days apart, each has moved by two days of its motion, to within the long range elements'
	// errors (under a third of a degree)
	const System before(FIRST_PRECISE_DAY - 1.0), after(FIRST_PRECISE_DAY + 1.0);
	const struct { const char* name; double degreesPerDay; } planets[] = {
		{ "Mercury", 4.09 }, { "Venus", 1.602 }, { "Earth", 0.9856 }, { "Mars", 0.524 }, { "Jupiter", 0.0831 }, { "Saturn", 0.0335 },
		{ "Uranus", 0.0117 }, { "Neptune", 0.006 } };
	for (const auto& planet : planets)
	{
		const double moved = AngleBetween(EclipticLongitude(after.Heliocentric(planet.name)), EclipticLongitude(before.Heliocentric(planet.name)));
		// (Mercury's and Mars' speeds vary around their eccentric orbits)
		const double tolerance = 0.3 + 2.0 * planet.degreesPerDay * 0.5;
		CHECK_NEAR(moved, 2.0 * planet.degreesPerDay, tolerance);
	}
}

TEST(SettingTheDateMatchesStartingAtIt)
{
	const double days = DaysFromDate(1987, 6, 5, 0, 0);
	System moved(0.0);
	SetSolarSystemDate(moved.system, moved.bodies, days);
	const System started(days);
	for (const char* name : { "Earth", "Jupiter", "Moon", "Io" })
		CHECK_NEAR(glm::distance(moved.Heliocentric(name), started.Heliocentric(name)), 0.0, 1e-6);
	CHECK_NEAR(AngleBetween(moved.Subsolar("Earth").x, started.Subsolar("Earth").x), 0.0, 1e-3);
}

TEST(SimulationRunsBackToWhereItStarted)
{
	// A hundred days forwards and back in steps of a day: the integration is time-reversible
	System system(0.0);
	const glm::dvec3 earth = system.Heliocentric("Earth"), jupiter = system.Heliocentric("Jupiter");
	for (int i = 0; i < 100; i++)
		system.system.Update(86400.0);
	CHECK(glm::distance(system.Heliocentric("Earth"), earth) > 0.5);
	for (int i = 0; i < 100; i++)
		system.system.Update(-86400.0);
	CHECK_NEAR(glm::distance(system.Heliocentric("Earth"), earth), 0.0, 1e-7);
	CHECK_NEAR(glm::distance(system.Heliocentric("Jupiter"), jupiter), 0.0, 1e-7);
	CHECK_NEAR(system.system.GetTime(), 0.0, 1e-9);
}

TEST(SimulationFollowsTheElements)
{
	// A year of simulated gravity from 2000 leaves Earth where its elements have it in 2001, to
	// within a twentieth of a degree
	System system(0.0);
	for (int i = 0; i < 365; i++)
		system.system.Update(86400.0);
	const System expected(365.0);
	CHECK_NEAR(AngleBetween(EclipticLongitude(system.Heliocentric("Earth")), EclipticLongitude(expected.Heliocentric("Earth"))), 0.0, 0.05);
}

TEST(VoyagerOneIsFarAway)
{
	// In November 2026 about 171 AU from the Sun, towards Ophiuchus (RA 17h 14m, Dec +12.2)
	const System system(DaysFromDate(2026, 11, 15, 0, 0));
	const glm::dvec3 voyager = system.Heliocentric("Voyager 1");
	CHECK_NEAR(glm::length(voyager), 171.0, 2.0);
	// Ecliptic to equatorial
	const double e = OBLIQUITY;
	const glm::dvec3 equatorial(voyager.x, std::cos(e) * voyager.y - std::sin(e) * voyager.z,
								std::sin(e) * voyager.y + std::cos(e) * voyager.z);
	const double ra = glm::degrees(std::atan2(equatorial.y, equatorial.x));
	const double dec = glm::degrees(std::asin(equatorial.z / glm::length(equatorial)));
	CHECK_NEAR(AngleBetween(ra, 258.5), 0.0, 1.0);
	CHECK_NEAR(dec, 12.2, 1.0);
}

TEST(VoyagerTwoFliesPastNeptune)
{
	// Closest approach, as JPL Horizons reconstructs it: 1989-08-25 04:02 UTC, 33,650 km from
	// Neptune's centre. The path is moved by the error in the app's Neptune (half a million km), so
	// it passes the Neptune drawn as it passed the real one.
	const System system(DaysFromDate(1989, 8, 25, 4, 2));
	const double km = glm::distance(system.Get("Voyager 2").GetPosition(), system.Get("Neptune").GetPosition()) * KM_PER_UNIT;
	CHECK_NEAR(km, 33650.0, 1000.0);
}

TEST(SpacecraftOnlyInFlight)
{
	const System before(DaysFromDate(1975, 1, 1, 0, 0));
	CHECK(!static_cast<const Spacecraft&>(before.Get("Voyager 1")).IsActive());
	const System during(DaysFromDate(2010, 1, 1, 0, 0));
	CHECK(static_cast<const Spacecraft&>(during.Get("Cassini")).IsActive());
	const System after(DaysFromDate(2020, 1, 1, 0, 0));
	CHECK(!static_cast<const Spacecraft&>(after.Get("Cassini")).IsActive());
}
