#pragma once
#include <vector>

#include <glm/glm.hpp>

#include "Dahlia/Utilities/Memory.h"
#include "SV/Graphics/SceneContext.hpp"
#include "Planet.hpp"

namespace DH
{
	class CommandList;
	class GPUMesh;
	class GraphicsPipeline;
}

namespace SV
{
	// A comet's heliocentric orbit (ecliptic J2000) and nucleus
	struct CometData
	{
		const char* name;
		double perihelionDistance; // q (AU)
		double eccentricity;       // Below 1: every comet here is bound
		double inclination;        // Degrees
		double ascendingNode;
		double argumentOfPerihelion;
		double perihelionTime;     // Days since J2000.0 (TDB)
		double radiusKm;           // Of its nucleus
		double absoluteMagnitude;  // M1: its total brightness 1 AU from the Sun and the observer
		const char* description;
	};

	// The comets the solar system has (JPL Small-Body Database elements)
	[[nodiscard]] const std::vector<CometData>& GetCometData();
	// How active a comet is (how bright its coma and tails are) this far from the Sun (AU)
	[[nodiscard]] float CometActivity(const CometData& data, double sunDistanceAU);

	// A comet: its nucleus drawn like an airless moon, on a Kepler orbit about the Sun computed
	// rather than integrated (a step of an hour can't follow a near-parabolic perihelion pass, and
	// the planets' pull is left out), and its coma and tails drawn by CometRenderer
	class Comet : public Planet
	{
	public:
		explicit Comet(const CometData& data);

		[[nodiscard]] const CometData& GetData() const noexcept { return data; }

		// Position from the Sun (world units, world axes) and velocity (m/s) at a time (days since
		// J2000.0, UTC)
		void GetHeliocentricState(double days, glm::dvec3& position, glm::dvec3& velocity) const;

		// How active it is now (0 far from the Sun), as last placed
		[[nodiscard]] float GetActivity() const noexcept { return activity; }
		// Its velocity relative to the Sun (m/s), as last placed
		[[nodiscard]] const glm::dvec3& GetHeliocentricVelocity() const noexcept { return heliocentricVelocity; }

	private:
		friend class Universe::PlanetarySystem;

		const CometData& data;
		double semiMajorAxis = 0.0; // AU
		double meanMotion = 0.0;    // Radians per day
		glm::dvec3 periapsisAxis{ 0.0 }; // Unit, world axes
		glm::dvec3 motionAxis{ 0.0 };    // Unit, along the motion at perihelion
		float activity = 0.0f;
		glm::dvec3 heliocentricVelocity{ 0.0 };
	};

	// Draws comets' comae and their two tails, each a glow over a strip facing the camera: the
	// straight, blue ion tail blown directly away from the Sun by the solar wind, and the broader,
	// yellowish dust tail curving behind the comet along its orbit. Both grow sharply as a comet
	// nears the Sun (the shape of real tails, not their faint true surface brightness).
	class CometRenderer
	{
	public:
		explicit CometRenderer(const SceneContext& context);
		~CometRenderer();

		// Inside the scene pass, with the frame uniforms bound at set 0. `sun` is the Sun's render
		// position.
		void Render(DH::CommandList& cmd, const std::vector<const Comet*>& comets, const glm::vec3& sun, float opacity) const;

		float brightness = 1.0f;

	private:
		sRef<DH::GPUMesh> strip;
		sRef<DH::GraphicsPipeline> pipeline;
	};
}
