#include "SolarSystem.hpp"

#include <chrono>
#include <cmath>
#include <functional>
#include <limits>
#include <utility>

#include <glm/glm.hpp>

#include "Dahlia/Maths/Maths.h"
#include "SV/Atmosphere/Atmosphere.hpp"
#include "Coordinates.hpp"
#include "MoonData.hpp"
#include "PlanetarySystem.hpp"
#include "Planet.hpp"
#include "Star.hpp"
#include "Comet.hpp"

namespace SV::Universe
{
	namespace
	{
		constexpr double METRES_PER_AU = 149597870700.0;
		constexpr double SECONDS_PER_DAY = 86400.0;
		// J2000.0 as a Unix time (2000-01-01 12:00:00 UTC)
		constexpr double J2000_UNIX_SECONDS = 946728000.0;

		constexpr double SUN_MASS = 1.98847E30;
		constexpr double SUN_RADIUS_KM = 695700.0;

		// Keplerian elements of a planet's orbit, relative to the mean ecliptic and equinox of J2000,
		// with their rates of change per Julian century. From E. M. Standish, "Keplerian Elements for
		// Approximate Positions of the Major Planets" (JPL), table 1 (valid 1800 to 2050).
		struct OrbitalElements
		{
			double semiMajorAxis, semiMajorAxisRate;         // AU
			double eccentricity, eccentricityRate;
			double inclination, inclinationRate;             // Degrees
			double meanLongitude, meanLongitudeRate;         // Degrees
			double perihelionLongitude, perihelionLongitudeRate; // Degrees
			double ascendingNode, ascendingNodeRate;         // Degrees
		};

		struct PlanetDescription
		{
			const char* name;
			std::function<sRef<Planet>()> create;
			double equatorialRadiusKm;
			OrbitalElements orbit;
			// Direction of the north pole (IAU WGCCRE 2015), equatorial J2000
			double poleRightAscension, poleDeclination; // Degrees
		};

		// Turns the body so its local +Y (its rotation axis) points along `pole`
		void PointAxis(CelestrialBody& body, const glm::dvec3& pole)
		{
			const glm::dvec3 up(0.0, 1.0, 0.0);
			const glm::dvec3 axis = glm::cross(up, pole);
			const double length = glm::length(axis);
			if (length < 1e-9)
				return;
			const double angle = std::atan2(length, glm::dot(up, pole));
			body.Rotate(glm::vec4(glm::vec3(axis / length), (float)(angle / DEGREES)));
		}

		// Heliocentric position (world units) and velocity (m/s) of an orbit at a time
		void OrbitalState(const OrbitalElements& elements, const double days, const double mu,
						  glm::dvec3& position, glm::dvec3& velocity)
		{
			const double centuries = days / 36525.0;
			const double a = (elements.semiMajorAxis + elements.semiMajorAxisRate * centuries) * METRES_PER_AU;
			const double e = elements.eccentricity + elements.eccentricityRate * centuries;
			const double inclination = (elements.inclination + elements.inclinationRate * centuries) * DEGREES;
			const double meanLongitude = elements.meanLongitude + elements.meanLongitudeRate * centuries;
			const double perihelion = elements.perihelionLongitude + elements.perihelionLongitudeRate * centuries;
			const double node = (elements.ascendingNode + elements.ascendingNodeRate * centuries) * DEGREES;
			const double argumentOfPerihelion = perihelion * DEGREES - node;
			const double meanAnomaly = std::remainder(meanLongitude - perihelion, 360.0) * DEGREES;

			// Kepler's equation, M = E - e sin E
			double E = meanAnomaly + e * std::sin(meanAnomaly);
			for (int i = 0; i < 10; i++)
				E -= (E - e * std::sin(E) - meanAnomaly) / (1.0 - e * std::cos(E));

			// In the orbit's plane, x towards perihelion
			const double b = a * std::sqrt(1.0 - e * e);
			const double rate = std::sqrt(mu / (a * a * a)) / (1.0 - e * std::cos(E)); // dE/dt
			const glm::dvec2 planePosition(a * (std::cos(E) - e), b * std::sin(E));
			const glm::dvec2 planeVelocity(-a * std::sin(E) * rate, b * std::cos(E) * rate);

			// Rotate by the argument of perihelion, the inclination and the ascending node
			const double cw = std::cos(argumentOfPerihelion), sw = std::sin(argumentOfPerihelion);
			const double cn = std::cos(node), sn = std::sin(node);
			const double ci = std::cos(inclination), si = std::sin(inclination);
			auto ToEcliptic = [&](const glm::dvec2& v)
			{
				return glm::dvec3((cw * cn - sw * sn * ci) * v.x + (-sw * cn - cw * sn * ci) * v.y,
								  (cw * sn + sw * cn * ci) * v.x + (-sw * sn + cw * cn * ci) * v.y,
								  (sw * si) * v.x + (cw * si) * v.y);
			};
			position = EclipticToWorld(ToEcliptic(planePosition)) / METRES_PER_UNIT;
			velocity = EclipticToWorld(ToEcliptic(planeVelocity));
		}

		// The planets (and dwarf planets) in order from the Sun
		const std::vector<PlanetDescription>& GetPlanetDescriptions()
		{
			// Earth's elements are those of the Earth-Moon barycentre
			static const std::vector<PlanetDescription> planets = {
				{ "Mercury", [] { return make<Mercury>(); }, 2440.53,
				  { 0.38709927, 0.00000037, 0.20563593, 0.00001906, 7.00497902, -0.00594749,
					252.25032350, 149472.67411175, 77.45779628, 0.16047689, 48.33076593, -0.12534081 },
				  281.0103, 61.4155 },
				{ "Venus", [] { return make<Venus>(); }, 6051.8,
				  { 0.72333566, 0.00000390, 0.00677672, -0.00004107, 3.39467605, -0.00078890,
					181.97909950, 58517.81538729, 131.60246718, 0.00268329, 76.67984255, -0.27769418 },
				  272.76, 67.16 },
				{ "Earth", [] { return make<Earth>(); }, 6378.137,
				  { 1.00000261, 0.00000562, 0.01671123, -0.00004392, -0.00001531, -0.01294668,
					100.46457166, 35999.37244981, 102.93768193, 0.32327364, 0.0, 0.0 },
				  0.0, 90.0 },
				{ "Mars", [] { return make<Mars>(); }, 3396.19,
				  { 1.52371034, 0.00001847, 0.09339410, 0.00007882, 1.84969142, -0.00813131,
					-4.55343205, 19140.30268499, -23.94362959, 0.44441088, 49.55953891, -0.29257343 },
				  317.68143, 52.88650 },
				// Ceres, the largest body of the asteroid belt (Dawn): JPL SBDB osculating elements at JD 2461200.5
				{ "Ceres", [] { return make<DwarfPlanet>(DwarfPlanetData{ 9.3839E20, { 0.92f, 0.92f, 0.95f }, 0.09f, 891.8f / 964.4f, 9.07417f, 2.7 }); }, 482.2,
				  { 2.76555260, 0.0, 0.07969230, 0.0, 10.58802780, 0.0,
					158.74556449, 7827.47005993, 153.54284135, 0.0, 80.24862682, 0.0 },
				  291.421, 66.758 },
				// Vesta, the brightest asteroid (Dawn): JPL SBDB osculating elements at JD 2461200.5
				{ "Vesta", [] { return make<DwarfPlanet>(DwarfPlanetData{ 2.5903E20, { 1.0f, 0.94f, 0.86f }, 0.423f, 452.66f / 569.24f, 5.34213f, 2.7 }); }, 284.6,
				  { 2.36136597, 0.0, 0.09020374, 0.0, 7.14392555, 0.0,
					-126.25099095, 9920.86064867, 255.16994109, 0.0, 103.70129327, 0.0 },
				  309.0611, 42.2324 },
				// Pallas, the most inclined of the large asteroids: JPL SBDB osculating elements at JD 2461200.5
				{ "Pallas", [] { return make<DwarfPlanet>(DwarfPlanetData{ 2.0422E20, { 0.92f, 0.95f, 1.0f }, 0.155f, 448.0f / 568.0f, 7.81322f, 2.7 }); }, 284.0,
				  { 2.76955901, 0.0, 0.23070010, 0.0, 34.93279322, 0.0,
					113.37790163, 7810.49149684, 123.85653550, 0.0, 172.88661934, 0.0 },
				  33.0, -3.0 },
				{ "Jupiter", [] { return make<Jupiter>(); }, 71492.0,
				  { 5.20288700, -0.00011607, 0.04838624, -0.00013253, 1.30439695, -0.00183714,
					34.39644051, 3034.74612775, 14.72847983, 0.21252668, 100.47390909, 0.20469106 },
				  268.056595, 64.495303 },
				{ "Saturn", [] { return make<Saturn>(); }, 60268.0,
				  { 9.53667594, -0.00125060, 0.05386179, -0.00050991, 2.48599187, 0.00193609,
					49.95424423, 1222.49362201, 92.59887831, -0.41897216, 113.66242448, -0.28867794 },
				  40.589, 83.537 },
				{ "Uranus", [] { return make<Uranus>(); }, 25559.0,
				  { 19.18916464, -0.00196176, 0.04725744, -0.00004397, 0.77263783, -0.00242939,
					313.23810451, 428.48202785, 170.95427630, 0.40805281, 74.01692503, 0.04240589 },
				  257.311, -15.175 },
				{ "Neptune", [] { return make<Neptune>(); }, 24764.0,
				  { 30.06992276, 0.00026291, 0.00859048, 0.00005105, 1.77004347, 0.00035372,
					-55.12002969, 218.45945325, 44.96476227, -0.32241464, 131.78422574, -0.00508664 },
				  299.36, 43.46 },
				// The dwarf planet (its elements are of the Pluto-Charon barycentre, which Charon's pull
				// moves Pluto 2100 km from: outside Pluto)
				{ "Pluto", [] { return make<Pluto>(); }, 1188.3,
				  { 39.48211675, -0.00031596, 0.24882730, 0.00005170, 17.14001206, 0.00004818,
					238.92903833, 145.20780515, 224.06891629, -0.04062942, 110.30393684, -0.01183482 },
				  132.993, -6.163 },
				// Haumea, a fast-spinning, elongated dwarf planet (drawn as a spheroid; its pole unknown: the ecliptic's): JPL SBDB osculating elements at JD 2461200.5
				{ "Haumea", [] { return make<DwarfPlanet>(DwarfPlanetData{ 4.006E21, { 0.97f, 0.98f, 1.0f }, 0.51f, 513.0f / 1050.0f, 3.9154f, 45.0 }); }, 1050.0,
				  { 43.06029024, 0.0, 0.19444301, 0.0, 28.20847393, 0.0,
					-167.99231238, 127.40276965, 2.47660338, 0.0, 121.78605613, 0.0 },
				  270.0, 66.5607 },
				// Makemake, a reddish dwarf planet of the Kuiper belt (its pole unknown: the ecliptic's): JPL SBDB osculating elements at JD 2461200.5
				{ "Makemake", [] { return make<DwarfPlanet>(DwarfPlanetData{ 3.1E21, { 1.0f, 0.86f, 0.72f }, 0.81f, 710.0f / 717.0f, 22.8266f, 45.0 }); }, 717.0,
				  { 45.57093317, 0.0, 0.15888900, 0.0, 29.02785604, 0.0,
					155.39032853, 117.02062563, 16.38710716, 0.0, 79.29483382, 0.0 },
				  270.0, 66.5607 },
				// Eris, the most massive dwarf planet, turned to its moon Dysnomia (its pole is unknown: the ecliptic's): JPL SBDB osculating elements at JD 2461200.5
				{ "Eris", [] { return make<DwarfPlanet>(DwarfPlanetData{ 1.6466E22, { 1.0f, 1.0f, 0.98f }, 0.96f, 1.0f, 378.96f, 90.0 }); }, 1163.0,
				  { 67.93394688, 0.0, 0.43823853, 0.0, 43.92582795, 0.0,
					21.57805595, 64.29304982, 186.79969403, 0.0, 36.00477044, 0.0 },
				  270.0, 66.5607 },
				// Sedna, a very red detached object on an orbit reaching 940 AU (its mass and pole unknown: estimated, and the ecliptic's): JPL SBDB osculating elements at JD 2461200.5
				{ "Sedna", [] { return make<DwarfPlanet>(DwarfPlanetData{ 1.0E21, { 1.0f, 0.6f, 0.45f }, 0.32f, 1.0f, 10.273f, 90.0 }); }, 497.5,
				  { 543.71952891, 0.0, 0.85988246, 0.0, 11.92527583, 0.0,
					93.45001964, 2.83943480, 95.60493886, 0.0, 144.50616627, 0.0 },
				  270.0, 66.5607 },
			};

			return planets;
		}
	}

	const BodyFacts* GetBodyFacts(const std::string& name)
	{
		// NASA planetary fact sheets; the dwarf planets from their discovery papers and missions
		constexpr double UNKNOWN = std::numeric_limits<double>::quiet_NaN();
		static const std::pair<const char*, BodyFacts> FACTS[] = {
			{ "Sun", { 609.12, 7.25, 5772.0 } },
			{ "Mercury", { 1407.6, 0.034, 440.0 } },
			{ "Venus", { -5832.5, 177.4, 737.0 } },
			{ "Earth", { 23.9345, 23.44, 288.0 } },
			{ "Mars", { 24.6229, 25.19, 210.0 } },
			{ "Ceres", { 9.07417, 4.0, 168.0 } },
			{ "Vesta", { 5.34213, 29.0, UNKNOWN } },
			{ "Pallas", { 7.81322, 84.0, 164.0 } },
			{ "Jupiter", { 9.925, 3.13, 165.0 } },
			{ "Saturn", { 10.656, 26.73, 134.0 } },
			{ "Uranus", { -17.24, 97.77, 76.0 } },
			{ "Neptune", { 16.11, 28.32, 72.0 } },
			{ "Pluto", { -153.29, 122.53, 44.0 } },
			{ "Haumea", { 3.9154, UNKNOWN, UNKNOWN } },
			{ "Makemake", { 22.8266, UNKNOWN, 40.0 } },
			{ "Eris", { 378.96, UNKNOWN, 43.0 } },
			{ "Sedna", { 10.273, UNKNOWN, UNKNOWN } },
		};
		for (const auto& [body, facts] : FACTS)
		{
			if (name == body)
				return &facts;
		}
		return nullptr;
	}

	double DaysSinceJ2000Now()
	{
		const double unixSeconds = std::chrono::duration<double>(std::chrono::system_clock::now().time_since_epoch()).count();
		return (unixSeconds - J2000_UNIX_SECONDS) / SECONDS_PER_DAY;
	}

	std::vector<SolarSystemBody> CreateSolarSystem(PlanetarySystem& system, const double daysSinceJ2000)
	{
		std::vector<SolarSystemBody> bodies;

		const sRef<PresetStars::Sun> sun = make<PresetStars::Sun>();
		sun->SetPosition(glm::dvec3(0.0));
		sun->Scale(glm::vec3((float)(SUN_RADIUS_KM / KM_PER_UNIT)));
		PointAxis(*sun, EquatorialDirectionToWorld(286.13, 63.87));
		system.Add(sun);
		bodies.push_back({ "Sun", sun, "" });

		system.SetTime(daysSinceJ2000);
		for (const PlanetDescription& description : GetPlanetDescriptions())
		{
			const sRef<Planet> planet = description.create();
			planet->Scale(glm::vec3((float)(description.equatorialRadiusKm / KM_PER_UNIT)));
			PointAxis(*planet, EquatorialDirectionToWorld(description.poleRightAscension, description.poleDeclination));

			// The elements are of the planet's system's barycentre (for Earth, the Earth-Moon
			// barycentre): the moons, added below, offset the planet from it
			std::vector<const MoonData*> moonData;
			double moonsMass = 0.0;
			for (const MoonData& data : MOON_DATA)
			{
				if (description.name == std::string(data.planet))
				{
					moonData.push_back(&data);
					moonsMass += data.massKg;
				}
			}

			glm::dvec3 position, velocity;
			const double mu = SV::Maths::Gravity::G * (SUN_MASS + planet->GetMass() + moonsMass);
			OrbitalState(description.orbit, daysSinceJ2000, mu, position, velocity);
			planet->SetPosition(position);
			planet->SetVelocity(velocity);

			system.Add(planet);
			bodies.push_back({ description.name, planet, "" });

			// The airless moons share one atmosphere (a vacuum, lit for the planet's distance)
			const double distance = description.orbit.semiMajorAxis;
			sRef<SV::Atmosphere::IAtmosphere> airless;
			for (const MoonData* data : moonData)
			{
				sRef<SV::Atmosphere::IAtmosphere> atmosphere;
				if (data->naifId == 606)
					atmosphere = make<SV::Atmosphere::TitanAtmosphere>();
				else if (data->naifId == 801)
					atmosphere = make<SV::Atmosphere::TritonAtmosphere>();
				else
				{
					if (airless == nullptr)
						airless = make<SV::Atmosphere::AirlessAtmosphere>(distance);
					atmosphere = airless;
				}
				const sRef<Moon> moon = make<Moon>(*data, atmosphere);
				system.AddMoon(moon, planet);
				bodies.push_back({ moon->GetName(), moon, description.name });
			}
		}

		// The comets
		for (const CometData& data : GetCometData())
		{
			const sRef<Comet> comet = make<Comet>(data);
			system.AddComet(comet, sun);
			bodies.push_back({ data.name, comet, "" });
		}

		// Keep the system's centre of mass still
		system.ZeroMomentum(sun);
		return bodies;
	}

	void SetSolarSystemDate(PlanetarySystem& system, const std::vector<SolarSystemBody>& bodies, const double daysSinceJ2000)
	{
		auto Find = [&bodies](const char* name) -> const sRef<CelestrialBody>*
		{
			for (const SolarSystemBody& body : bodies)
			{
				if (body.parent.empty() && body.name == name)
					return &body.body;
			}
			return nullptr;
		};
		const sRef<CelestrialBody>* sun = Find("Sun");
		if (sun == nullptr)
			return;

		system.SetState(*sun, glm::dvec3(0.0), glm::dvec3(0.0));
		for (const PlanetDescription& description : GetPlanetDescriptions())
		{
			const sRef<CelestrialBody>* planet = Find(description.name);
			if (planet == nullptr)
				continue;
			glm::dvec3 position, velocity;
			const double mu = SV::Maths::Gravity::G * (SUN_MASS + (*planet)->GetSystemMass());
			OrbitalState(description.orbit, daysSinceJ2000, mu, position, velocity);
			system.SetState(*planet, position, velocity);
		}
		// The moons for the date, and their planets around the barycentres just placed
		system.SetTime(daysSinceJ2000);
		system.ZeroMomentum(*sun);
	}
}
