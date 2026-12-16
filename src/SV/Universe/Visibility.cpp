#include "Visibility.hpp"

#include <algorithm>
#include <cmath>
#include <string>

#include "Coordinates.hpp"
#include "Moon.hpp"
#include "PlanetarySystem.hpp"
#include "Sgp4.hpp"
#include "SolarSystem.hpp"

namespace SV::Universe
{
	namespace
	{
		constexpr double SPEED_OF_LIGHT_KM_PER_DAY = 299792.458 * 86400.0;
		constexpr double AU_KM = 149597870.7;
		constexpr double SUN_RADIUS_KM = 695700.0;
		constexpr double MOON_RADIUS_KM = 1737.4;
		// The Moon's mass over the Earth-Moon system's (to place Earth about their barycentre)
		constexpr double MOON_MASS_FRACTION = 0.0121505856;
		// WGS-84
		constexpr double EARTH_EQUATORIAL_RADIUS_KM = 6378.137;
		constexpr double EARTH_FLATTENING = 1.0 / 298.257223563;
		// A star's distance: far enough for no parallax
		constexpr double STAR_DISTANCE_KM = 1e15;

		// Rises and sets are found between samples this far apart (days), then to within a second
		constexpr double SAMPLE_DAYS = 10.0 / 1440.0;
		constexpr double SATELLITE_SAMPLE_DAYS = 20.0 / 86400.0;
		constexpr double SECOND_DAYS = 1.0 / 86400.0;

		// World coordinates (world units) to equatorial J2000 (km)
		glm::dvec3 WorldToEquatorialKm(const glm::dvec3& world)
		{
			const glm::dvec3 ecliptic(world.x, -world.z, world.y);
			const double c = std::cos(OBLIQUITY), s = std::sin(OBLIQUITY);
			return glm::dvec3(ecliptic.x, c * ecliptic.y - s * ecliptic.z, s * ecliptic.y + c * ecliptic.z) * KM_PER_UNIT;
		}

		// Earth's centre from the Sun (world units)
		glm::dvec3 GetHeliocentricEarth(const double days)
		{
			return *GetHeliocentricPosition("Earth", days) - GetGeocentricMoon(days) * MOON_MASS_FRACTION;
		}

		// A planet from Earth's centre (world units), where it was when the light seen left it
		glm::dvec3 GetGeocentricPlanet(const std::string& name, const double days)
		{
			const glm::dvec3 earth = GetHeliocentricEarth(days);
			glm::dvec3 fromEarth = *GetHeliocentricPosition(name, days) - earth;
			const double lightTime = glm::length(fromEarth) * KM_PER_UNIT / SPEED_OF_LIGHT_KM_PER_DAY;
			return *GetHeliocentricPosition(name, days - lightTime) - earth;
		}

		// The time of the greatest f in [a, b] (golden section search, to within a second)
		double Maximise(const std::function<double(double)>& f, double a, double b)
		{
			constexpr double RATIO = 0.6180339887498949;
			double c = b - RATIO * (b - a), d = a + RATIO * (b - a);
			double fc = f(c), fd = f(d);
			while (b - a > SECOND_DAYS)
			{
				if (fc > fd)
				{
					b = d;
					d = c;
					fd = fc;
					c = b - RATIO * (b - a);
					fc = f(c);
				}
				else
				{
					a = c;
					c = d;
					fc = fd;
					d = a + RATIO * (b - a);
					fd = f(d);
				}
			}
			return 0.5 * (a + b);
		}

		// Where f changes sign between a and b (f(a) and f(b) differ in sign), to within a second
		double Bisect(const std::function<double(double)>& f, double a, double b, double fa)
		{
			while (b - a > SECOND_DAYS)
			{
				const double middle = 0.5 * (a + b);
				const double fm = f(middle);
				if ((fm >= 0.0) == (fa >= 0.0))
				{
					a = middle;
					fa = fm;
				}
				else
					b = middle;
			}
			return 0.5 * (a + b);
		}

		// A track's altitude above where its rise or set is counted (degrees)
		std::function<double(double)> AboveHorizon(const SkyTrack& track, const Observer& observer, const double altitude)
		{
			return [&track, observer, altitude](const double days)
			{
				const glm::dvec3 position = track.position(days);
				const SkyPlace place = GetSkyPlace(observer, position, days);
				if (!std::isnan(altitude))
					return place.altitude - altitude;
				const double distance = glm::length(position - GetObserverPosition(observer, days));
				const double semidiameter = std::asin(std::min(track.radiusKm / distance, 1.0)) / DEGREES;
				return place.altitude + REFRACTION_AT_HORIZON + semidiameter;
			};
		}

		// Whether a satellite (from Earth's centre, km) is in sunlight: outside Earth's shadow, taken as
		// a cylinder away from the Sun
		bool IsSunlit(const glm::dvec3& satellite, const glm::dvec3& sunDirection)
		{
			const double along = glm::dot(satellite, sunDirection);
			if (along >= 0.0)
				return true;
			return glm::length(satellite - sunDirection * along) > EARTH_EQUATORIAL_RADIUS_KM;
		}

		double Polynomial(const double x, std::initializer_list<double> coefficients)
		{
			double sum = 0.0, power = 1.0;
			for (const double coefficient : coefficients)
			{
				sum += coefficient * power;
				power *= x;
			}
			return sum;
		}
	}

	glm::dvec3 PrecessFromJ2000(const glm::dvec3& equatorial, const double days)
	{
		// Lieske et al. 1977 (Meeus 21.2)
		const double t = days / 36525.0;
		const double arcseconds = DEGREES / 3600.0;
		const double zeta = (2306.2181 * t + 0.30188 * t * t + 0.017998 * t * t * t) * arcseconds;
		const double z = (2306.2181 * t + 1.09468 * t * t + 0.018203 * t * t * t) * arcseconds;
		const double theta = (2004.3109 * t - 0.42665 * t * t - 0.041833 * t * t * t) * arcseconds;
		const double cz = std::cos(zeta), sz = std::sin(zeta);
		const double cZ = std::cos(z), sZ = std::sin(z);
		const double ct = std::cos(theta), st = std::sin(theta);
		const glm::dvec3& v = equatorial;
		return { (cz * ct * cZ - sz * sZ) * v.x + (-sz * ct * cZ - cz * sZ) * v.y - st * cZ * v.z,
				 (cz * ct * sZ + sz * cZ) * v.x + (-sz * ct * sZ + cz * cZ) * v.y - st * sZ * v.z,
				 cz * st * v.x - sz * st * v.y + ct * v.z };
	}

	SkyTrack GetSunTrack()
	{
		// (Its aberration, 20", is left out)
		return { [](const double days)
				 { return PrecessFromJ2000(WorldToEquatorialKm(-GetHeliocentricEarth(days)), days); },
				 SUN_RADIUS_KM };
	}

	SkyTrack GetMoonTrack()
	{
		return { [](const double days)
				 { return PrecessFromJ2000(WorldToEquatorialKm(GetGeocentricMoon(days)), days); },
				 MOON_RADIUS_KM };
	}

	std::optional<SkyTrack> GetPlanetTrack(const std::string_view name)
	{
		if (name == "Earth" || !GetHeliocentricPosition(name, 0.0))
			return std::nullopt;
		return SkyTrack{ [planet = std::string(name)](const double days)
						 { return PrecessFromJ2000(WorldToEquatorialKm(GetGeocentricPlanet(planet, days)), days); },
						 0.0 };
	}

	SkyTrack GetStarTrack(const double rightAscension, const double declination)
	{
		const double ra = rightAscension * DEGREES, dec = declination * DEGREES;
		const glm::dvec3 direction(std::cos(dec) * std::cos(ra), std::cos(dec) * std::sin(ra), std::sin(dec));
		return { [direction](const double days)
				 { return PrecessFromJ2000(direction * STAR_DISTANCE_KM, days); },
				 0.0 };
	}

	glm::dvec3 GetObserverPosition(const Observer& observer, const double days)
	{
		const double latitude = observer.latitude * DEGREES;
		const double angle = GreenwichMeanSiderealTime(days) + observer.longitude * DEGREES;
		const double e2 = EARTH_FLATTENING * (2.0 - EARTH_FLATTENING);
		const double sinLatitude = std::sin(latitude);
		const double n = EARTH_EQUATORIAL_RADIUS_KM / std::sqrt(1.0 - e2 * sinLatitude * sinLatitude);
		const double height = observer.height / 1000.0;
		const double out = (n + height) * std::cos(latitude);
		return { out * std::cos(angle), out * std::sin(angle), (n * (1.0 - e2) + height) * sinLatitude };
	}

	SkyPlace GetSkyPlace(const Observer& observer, const glm::dvec3& position, const double days)
	{
		const glm::dvec3 direction = glm::normalize(position - GetObserverPosition(observer, days));
		const double latitude = observer.latitude * DEGREES;
		const double angle = GreenwichMeanSiderealTime(days) + observer.longitude * DEGREES;
		const glm::dvec3 up(std::cos(latitude) * std::cos(angle), std::cos(latitude) * std::sin(angle), std::sin(latitude));
		const glm::dvec3 east(-std::sin(angle), std::cos(angle), 0.0);
		const glm::dvec3 north = glm::cross(up, east);
		SkyPlace place;
		place.altitude = std::asin(std::clamp(glm::dot(direction, up), -1.0, 1.0)) / DEGREES;
		place.azimuth = std::atan2(glm::dot(direction, east), glm::dot(direction, north)) / DEGREES;
		if (place.azimuth < 0.0)
			place.azimuth += 360.0;
		return place;
	}

	std::vector<HorizonCrossing> FindHorizonCrossings(const SkyTrack& track, const Observer& observer, const double from,
													  const double to, const double altitude)
	{
		const std::function<double(double)> above = AboveHorizon(track, observer, altitude);
		std::vector<HorizonCrossing> crossings;
		double previous = from, previousValue = above(from);
		for (double t = from; t < to;)
		{
			t = std::min(t + SAMPLE_DAYS, to);
			const double value = above(t);
			if ((value >= 0.0) != (previousValue >= 0.0))
				crossings.push_back({ Bisect(above, previous, t, previousValue), value >= 0.0 });
			previous = t;
			previousValue = value;
		}
		return crossings;
	}

	RiseTransitSet FindRiseTransitSet(const SkyTrack& track, const Observer& observer, const double from, const double to)
	{
		RiseTransitSet result;
		for (const HorizonCrossing& crossing : FindHorizonCrossings(track, observer, from, to, NAN))
		{
			std::optional<double>& time = crossing.rising ? result.rise : result.set;
			if (!time)
				time = crossing.days;
		}

		// Its transit: where it crosses the meridian westwards (its direction's eastward part turns
		// from positive to negative), as almanacs give it
		auto Eastward = [&](const double days)
		{
			const SkyPlace place = GetSkyPlace(observer, track.position(days), days);
			return std::cos(place.altitude * DEGREES) * std::sin(place.azimuth * DEGREES);
		};
		double previous = from, previousEastward = Eastward(from);
		for (double t = from; t < to && !result.transit;)
		{
			t = std::min(t + SAMPLE_DAYS, to);
			const double eastward = Eastward(t);
			if (previousEastward > 0.0 && eastward <= 0.0)
				result.transit = Bisect(Eastward, previous, t, previousEastward);
			previous = t;
			previousEastward = eastward;
		}
		// Its highest: at the transit, or with none, at whichever end is higher
		double best = from;
		if (result.transit)
			best = *result.transit;
		else if (GetSkyPlace(observer, track.position(to), to).altitude > GetSkyPlace(observer, track.position(from), from).altitude)
			best = to;
		result.highest = GetSkyPlace(observer, track.position(best), best);
		if (!result.rise && !result.set)
			result.alwaysUp = AboveHorizon(track, observer, NAN)(from) >= 0.0;
		return result;
	}

	Night FindNight(const Observer& observer, const double days)
	{
		Night night;
		const double offset = observer.longitude / 360.0;
		night.from = std::floor(days + offset) - offset;
		night.to = night.from + 1.0;
		const SkyTrack sun = GetSunTrack();
		auto Find = [&](const double altitude, std::optional<double>& dusk, std::optional<double>& dawn)
		{
			for (const HorizonCrossing& crossing : FindHorizonCrossings(sun, observer, night.from, night.to, altitude))
			{
				if (!crossing.rising && !dusk)
					dusk = crossing.days;
				if (crossing.rising)
					dawn = crossing.days;
			}
		};
		Find(NAN, night.sunset, night.sunrise);
		Find(CIVIL_TWILIGHT, night.civilDusk, night.civilDawn);
		Find(NAUTICAL_TWILIGHT, night.nauticalDusk, night.nauticalDawn);
		Find(ASTRONOMICAL_TWILIGHT, night.astronomicalDusk, night.astronomicalDawn);
		night.sunUp = AboveHorizon(sun, observer, NAN)(night.from + 0.5) >= 0.0;
		return night;
	}

	std::vector<SatellitePass> FindSatellitePasses(const Sgp4& model, const Observer& observer, const double from,
												   const double to, const double minAltitude)
	{
		std::vector<SatellitePass> passes;
		if (!model.IsValid())
			return passes;
		const double epoch = model.GetElements().epoch;
		auto Position = [&](const double days)
		{
			glm::dvec3 position(0.0), velocity(0.0);
			model.Propagate((days - epoch) * 1440.0, position, velocity);
			return position;
		};
		auto Altitude = [&](const double days)
		{
			return GetSkyPlace(observer, Position(days), days).altitude;
		};
		const SkyTrack sun = GetSunTrack();

		double previous = from, previousAltitude = Altitude(from);
		std::optional<double> rise;
		for (double t = from; t < to;)
		{
			t = std::min(t + SATELLITE_SAMPLE_DAYS, to);
			const double altitude = Altitude(t);
			if (altitude >= 0.0 && previousAltitude < 0.0)
				rise = Bisect(Altitude, previous, t, previousAltitude);
			else if (altitude < 0.0 && previousAltitude >= 0.0 && rise)
			{
				SatellitePass pass;
				pass.rise = *rise;
				pass.set = Bisect(Altitude, previous, t, previousAltitude);
				pass.highest = Maximise(Altitude, pass.rise, pass.set);
				pass.riseAt = GetSkyPlace(observer, Position(pass.rise), pass.rise);
				pass.setAt = GetSkyPlace(observer, Position(pass.set), pass.set);
				pass.highestAt = GetSkyPlace(observer, Position(pass.highest), pass.highest);
				if (pass.highestAt.altitude >= minAltitude)
				{
					for (double s = pass.rise; s <= pass.set && !pass.visible; s += SATELLITE_SAMPLE_DAYS)
					{
						const glm::dvec3 satellite = Position(s);
						if (GetSkyPlace(observer, satellite, s).altitude < minAltitude)
							continue;
						const glm::dvec3 sunPosition = sun.position(s);
						pass.visible = GetSkyPlace(observer, sunPosition, s).altitude < CIVIL_TWILIGHT &&
									   IsSunlit(satellite, glm::normalize(sunPosition));
					}
					passes.push_back(pass);
				}
				rise.reset();
			}
			previous = t;
			previousAltitude = altitude;
		}
		return passes;
	}

	std::optional<double> GetApparentMagnitude(const std::string_view name, const double days)
	{
		const glm::dvec3 earth = GetHeliocentricEarth(days);
		if (name == "Sun")
			return -26.74 + 5.0 * std::log10(glm::length(earth) * KM_PER_UNIT / AU_KM);

		// The distances from the Sun (r) and Earth (delta) in AU, and the phase angle (degrees)
		glm::dvec3 fromSun, fromEarth;
		if (name == "Moon")
		{
			fromEarth = GetGeocentricMoon(days);
			fromSun = earth + fromEarth;
		}
		else
		{
			if (name == "Earth" || !GetHeliocentricPosition(name, days))
				return std::nullopt;
			fromEarth = GetGeocentricPlanet(std::string(name), days);
			fromSun = earth + fromEarth;
		}
		const double r = glm::length(fromSun) * KM_PER_UNIT / AU_KM;
		const double delta = glm::length(fromEarth) * KM_PER_UNIT / AU_KM;
		const double i = std::acos(std::clamp(glm::dot(glm::normalize(fromSun), glm::normalize(fromEarth)), -1.0, 1.0)) / DEGREES;
		const double distance = 5.0 * std::log10(r * delta);

		if (name == "Moon")
			return 0.23 + distance + 0.026 * i + 4e-9 * i * i * i * i;
		if (name == "Mercury")
			return distance + Polynomial(i, { -0.613, 6.3280e-2, -1.6336e-3, 3.3644e-5, -3.4265e-7, 1.6893e-9, -3.0334e-12 });
		if (name == "Venus")
			return distance + (i < 163.7 ? Polynomial(i, { -4.384, -1.044e-3, 3.687e-4, -2.814e-6, 8.938e-9 })
										 : Polynomial(i, { 236.05828, -2.81914, 8.39034e-3 }));
		if (name == "Mars")
			return distance + (i <= 50.0 ? Polynomial(i, { -1.601, 2.267e-2, -1.302e-4 })
										 : Polynomial(i, { -0.367, -2.573e-2, 3.445e-4 }));
		if (name == "Jupiter")
		{
			if (i <= 12.0)
				return distance + Polynomial(i, { -9.395, -3.7e-4, 6.16e-4 });
			const double x = i / 180.0;
			return distance - 9.428 - 2.5 * std::log10(Polynomial(x, { 1.0, -1.507, -0.363, -0.062, 2.809, -1.876 }));
		}
		if (name == "Saturn")
		{
			// With its rings, by how open they are to Earth (Saturn's pole: IAU)
			const glm::dvec3 pole = EquatorialDirectionToWorld(40.589, 83.537);
			const double tilt = std::abs(glm::dot(pole, glm::normalize(-fromEarth)));
			return distance - 8.914 - 1.825 * tilt + 0.026 * i - 0.378 * tilt * std::exp(-2.25 * i);
		}
		if (name == "Uranus")
			return distance + Polynomial(i, { -7.110, 6.587e-3, 1.045e-4 });
		if (name == "Neptune")
			return distance - 7.00;
		// Dwarf planets: none here
		return std::nullopt;
	}
}
