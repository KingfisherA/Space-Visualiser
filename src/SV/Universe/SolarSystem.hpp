#pragma once
#include <string>
#include <vector>

#include "Dahlia/Utilities/Memory.h"
#include "CelestrialBody.hpp"

namespace SV::Universe
{
	class PlanetarySystem;

	// One astronomical unit in world units (Earth radii)
	constexpr double AU_IN_UNITS = 149597870.7 / 6371.0;

	struct SolarSystemBody
	{
		std::string name;
		sRef<CelestrialBody> body;
		// The planet a moon orbits (empty for the Sun and planets)
		std::string parent;
	};

	// Physical facts about the Sun, a planet or a dwarf planet that the simulation doesn't hold
	// (NaN where unknown)
	struct BodyFacts
	{
		double rotationHours;  // Sidereal; negative for retrograde rotation
		double axialTilt;      // Degrees (obliquity to its orbit)
		double meanTemperature; // K (the Sun: its photosphere; giant planets: at 1 bar)
	};
	// None for bodies without facts here (moons and comets)
	[[nodiscard]] const BodyFacts* GetBodyFacts(const std::string& name);

	// Days since the J2000.0 epoch (2000-01-01 12:00 UTC) now
	double DaysSinceJ2000Now();

	// Adds the Sun, the eight planets and all of their known moons to `system`, all to scale: their
	// sizes, their orbits (the planets' from JPL's Keplerian elements, the moons' from their mean
	// elements about their planets, see MoonData.hpp) at `daysSinceJ2000`, and the directions of
	// their rotation axes. The ecliptic is the world's XZ plane, with ecliptic north up (+Y) and the
	// vernal equinox along +X. Returns the bodies, the Sun first, then each planet in order from the
	// Sun followed by its moons in order from the planet.
	std::vector<SolarSystemBody> CreateSolarSystem(PlanetarySystem& system, double daysSinceJ2000);

	// The range of dates (days since J2000.0) the planets' elements are valid for: 1800 to 2050
	// (Standish's table 1)
	constexpr double FIRST_VALID_DAY = -73048.5; // 1800-01-01 00:00
	constexpr double LAST_VALID_DAY = 18262.5;   // 2050-01-01 00:00

	// Moves the bodies CreateSolarSystem made (`bodies`, as it returned them) to where they are at
	// a date: the planets from their elements again, rather than integrated there
	void SetSolarSystemDate(PlanetarySystem& system, const std::vector<SolarSystemBody>& bodies, double daysSinceJ2000);
}
