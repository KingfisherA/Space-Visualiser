#pragma once
#include <functional>
#include <optional>
#include <string_view>
#include <vector>

#include <glm/glm.hpp>

namespace SV::Universe
{
	class Sgp4;

	// Where someone stands on Earth: geodetic latitude and longitude (degrees, east positive) on the
	// WGS-84 ellipsoid, and height above it (m)
	struct Observer
	{
		double latitude = 51.4779;
		double longitude = -0.0015;
		double height = 0.0;
	};

	// A direction in an observer's sky (degrees): altitude above the horizon, and azimuth from north
	// through east
	struct SkyPlace
	{
		double altitude = 0.0;
		double azimuth = 0.0;
	};

	// Something in the sky: where it is from Earth's centre at a time (days since J2000.0, UTC), in km
	// on the mean equator and equinox of that date (the frame SGP4's TEME approximates), and its radius
	// (km), whose upper limb is what rises and sets
	struct SkyTrack
	{
		std::function<glm::dvec3(double)> position;
		double radiusKm = 0.0;
	};

	// Equatorial J2000 coordinates to the mean equator and equinox of a date (IAU 1976 precession)
	[[nodiscard]] glm::dvec3 PrecessFromJ2000(const glm::dvec3& equatorial, double days);

	// The Sun, the Moon and the planets from Earth's centre (the planets' and the Sun's light-time
	// corrected), and a star at a J2000 right ascension and declination (degrees) at infinity
	[[nodiscard]] SkyTrack GetSunTrack();
	[[nodiscard]] SkyTrack GetMoonTrack();
	[[nodiscard]] std::optional<SkyTrack> GetPlanetTrack(std::string_view name);
	[[nodiscard]] SkyTrack GetStarTrack(double rightAscension, double declination);

	// Where an observer is from Earth's centre (km, the frame of SkyTrack) at a time
	[[nodiscard]] glm::dvec3 GetObserverPosition(const Observer& observer, double days);
	// Where something at `position` (from Earth's centre, the frame of SkyTrack) is in an observer's
	// sky, without refraction
	[[nodiscard]] SkyPlace GetSkyPlace(const Observer& observer, const glm::dvec3& position, double days);

	// Rises and sets of the upper limb are when its centre is this far below the horizon (degrees),
	// with refraction at the horizon (34'), as almanacs take it
	constexpr double REFRACTION_AT_HORIZON = 34.0 / 60.0;

	// Twilights: the Sun's centre's altitude (degrees) at their ends
	constexpr double CIVIL_TWILIGHT = -6.0;
	constexpr double NAUTICAL_TWILIGHT = -12.0;
	constexpr double ASTRONOMICAL_TWILIGHT = -18.0;

	// When something crosses an altitude (degrees, or NaN for its upper limb at the horizon with
	// refraction) between two times, in order, to within a second
	struct HorizonCrossing
	{
		double days = 0.0;
		bool rising = false;
	};
	[[nodiscard]] std::vector<HorizonCrossing> FindHorizonCrossings(const SkyTrack& track, const Observer& observer, double from,
																	double to, double altitude);

	// Its rise, highest point and set between two times. With no rise or set, it is up throughout
	// (alwaysUp) or down throughout.
	struct RiseTransitSet
	{
		std::optional<double> rise, transit, set;
		SkyPlace highest; // At the transit (or, with none, wherever it is highest)
		bool alwaysUp = false;
	};
	[[nodiscard]] RiseTransitSet FindRiseTransitSet(const SkyTrack& track, const Observer& observer, double from, double to);

	// The night after local noon: the Sun's set and rise and each twilight's end and start (those
	// that happen)
	struct Night
	{
		double from = 0.0, to = 0.0; // Local mean noon to the next
		std::optional<double> sunset, civilDusk, nauticalDusk, astronomicalDusk;
		std::optional<double> astronomicalDawn, nauticalDawn, civilDawn, sunrise;
		bool sunUp = false;   // Without a sunset: the midnight sun (true) or the polar night
	};
	// The night beginning at the local mean noon at or before `days`
	[[nodiscard]] Night FindNight(const Observer& observer, double days);

	// A satellite's pass above the horizon, and whether it can be seen: sunlit while the sky is dark
	// (the Sun below civil twilight) at some point while it is above minAltitude
	struct SatellitePass
	{
		double rise = 0.0, highest = 0.0, set = 0.0;
		SkyPlace riseAt, highestAt, setAt;
		bool visible = false;
	};
	[[nodiscard]] std::vector<SatellitePass> FindSatellitePasses(const Sgp4& model, const Observer& observer, double from, double to,
																 double minAltitude = 10.0);

	// Apparent visual magnitudes from Earth (Mallama and Hilton 2018, the Moon Allen's), or none for a
	// name that isn't the Sun, the Moon or a planet
	[[nodiscard]] std::optional<double> GetApparentMagnitude(std::string_view name, double days);
}
