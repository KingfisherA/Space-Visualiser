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
		// Its nucleus' shape: its longest radius over its mean radius, and how far it is two lobes
		// joined by a neck (0 for one body, 1 for two, as 67P is)
		float elongation = 1.15f;
		float lobes = 0.0f;
	};

	// The comets the solar system has (JPL Small-Body Database elements)
	[[nodiscard]] const std::vector<CometData>& GetCometData();
	// How active a comet is (how bright its coma and tails are) this far from the Sun (AU)
	[[nodiscard]] float CometActivity(const CometData& data, double sunDistanceAU);

	// A comet, on a Kepler orbit about the Sun computed rather than integrated (a step of an hour
	// can't follow a near-parabolic perihelion pass, and the planets' pull is left out). Its nucleus,
	// coma and tails are drawn by CometRenderer (it is a Planet for its size and lighting only).
	class Comet : public Planet
	{
	public:
		explicit Comet(const CometData& data);

		[[nodiscard]] const CometData& GetData() const noexcept { return data; }

		// Position from the Sun (world units, world axes) and velocity (m/s) at a time (days since
		// J2000.0, UTC)
		void GetHeliocentricState(double days, glm::dvec3& outPosition, glm::dvec3& outVelocity) const;

		// Its orbit's period (days), and the perihelion passage nearest before or after a time (days
		// since J2000.0, UTC)
		[[nodiscard]] double GetPeriod() const noexcept;
		[[nodiscard]] double GetPerihelion(double days, bool next) const noexcept;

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

	// Draws comets: their nuclei (irregular, pitted bodies, traced in CometNucleus.frag), and their
	// comae and two tails, each a volume marched through in Comet.frag: the straight, blue ion tail
	// blown directly away from the Sun by the solar wind, and the broader, yellowish dust tail
	// curving behind the comet along its orbit. Both grow sharply as a comet nears the Sun (the
	// shape of real tails, not their faint true surface brightness).
	class CometRenderer
	{
	public:
		explicit CometRenderer(const SceneContext& context);
		~CometRenderer();

		struct View
		{
			glm::vec3 sun{ 0.0f };    // The Sun's render position
			glm::vec3 camera{ 0.0f }; // The camera's
			float pixelAngle = 0.0f;  // The angle a pixel spans (radians)
			float opacity = 1.0f;     // Of the solar system
			bool showTails = true;    // The comae and tails (the nuclei are always drawn)
		};

		// Inside the scene pass, with the frame uniforms bound at set 0
		void Render(DH::CommandList& cmd, const std::vector<const Comet*>& comets, const View& view) const;

		// Of the comae and tails
		float brightness = 1.0f;

	private:
		sRef<DH::GPUMesh> hull; // A cube, shaped around each part in Comet.vert
		sRef<DH::GraphicsPipeline> glowPipeline;
		sRef<DH::GraphicsPipeline> nucleusPipeline;
	};
}
