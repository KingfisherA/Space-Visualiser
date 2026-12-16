#pragma once
#include <vector>

#include "CelestrialBody.hpp"
#include "Comet.hpp"
#include "Moon.hpp"
#include "Spacecraft.hpp"
#include "Planet.hpp"
#include "Satellite.hpp"
#include "Star.hpp"

namespace SV::Universe
{
	// Length of one unit of world space: Earth's mean radius. Velocities are in m/s.
	constexpr double METRES_PER_UNIT = 6371000.0;
	constexpr double KM_PER_UNIT = METRES_PER_UNIT / 1000.0;

	// A set of stars and planets under mutual gravitation, and the planets' moons. Bodies added here
	// are also added to the renderer for their type (the renderers may be null, for a system that
	// is only simulated, as the tests').
	//
	// The stars and planets are integrated (each planet with its moons as one body at their
	// barycentre). The moons follow orbits computed from their mean elements about their planets,
	// which stay accurate at any time scale (a step of an hour can't follow Phobos' 7.7 hour orbit),
	// and the planets are offset from their systems' barycentres by their moons' pull.
	class PlanetarySystem
	{
	public:
		PlanetarySystem(const sRef<SV::StarRenderer>& sRIn, const sRef<SV::PlanetRenderer>& pRIn);

		void Add(const sRef<SV::CelestrialBody>& body);
		// Adds a moon of `planet` (which must have been added), and its mass to the planet's system
		void AddMoon(const sRef<SV::Moon>& moon, const sRef<SV::CelestrialBody>& planet);

		// Adds a comet, which orbits `sun` (which must have been added)
		void AddComet(const sRef<SV::Comet>& comet, const sRef<SV::CelestrialBody>& sun);

		// Adds a spacecraft, which flies about `sun` (which must have been added) on its trajectory
		void AddSpacecraft(const sRef<SV::Spacecraft>& spacecraft, const sRef<SV::CelestrialBody>& sun);

		// Adds an Earth satellite, which orbits `earth` (which must have been added)
		void AddSatellite(const sRef<SV::Satellite>& satellite, const sRef<SV::CelestrialBody>& earth);

		// Every body, moons, comets, spacecraft and satellites included
		[[nodiscard]] const std::vector<sRef<SV::CelestrialBody>>& GetBodies() const { return celestrialBodies; }

		// The simulation's time, in days since J2000.0 (UTC). Setting it moves the moons, not the
		// integrated bodies.
		void SetTime(double daysSinceJ2000);
		[[nodiscard]] double GetTime() const noexcept { return days; }

		// Takes the other bodies' velocities as relative to `body` (as heliocentric elements give
		// them), and gives every body the velocity that keeps those while the system's total momentum
		// is zero, so its centre of mass stays still. Call once the others' velocities are set.
		void ZeroMomentum(const sRef<SV::CelestrialBody>& body);

		// Places an integrated body's system: its barycentre (world units) and the barycentre's
		// velocity (m/s). The body itself is placed off its barycentre by its moons' pull, as before.
		void SetState(const sRef<SV::CelestrialBody>& body, const glm::dvec3& barycentre, const glm::dvec3& velocity);

		// Advances the simulation by deltaTime seconds (backwards if negative: the integration is
		// time-reversible, so running back retraces the orbits run forwards)
		void Update(double deltaTime);

		// Places each body's render translation at its position relative to `origin`
		void SetRenderOrigin(const glm::dvec3& origin);

	private:
		// Places the moons and comets for the current time, and the planets around their barycentres,
		// turned as their spins have them
		void UpdateMoons();
		// Each integrated body's acceleration (m/s^2) from the others, into `accelerations`
		void ComputeAccelerations();

		struct MoonOrbit
		{
			sRef<SV::Moon> moon;
			sRef<SV::CelestrialBody> planet;
		};

		std::vector<sRef<SV::CelestrialBody>> celestrialBodies;
		// The integrated bodies (stars, and planets with their moons)
		std::vector<sRef<SV::CelestrialBody>> gravitatingBodies;
		std::vector<MoonOrbit> moons;
		std::vector<sRef<SV::Comet>> comets;
		std::vector<sRef<SV::Spacecraft>> spacecraft;
		std::vector<sRef<SV::Satellite>> satellites;
		sRef<SV::CelestrialBody> satelliteEarth; // What the satellites orbit
		sRef<SV::CelestrialBody> cometSun; // What the comets orbit
		std::vector<glm::dvec3> accelerations; // Of gravitatingBodies, by index
		double days = 0.0;
		sRef<SV::StarRenderer> sRenderer;
		sRef<SV::PlanetRenderer> pRenderer;
	};
}
