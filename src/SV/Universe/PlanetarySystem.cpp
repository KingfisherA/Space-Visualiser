#include "PlanetarySystem.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <unordered_map>

#include "Dahlia/Maths/Maths.h"
#include "Coordinates.hpp"
#include "MoonData.hpp"

namespace SV::Universe
{
	namespace
	{
		constexpr double SECONDS_PER_DAY = 86400.0;
		constexpr int CHARON_NAIF_ID = 901;
	}

	PlanetarySystem::PlanetarySystem(const sRef<SV::StarRenderer>& sRIn, const sRef<SV::PlanetRenderer>& pRIn) :
		sRenderer(sRIn),
		pRenderer(pRIn)
	{
	}

	void PlanetarySystem::ZeroMomentum(const sRef<SV::CelestrialBody>& body)
	{
		glm::dvec3 momentum(0.0);
		double mass = 0.0;
		for (const auto& other : gravitatingBodies)
		{
			mass += other->systemMass;
			if (other != body)
				momentum += other->systemMass * other->velocity;
		}
		// The body's velocity, which the others' (relative to it) are then on top of
		body->velocity = -momentum / mass;
		for (const auto& other : gravitatingBodies)
		{
			if (other != body)
				other->velocity += body->velocity;
		}
		// (The comets' velocities are on top of their sun's)
		UpdateMoons();
	}

	void PlanetarySystem::Add(const sRef<SV::CelestrialBody>& body)
	{
		switch (body->GetType())
		{
		case CelestrialBodyType::Planet:
			if (pRenderer != nullptr)
				pRenderer->Add(std::static_pointer_cast<SV::Planet>(body));
			break;
		case CelestrialBodyType::Star:
			if (sRenderer != nullptr)
				sRenderer->Add(std::static_pointer_cast<SV::Star>(body));
			break;
		case CelestrialBodyType::Moon:
			throw std::invalid_argument("Moons are added with AddMoon");
		case CelestrialBodyType::Comet:
			throw std::invalid_argument("Comets are added with AddComet");
		case CelestrialBodyType::Spacecraft:
			throw std::invalid_argument("Spacecraft are added with AddSpacecraft");
		case CelestrialBodyType::Satellite:
			throw std::invalid_argument("Satellites are added with AddSatellite");
		default:
			throw std::runtime_error("CelestrialBodyType is invalid");
		}

		celestrialBodies.push_back(body);
		gravitatingBodies.push_back(body);
	}

	void PlanetarySystem::AddMoon(const sRef<SV::Moon>& moon, const sRef<SV::CelestrialBody>& planet)
	{
		if (std::find(gravitatingBodies.begin(), gravitatingBodies.end(), planet) == gravitatingBodies.end())
			throw std::invalid_argument("A moon's planet must be added to the system first");

		if (pRenderer != nullptr)
			pRenderer->Add(moon);
		celestrialBodies.push_back(moon);
		moons.push_back({ moon, planet });
		planet->systemMass += moon->GetMass();
		UpdateMoons();
	}

	void PlanetarySystem::AddComet(const sRef<SV::Comet>& comet, const sRef<SV::CelestrialBody>& sun)
	{
		if (std::find(gravitatingBodies.begin(), gravitatingBodies.end(), sun) == gravitatingBodies.end())
			throw std::invalid_argument("A comet's sun must be added to the system first");
		// (Not drawn as a planet: CometRenderer draws its nucleus)
		celestrialBodies.push_back(comet);
		comets.push_back(comet);
		cometSun = sun;
		UpdateMoons();
	}

	void PlanetarySystem::AddSpacecraft(const sRef<SV::Spacecraft>& craft, const sRef<SV::CelestrialBody>& sun)
	{
		if (std::find(gravitatingBodies.begin(), gravitatingBodies.end(), sun) == gravitatingBodies.end())
			throw std::invalid_argument("A spacecraft's sun must be added to the system first");
		celestrialBodies.push_back(craft);
		spacecraft.push_back(craft);
		cometSun = sun;
		UpdateMoons();
	}

	void PlanetarySystem::AddSatellite(const sRef<SV::Satellite>& satellite, const sRef<SV::CelestrialBody>& earth)
	{
		if (std::find(gravitatingBodies.begin(), gravitatingBodies.end(), earth) == gravitatingBodies.end())
			throw std::invalid_argument("A satellite's planet must be added to the system first");
		celestrialBodies.push_back(satellite);
		satellites.push_back(satellite);
		satelliteEarth = earth;
		UpdateMoons();
	}

	void PlanetarySystem::SetTime(const double daysSinceJ2000)
	{
		days = daysSinceJ2000;
		UpdateMoons();
	}

	void PlanetarySystem::UpdateMoons()
	{
		// The planets' spins for the date (before the moons: Charon turns Pluto, which has none)
		for (const auto& body : gravitatingBodies)
		{
			if (body->GetType() == CelestrialBodyType::Planet)
				static_cast<SV::Planet&>(*body).Spin(days + TT_MINUS_UTC_DAYS);
		}

		// Each moon's offset from its planet, and the moons' pull on their planets (mass-weighted
		// offsets, which put the planets' systems' barycentres where the integration has them)
		std::unordered_map<CelestrialBody*, glm::dvec3> pull;
		for (const MoonOrbit& orbit : moons)
		{
			const glm::dvec3 offset = orbit.moon->GetOrbitOffset(days);
			// The orbit's pole, from its motion over a 200th of a turn
			const double step = 360.0 / std::max(std::abs(orbit.moon->GetData().meanLongitudeRate), 1e-6) / 200.0;
			const glm::dvec3 pole = glm::cross(offset, orbit.moon->GetOrbitOffset(days + step));
			orbit.moon->Orient(offset, glm::normalize(pole));
			// Pluto keeps its face to Charon, as Charon does to it
			if (orbit.moon->GetData().naifId == CHARON_NAIF_ID)
			{
				if (auto* pluto = dynamic_cast<SV::Pluto*>(orbit.planet.get()))
					pluto->FaceMoon(offset, glm::normalize(pole));
			}
			orbit.moon->position = offset; // Relative to the planet for now
			pull[orbit.planet.get()] += orbit.moon->GetMass() * offset;
		}

		for (const auto& [planet, moment] : pull)
		{
			const glm::dvec3 barycentre = planet->position - planet->barycentreOffset;
			planet->barycentreOffset = -moment / planet->systemMass;
			planet->position = barycentre + planet->barycentreOffset;
		}
		for (const MoonOrbit& orbit : moons)
			orbit.moon->position += orbit.planet->position;

		// The comets about the Sun (their velocities are kept for their tails and orbits, not
		// integrated)
		for (const sRef<SV::Comet>& comet : comets)
		{
			glm::dvec3 offset, velocity;
			comet->GetHeliocentricState(days, offset, velocity);
			comet->position = cometSun->position + offset;
			comet->velocity = cometSun->velocity + velocity;
			comet->heliocentricVelocity = velocity;
			comet->activity = CometActivity(comet->GetData(), glm::length(offset) / (149597870.7 / KM_PER_UNIT));
		}

		// The spacecraft on their paths
		for (const sRef<SV::Spacecraft>& craft : spacecraft)
		{
			glm::dvec3 offset, velocity;
			craft->active = craft->GetHeliocentricState(days, offset, velocity);
			craft->position = cometSun->position + offset;
			craft->velocity = cometSun->velocity + velocity;
			craft->heliocentricVelocity = velocity;
		}

		// The satellites about Earth (once it is placed and turned)
		if (satelliteEarth != nullptr)
		{
			const glm::dmat3 earthAxes(glm::mat3(satelliteEarth->GetRotationMatrix()));
			for (const sRef<SV::Satellite>& satellite : satellites)
			{
				glm::dvec3 offset, velocity;
				satellite->active = satellite->GetEarthState(days, earthAxes, offset, velocity);
				if (!satellite->active)
					continue;
				satellite->earthOffset = offset;
				satellite->earthVelocity = velocity;
				satellite->position = satelliteEarth->position + offset;
				satellite->velocity = satelliteEarth->velocity + velocity;
			}
		}
	}

	void PlanetarySystem::SetState(const sRef<SV::CelestrialBody>& body, const glm::dvec3& barycentre, const glm::dvec3& velocity)
	{
		body->position = barycentre + body->barycentreOffset;
		body->velocity = velocity;
	}

	void PlanetarySystem::ComputeAccelerations()
	{
		using namespace SV::Maths::Gravity;

		// Between the systems' barycentres (the offsets cancel, as each moves with its barycentre
		// within a step). Each pair once, each body pulled by the other's mass.
		accelerations.assign(gravitatingBodies.size(), glm::dvec3(0.0));
		for (size_t i = 0; i < gravitatingBodies.size(); i++)
		{
			const CelestrialBody& body1 = *gravitatingBodies[i];
			for (size_t j = i + 1; j < gravitatingBodies.size(); j++)
			{
				const CelestrialBody& body2 = *gravitatingBodies[j];
				const glm::dvec3 separation = METRES_PER_UNIT * ((body2.position - body2.barycentreOffset) -
																 (body1.position - body1.barycentreOffset));
				const double sqrDst = glm::length2(separation);
				const glm::dvec3 pull = separation * (G / (sqrDst * std::sqrt(sqrDst)));
				accelerations[i] += pull * body2.systemMass;
				accelerations[j] -= pull * body1.systemMass;
			}
		}
	}

	void PlanetarySystem::Update(const double deltaTime)
	{
		// Steps of at most an hour: Mercury's 88 day orbit then takes over 2000 steps
		constexpr double MAX_STEP = 3600.0;
		const int steps = std::max(1, (int)std::ceil(std::abs(deltaTime) / MAX_STEP));
		const double step = deltaTime / steps;

		// Leapfrog (kick, drift, kick): symplectic like the semi-implicit Euler it replaces, so orbits
		// stay stable, and also time-symmetric, so a negative step undoes a positive one
		ComputeAccelerations();
		for (int i = 0; i < steps; i++)
		{
			for (size_t b = 0; b < gravitatingBodies.size(); b++)
				gravitatingBodies[b]->velocity += accelerations[b] * (0.5 * step);
			for (const auto& body : gravitatingBodies)
				body->position += body->velocity / METRES_PER_UNIT * step;
			ComputeAccelerations();
			for (size_t b = 0; b < gravitatingBodies.size(); b++)
				gravitatingBodies[b]->velocity += accelerations[b] * (0.5 * step);
		}

		days += deltaTime / SECONDS_PER_DAY;
		UpdateMoons();
	}

	void PlanetarySystem::SetRenderOrigin(const glm::dvec3& origin)
	{
		for (const auto& body : celestrialBodies)
			body->Translate(glm::vec3(body->position - origin));
	}
}
