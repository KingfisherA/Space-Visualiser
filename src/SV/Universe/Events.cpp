#include "Events.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <functional>
#include <optional>

#include "Comet.hpp"
#include "Coordinates.hpp"
#include "Moon.hpp"
#include "PlanetarySystem.hpp"
#include "SolarSystem.hpp"

namespace SV::Universe
{
	namespace
	{
		constexpr double SUN_RADIUS_KM = 695700.0;
		constexpr double EARTH_RADIUS_KM = 6378.137;
		constexpr double MOON_RADIUS_KM = 1737.4;
		// The Moon's mass over the Earth-Moon system's (to place Earth about their barycentre)
		constexpr double MOON_MASS_FRACTION = 0.0121505856;
		// Earth's shadow is about 2% larger than the solid Earth (its atmosphere), as Danjon's rule
		constexpr double SHADOW_ENLARGEMENT = 1.02;

		// Earth and the Moon from the Sun, and the Moon from Earth (world units)
		struct EarthMoon
		{
			glm::dvec3 earth, moon, moonFromEarth;
		};

		EarthMoon GetEarthMoon(const double days)
		{
			const glm::dvec3 barycentre = *GetHeliocentricPosition("Earth", days);
			const glm::dvec3 moon = GetGeocentricMoon(days);
			const glm::dvec3 earth = barycentre - moon * MOON_MASS_FRACTION;
			return { earth, earth + moon, moon };
		}

		// Where a planet is from Earth's centre (world units)
		glm::dvec3 FromEarth(const char* planet, const double days)
		{
			return *GetHeliocentricPosition(planet, days) - GetEarthMoon(days).earth;
		}

		double AngleBetween(const glm::dvec3& a, const glm::dvec3& b)
		{
			return std::atan2(glm::length(glm::cross(a, b)), glm::dot(a, b));
		}

		// The time of a minimum of f near `guess`, within `span` either side (golden section search)
		double Minimise(const std::function<double(double)>& f, const double guess, const double span)
		{
			constexpr double RATIO = 0.6180339887498949;
			double a = guess - span, b = guess + span;
			double c = b - RATIO * (b - a), d = a + RATIO * (b - a);
			double fc = f(c), fd = f(d);
			for (int i = 0; i < 60 && b - a > 1e-5; i++)
			{
				if (fc < fd)
				{
					b = d; d = c; fd = fc;
					c = b - RATIO * (b - a); fc = f(c);
				}
				else
				{
					a = c; c = d; fc = fd;
					d = a + RATIO * (b - a); fd = f(d);
				}
			}
			return 0.5 * (a + b);
		}

		// Each local minimum of f over [from, to], sampled every `step` and refined; with its value
		void ForEachMinimum(const std::function<double(double)>& f, const double from, const double to, const double step,
							const std::function<void(double, double)>& found)
		{
			double previous = f(from - step), current = f(from);
			for (double t = from; t <= to; t += step)
			{
				const double next = f(t + step);
				if (current <= previous && current < next)
				{
					const double time = Minimise(f, t, step);
					if (time >= from && time < to)
						found(time, f(time));
				}
				previous = current;
				current = next;
			}
		}

		std::string Format(const char* format, const double value)
		{
			char text[160];
			std::snprintf(text, sizeof(text), format, value);
			return text;
		}

		// The view of something from a direction (towards the camera) at a zoom
		SkyEvent MakeEvent(const EventKind kind, const double days, std::string title, std::string detail, std::string body,
						   const glm::dvec3& viewDirection, const float zoom)
		{
			return { kind, days, std::move(title), std::move(detail), std::move(body), glm::normalize(viewDirection), zoom };
		}

		// ---- Eclipses -----------------------------------------------------------------------------

		void FindSolarEclipses(const double from, const double to, std::vector<SkyEvent>& events)
		{
			// New moons: the Moon's elongation from the Sun (seen from Earth) at its least
			auto Elongation = [](const double days)
			{
				const EarthMoon em = GetEarthMoon(days);
				return AngleBetween(em.moonFromEarth, -em.earth);
			};
			ForEachMinimum(Elongation, from, to, 1.0, [&](const double days, double)
				{
					// The shadow's axis (from the Sun through the Moon), and how near it passes to
					// Earth's centre: gamma, in Earth radii
					const EarthMoon em = GetEarthMoon(days);
					const glm::dvec3 axis = glm::normalize(em.moon);
					const glm::dvec3 toEarth = em.earth - em.moon;
					const double along = glm::dot(toEarth, axis);
					if (along <= 0.0)
						return;
					const double gamma = glm::length(toEarth - axis * along) * KM_PER_UNIT / EARTH_RADIUS_KM;
					// The penumbra and umbra at Earth (km): the shadow cones of the Sun's limb past the Moon's
					const double sunMoon = glm::length(em.moon) * KM_PER_UNIT;
					const double alongKm = along * KM_PER_UNIT;
					const double penumbra = MOON_RADIUS_KM + (SUN_RADIUS_KM + MOON_RADIUS_KM) * alongKm / sunMoon;
					const double umbra = MOON_RADIUS_KM - (SUN_RADIUS_KM - MOON_RADIUS_KM) * alongKm / sunMoon;
					if (gamma > 1.0 + penumbra / EARTH_RADIUS_KM)
						return;
					// Central when the axis meets Earth; total if the umbra reaches it, annular if not
					std::string title;
					if (gamma < 1.0 + std::abs(umbra) / EARTH_RADIUS_KM)
						title = umbra > 0.0 ? "Total solar eclipse" : "Annular solar eclipse";
					else
						title = "Partial solar eclipse";
					// Seen from the Sun's side of Earth, the Moon's shadow on it
					events.push_back(MakeEvent(EventKind::SolarEclipse, days, title,
											   Format("The Moon's shadow passes %.2f Earth radii from Earth's centre (gamma)", gamma), "Earth",
											   -em.earth, 3.0f));
				});
		}

		void FindLunarEclipses(const double from, const double to, std::vector<SkyEvent>& events)
		{
			// Full moons: the Moon's elongation at its greatest
			auto Opposition = [](const double days)
			{
				const EarthMoon em = GetEarthMoon(days);
				return -AngleBetween(em.moonFromEarth, -em.earth);
			};
			ForEachMinimum(Opposition, from, to, 1.0, [&](const double days, double)
				{
					// How far the Moon's centre is from the axis of Earth's shadow, and the shadow's radii
					// at the Moon's distance (km)
					const EarthMoon em = GetEarthMoon(days);
					const glm::dvec3 axis = glm::normalize(em.earth);
					const double along = glm::dot(em.moonFromEarth, axis) * KM_PER_UNIT;
					const double off = glm::length(em.moonFromEarth * KM_PER_UNIT - axis * along);
					const double sunEarth = glm::length(em.earth) * KM_PER_UNIT;
					const double umbra = SHADOW_ENLARGEMENT * (EARTH_RADIUS_KM - (SUN_RADIUS_KM - EARTH_RADIUS_KM) * along / sunEarth);
					const double penumbra = SHADOW_ENLARGEMENT * (EARTH_RADIUS_KM + (SUN_RADIUS_KM + EARTH_RADIUS_KM) * along / sunEarth);
					std::string title;
					if (off + MOON_RADIUS_KM < umbra)
						title = "Total lunar eclipse";
					else if (off - MOON_RADIUS_KM < umbra)
						title = "Partial lunar eclipse";
					else if (off - MOON_RADIUS_KM < penumbra)
						title = "Penumbral lunar eclipse";
					else
						return;
					const double magnitude = (umbra - (off - MOON_RADIUS_KM)) / (2.0 * MOON_RADIUS_KM);
					// Seen from Earth's side of the Moon, in Earth's shadow
					events.push_back(MakeEvent(EventKind::LunarEclipse, days, title,
											   Format("Umbral magnitude %.2f (the share of the Moon's diameter in Earth's umbra)", magnitude), "Moon",
											   -em.moonFromEarth, 4.0f));
				});
		}

		// ---- The planets ----------------------------------------------------------------------------

		void FindTransits(const double from, const double to, std::vector<SkyEvent>& events)
		{
			for (const char* planet : { "Mercury", "Venus" })
			{
				// Inferior conjunctions: the planet's angle from the Sun (seen from Earth) at its least
				auto Separation = [planet](const double days)
				{
					const EarthMoon em = GetEarthMoon(days);
					return AngleBetween(*GetHeliocentricPosition(planet, days) - em.earth, -em.earth);
				};
				ForEachMinimum(Separation, from, to, 2.0, [&](const double days, const double separation)
					{
						const EarthMoon em = GetEarthMoon(days);
						const glm::dvec3 position = *GetHeliocentricPosition(planet, days);
						// In front of the Sun (nearer than it), within its disc
						if (glm::length(position - em.earth) > glm::length(em.earth))
							return;
						const double sunRadius = std::asin(SUN_RADIUS_KM / (glm::length(em.earth) * KM_PER_UNIT));
						if (separation > sunRadius)
							return;
						// Seen from Earth's side, in front of the Sun
						events.push_back(MakeEvent(EventKind::Transit, days, std::string("Transit of ") + planet,
												   Format("It crosses the Sun's disc %.1f arcminutes from its centre", glm::degrees(separation) * 60.0),
												   planet, em.earth - position, 8.0f));
					});
			}
		}

		void FindOppositions(const double from, const double to, std::vector<SkyEvent>& events)
		{
			for (const char* planet : { "Mars", "Jupiter", "Saturn", "Uranus", "Neptune" })
			{
				auto Elongation = [planet](const double days)
				{
					const EarthMoon em = GetEarthMoon(days);
					return -AngleBetween(*GetHeliocentricPosition(planet, days) - em.earth, -em.earth);
				};
				ForEachMinimum(Elongation, from, to, 4.0, [&](const double days, double)
					{
						const EarthMoon em = GetEarthMoon(days);
						const glm::dvec3 position = *GetHeliocentricPosition(planet, days);
						const double distanceAU = glm::length(position - em.earth) / AU_IN_UNITS;
						events.push_back(MakeEvent(EventKind::Opposition, days, std::string(planet) + " at opposition",
												   Format("Opposite the Sun in Earth's sky, fully lit and up all night, %.2f AU from Earth", distanceAU),
												   planet, em.earth - position, 6.0f));
					});
			}
		}

		void FindConjunctions(const double from, const double to, std::vector<SkyEvent>& events)
		{
			// Pairs of the naked-eye planets within a degree of each other in Earth's sky (not too near
			// the Sun to be seen)
			constexpr double MAX_SEPARATION = 1.0 * DEGREES;
			constexpr double MIN_ELONGATION = 12.0 * DEGREES;
			const std::array<const char*, 5> planets = { "Mercury", "Venus", "Mars", "Jupiter", "Saturn" };
			for (size_t i = 0; i < planets.size(); i++)
			{
				for (size_t j = i + 1; j < planets.size(); j++)
				{
					const char* a = planets[i];
					const char* b = planets[j];
					auto Separation = [a, b](const double days) { return AngleBetween(FromEarth(a, days), FromEarth(b, days)); };
					ForEachMinimum(Separation, from, to, 1.0, [&](const double days, const double separation)
						{
							if (separation > MAX_SEPARATION)
								return;
							const EarthMoon em = GetEarthMoon(days);
							const glm::dvec3 towards = FromEarth(a, days);
							if (AngleBetween(towards, -em.earth) < MIN_ELONGATION)
								return;
							// From behind Earth, looking out at them
							events.push_back(MakeEvent(EventKind::Conjunction, days, std::string(a) + " and " + b + " in conjunction",
													   Format("%.2f degrees apart in Earth's sky", glm::degrees(separation)), "Earth",
													   -towards, 4.0f));
						});
				}
			}
		}

		void FindPerihelia(const double from, const double to, std::vector<SkyEvent>& events)
		{
			for (const CometData& comet : GetCometData())
			{
				const double a = comet.perihelionDistance / (1.0 - comet.eccentricity); // AU
				const double period = 365.25 * a * std::sqrt(a);                         // Days
				const double first = comet.perihelionTime - TT_MINUS_UTC_DAYS;
				for (double passage = first + std::ceil((from - first) / period) * period; passage < to; passage += period)
				{
					const glm::dvec3 earth = GetEarthMoon(passage).earth;
					events.push_back(MakeEvent(EventKind::Perihelion, passage, std::string(comet.name) + " at perihelion",
											   Format("Nearest the Sun, %.2f AU from it, at its brightest and its tails longest", comet.perihelionDistance),
											   comet.name, -earth, 30.0f));
				}
			}
		}
	}

	const char* GetEventKindName(const EventKind kind)
	{
		switch (kind)
		{
		case EventKind::SolarEclipse: return "Solar eclipse";
		case EventKind::LunarEclipse: return "Lunar eclipse";
		case EventKind::Transit: return "Transit";
		case EventKind::Opposition: return "Opposition";
		case EventKind::Conjunction: return "Conjunction";
		case EventKind::Perihelion: return "Comet";
		default: return "Event";
		}
	}

	std::vector<SkyEvent> FindEvents(const double fromDays, const double toDays)
	{
		std::vector<SkyEvent> events;
		FindSolarEclipses(fromDays, toDays, events);
		FindLunarEclipses(fromDays, toDays, events);
		FindTransits(fromDays, toDays, events);
		FindOppositions(fromDays, toDays, events);
		FindConjunctions(fromDays, toDays, events);
		FindPerihelia(fromDays, toDays, events);
		std::sort(events.begin(), events.end(), [](const SkyEvent& a, const SkyEvent& b) { return a.days < b.days; });
		return events;
	}
}
