#pragma once
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "Dahlia/Utilities/Memory.h"
#include "SV/Graphics/SceneContext.hpp"
#include "SV/Universe/Catalogue.hpp"
#include "SV/Universe/OrbitLines.hpp"

namespace DH
{
	class BindGroup;
	class CommandList;
	class Framebuffer;
	class GPUMesh;
	class GraphicsPipeline;
}

namespace SV
{
	// Draws the planetary system nearest the camera (in its widest orbit), once it is near enough:
	// its planets on their orbits about their star (moving with the simulation's date), and the
	// orbits. Their orbits are turned as measured against the line of sight from the Sun (so
	// transiting planets cross their stars as seen from the solar system), the rest of their
	// orientations unknown and chosen at random. How the planets look is an artist's impression from
	// their sizes and temperatures: lava worlds, rocky worlds, ocean worlds, ice worlds, sub-Neptunes
	// and hot, warm and cold giants.
	class ExoplanetRenderer
	{
	public:
		ExoplanetRenderer(const SceneContext& context, std::vector<PlanetarySystemEntry> systems);
		~ExoplanetRenderer();

		// Picks the system shown close up from the camera's position (pc), and places its planets
		// for a time (days since J2000.0)
		void Update(const glm::dvec3& camera, double days);

		// The system shown, its centre (pc), how far it has faded in, and the extent of its orbits (AU)
		[[nodiscard]] const PlanetarySystemEntry* GetShown() const { return shown; }
		[[nodiscard]] float GetPresence() const { return presence; }
		[[nodiscard]] double GetExtent() const;

		// Outside a render pass, after the frame (bound at set 0) has been set to the system's: in AU
		// around its star. `frameGroup` is that frame's; `viewportHeight` is in pixels.
		void Render(DH::CommandList& cmd, DH::Framebuffer& target, DH::BindGroup& frameGroup, float viewportHeight, float time) const;

		// The shown system's planets: their names and positions (pc), for their labels
		struct Label
		{
			std::string name;
			glm::dvec3 position{ 0.0 };
			double radius = 0.0; // AU
		};
		[[nodiscard]] std::vector<Label> GetLabels() const;

		// The system by its host's name
		[[nodiscard]] const PlanetarySystemEntry* Find(const std::string& host) const;

	private:
		// A planet's orbit in world axes, in AU about its star
		struct Orbit
		{
			glm::dvec3 periapsis{ 0.0 }; // Unit
			glm::dvec3 motion{ 0.0 };    // Unit, along the motion at periapsis
			double a = 1.0, e = 0.0;
			double meanAnomaly = 0.0;    // At epoch (radians)
			double epoch = 0.0;          // Days since J2000.0
			double meanMotion = 0.0;     // Radians per day
			int kind = 0;                // Its look (KIND_* in Shaders/Exoplanet.frag)
			float seed = 0.0f;
		};
		struct System
		{
			std::vector<Orbit> orbits; // As the entry's planets
			double extent = 1.0;       // Its widest orbit's aphelion (AU)
		};
		struct Placed
		{
			glm::dvec3 position{ 0.0 }; // AU
			OrbitEllipse ellipse;
		};

		std::vector<PlanetarySystemEntry> systems;
		std::vector<glm::dvec3> basePositions; // The systems' positions at J2000.0
		double movedYears = 0.0;               // When they were last moved to (Julian years since J2000.0)
		std::vector<System> orbits;
		const PlanetarySystemEntry* shown = nullptr;
		const System* shownOrbits = nullptr;
		float presence = 0.0f;
		std::vector<Placed> placed; // The shown system's planets this frame

		uRef<OrbitRenderer> orbitRenderer;
		sRef<DH::GPUMesh> quadMesh;
		sRef<DH::GraphicsPipeline> pipeline;
	};
}
