#include "Satellite.hpp"

#include <cmath>
#include <fstream>
#include <iostream>
#include <sstream>
#include <string>

#include "PlanetarySystem.hpp"

namespace SV
{
	namespace
	{
		constexpr double MINUTES_PER_DAY = 1440.0;
		constexpr double EARTH_MEAN_RADIUS_KM = 6371.0;
		// Satellites drawn this big (metres across), for travelling to them
		constexpr double SATELLITE_SIZE = 50.0;
		// Satellites closer than this (km) to one listed before them are taken to be docked to it
		constexpr double DOCKED_DISTANCE = 10.0;
	}

	Satellite::Satellite(const Universe::TwoLineElements& elements) :
		CelestrialBody(CelestrialBodyType::Satellite, 0.0), model(elements)
	{
		Scale(glm::vec3((float)(0.5 * SATELLITE_SIZE / 1000.0 / Universe::KM_PER_UNIT)));
	}

	double Satellite::GetAltitude() const noexcept
	{
		return glm::length(earthOffset) * Universe::KM_PER_UNIT - EARTH_MEAN_RADIUS_KM;
	}

	bool Satellite::GetEarthState(const double days, const glm::dmat3& earthAxes, glm::dvec3& offset, glm::dvec3& velocity) const
	{
		if (std::abs(days - GetElements().epoch) > SATELLITE_VALID_DAYS)
			return false;
		glm::dvec3 position, speed; // km and km/s, TEME
		if (!model.Propagate((days - GetElements().epoch) * MINUTES_PER_DAY, position, speed))
			return false;

		// TEME to Earth-fixed axes (x to Greenwich, z north): turned back by the sidereal time.
		// The velocity is turned the same way, staying inertial (without Earth's turning).
		const double angle = Universe::GreenwichMeanSiderealTime(days);
		const double c = std::cos(angle), s = std::sin(angle);
		auto ToEarthFixed = [&](const glm::dvec3& v) { return glm::dvec3(c * v.x + s * v.y, -s * v.x + c * v.y, v.z); };
		// Earth-fixed to the planet's own space (east at the prime meridian, north, the prime
		// meridian), then to world axes
		auto ToWorld = [&](const glm::dvec3& fixed) { return earthAxes * glm::dvec3(fixed.y, fixed.z, fixed.x); };
		offset = ToWorld(ToEarthFixed(position)) / Universe::KM_PER_UNIT;
		velocity = ToWorld(ToEarthFixed(speed)) * 1000.0;
		return true;
	}

	std::vector<sRef<Satellite>> LoadSatellites(const std::filesystem::path& directory, const double days)
	{
		std::ifstream file(directory / "satellites.tle", std::ios::binary);
		if (!file)
			return {};
		std::stringstream text;
		text << file.rdbuf();

		std::vector<sRef<Satellite>> satellites;
		std::vector<glm::dvec3> positions; // TEME (km) at `days`, of those kept
		int deepSpace = 0, docked = 0;
		for (const Universe::TwoLineElements& elements : Universe::ParseTwoLineElementFile(text.str()))
		{
			const sRef<Satellite> satellite = make<Satellite>(elements);
			if (!satellite->GetModel().IsValid())
			{
				deepSpace++;
				continue;
			}
			glm::dvec3 position(0.0), velocity;
			if (satellite->GetModel().Propagate((days - elements.epoch) * MINUTES_PER_DAY, position, velocity))
			{
				bool isDocked = false;
				for (const glm::dvec3& other : positions)
					isDocked = isDocked || glm::distance(other, position) < DOCKED_DISTANCE;
				if (isDocked)
				{
					docked++;
					continue;
				}
			}
			satellites.push_back(satellite);
			positions.push_back(position);
		}
		std::cout << "Satellites: " << satellites.size() << " from satellites.tle (" << docked << " docked to others and "
				  << deepSpace << " in deep-space orbits left out)\n";
		return satellites;
	}
}
