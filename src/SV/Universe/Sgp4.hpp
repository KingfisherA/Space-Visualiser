#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>

namespace SV::Universe
{
	// A satellite's mean orbital elements, as a two-line element set (TLE) gives them
	struct TwoLineElements
	{
		std::string name;
		int catalogueNumber = 0;   // NORAD's
		double epoch = 0.0;        // Days since J2000.0 (UTC)
		double bstar = 0.0;        // Drag term (per Earth radius)
		double inclination = 0.0;  // Radians
		double ascendingNode = 0.0;
		double eccentricity = 0.0;
		double argumentOfPerigee = 0.0;
		double meanAnomaly = 0.0;
		double meanMotion = 0.0;   // Revolutions per day
	};

	// Parses one element set: its name (the line before, or empty) and its two lines. None if the
	// lines aren't a TLE (or their checksums are wrong).
	[[nodiscard]] std::optional<TwoLineElements> ParseTwoLineElements(std::string_view name, std::string_view line1, std::string_view line2);
	// Every element set in a file of them (each with a name line, as CelesTrak gives them)
	[[nodiscard]] std::vector<TwoLineElements> ParseTwoLineElementFile(std::string_view text);

	// The SGP4 model of a satellite's orbit (Hoots & Roehrich 1980, as revised by Vallado et al.
	// 2006, "Revisiting Spacetrack Report #3"), with WGS-72's constants as the elements are fitted
	// with. Near-Earth orbits only (periods under 225 minutes): deep-space ones (SDP4) aren't
	// modelled.
	class Sgp4
	{
	public:
		explicit Sgp4(const TwoLineElements& elements);

		// Whether the orbit can be modelled (near Earth, and its elements sensible)
		[[nodiscard]] bool IsValid() const noexcept { return valid; }
		[[nodiscard]] const TwoLineElements& GetElements() const noexcept { return elements; }
		// The period of the mean orbit (minutes)
		[[nodiscard]] double GetPeriod() const noexcept;

		// Its position (km) and velocity (km/s) in the TEME frame (true equator, mean equinox of
		// date) at a time after the epoch (minutes, may be negative). False if it can't be (it has
		// decayed, or its elements make no sense by then).
		bool Propagate(double minutes, glm::dvec3& position, glm::dvec3& velocity) const;

	private:
		TwoLineElements elements;
		bool valid = false;
		bool simple = false; // Perigee under 220 km: the drag terms are truncated
		// Initialised from the elements (named as in Vallado's code)
		double noUnkozai = 0.0, ao = 0.0, con41 = 0.0, x1mth2 = 0.0, x7thm1 = 0.0, cosio = 0.0, sinio = 0.0;
		double eta = 0.0, cc1 = 0.0, cc4 = 0.0, cc5 = 0.0, d2 = 0.0, d3 = 0.0, d4 = 0.0, delmo = 0.0;
		double mdot = 0.0, argpdot = 0.0, nodedot = 0.0, nodecf = 0.0, omgcof = 0.0, xmcof = 0.0, sinmao = 0.0;
		double t2cof = 0.0, t3cof = 0.0, t4cof = 0.0, t5cof = 0.0, xlcof = 0.0, aycof = 0.0;
	};

	// Greenwich mean sidereal time (radians, IAU 1982) at a time in days since J2000.0 (UT1, taken
	// as UTC): the angle TEME's x axis is east of Greenwich's meridian
	[[nodiscard]] double GreenwichMeanSiderealTime(double daysSinceJ2000);
}
