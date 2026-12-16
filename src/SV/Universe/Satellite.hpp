#pragma once
#include <filesystem>
#include <vector>

#include <glm/glm.hpp>

#include "Dahlia/Utilities/Memory.h"
#include "CelestrialBody.hpp"
#include "Sgp4.hpp"

namespace SV
{
	// An Earth satellite on its orbit (SGP4, from its two-line elements): placed about Earth by
	// PlanetarySystem rather than integrated, and drawn as a label and its orbit. It is shown only
	// within SATELLITE_VALID_DAYS of its elements' epoch, beyond which they say little about where
	// it is.
	class Satellite : public CelestrialBody
	{
	public:
		explicit Satellite(const Universe::TwoLineElements& elements);

		[[nodiscard]] const Universe::Sgp4& GetModel() const noexcept { return model; }
		[[nodiscard]] const Universe::TwoLineElements& GetElements() const noexcept { return model.GetElements(); }
		// Whether it is shown: near its epoch, and its orbit could be worked out when it was last placed
		[[nodiscard]] bool IsActive() const noexcept { return active; }
		// Its position (world units) and velocity (m/s) relative to Earth's centre, world axes, as
		// last placed
		[[nodiscard]] const glm::dvec3& GetEarthOffset() const noexcept { return earthOffset; }
		[[nodiscard]] const glm::dvec3& GetEarthVelocity() const noexcept { return earthVelocity; }
		// Its height above Earth's mean radius (km), as last placed
		[[nodiscard]] double GetAltitude() const noexcept;

		// Where it is relative to Earth's centre at a time (days since J2000.0, UTC), given Earth's
		// axes then (the columns: east at its prime meridian, its north pole and its prime meridian,
		// as Planet::Spin turns it): its position (world units) and velocity (m/s, inertial), world
		// axes. False if its orbit can't be worked out then, or the time is too far from its epoch.
		bool GetEarthState(double days, const glm::dmat3& earthAxes, glm::dvec3& offset, glm::dvec3& velocity) const;

	private:
		friend class Universe::PlanetarySystem;

		Universe::Sgp4 model;
		bool active = false;
		glm::dvec3 earthOffset{ 0.0 };
		glm::dvec3 earthVelocity{ 0.0 };
	};

	// How long either side of its elements' epoch a satellite is shown (days)
	constexpr double SATELLITE_VALID_DAYS = 30.0;

	// The satellites of satellites.tle in a folder (see Tools/Catalogues/download_catalogues.py),
	// near-Earth orbits only, without those docked to another listed before them (the modules and
	// visiting craft of a space station, within 10 km of it at `days`). Empty if there is no file.
	[[nodiscard]] std::vector<sRef<Satellite>> LoadSatellites(const std::filesystem::path& directory, double days);
}
