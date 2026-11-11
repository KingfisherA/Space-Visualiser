#pragma once
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "Dahlia/Utilities/Memory.h"
#include "SV/Graphics/SceneContext.hpp"
#include "SV/Universe/Catalogue.hpp"

namespace DH
{
	class Buffer;
	class CommandList;
	class GPUMesh;
	class GraphicsPipeline;
}

namespace SV
{
	// Where a small body's orbit puts it, from its elements (ecliptic J2000, world axes)
	struct SmallBodyOrbit
	{
		glm::dvec3 majorAxis{ 0.0 }; // To perihelion, the semi-major axis long (AU)
		glm::dvec3 minorAxis{ 0.0 }; // The semi-minor axis long (AU), along the motion at perihelion
		double eccentricity = 0.0;
		double meanAnomaly = 0.0;    // At SMALL_BODY_EPOCH (radians)
		double meanMotion = 0.0;     // Radians per day

		explicit SmallBodyOrbit(const SmallBody& body);
		// Its position from the Sun (AU, world axes) at a time (days since J2000.0)
		[[nodiscard]] glm::dvec3 PositionAt(double days) const;
	};

	// Draws the asteroids and trans-Neptunian objects as points, each moved along its Kepler orbit
	// on the GPU (the planets' pull on them over the decades shown is left out). Their light is
	// their reflected sunlight, from their absolute magnitudes and distances from the Sun, raised
	// with the zoom so the belts can still be seen from across the solar system (as the
	// universe's stars are).
	class SmallBodyRenderer
	{
	public:
		// The brightest are named (Juno, Hygiea and so on), up to this many
		static constexpr size_t MAX_NAMED = 60;

		SmallBodyRenderer(const SceneContext& context, const std::vector<SmallBody>& bodies);
		~SmallBodyRenderer();

		struct View
		{
			glm::vec3 sun{ 0.0f };     // The Sun (render coordinates)
			double days = 0.0;         // The simulation's time (days since J2000.0)
			float auInUnits = 1.0f;    // World units per AU
			float zoom = 1.0f;         // The camera's distance from its centre (AU)
			glm::vec2 viewport{ 1.0f }; // Pixels
			float opacity = 1.0f;      // Fading out as the camera leaves the solar system
		};

		// Inside the scene pass, with the frame uniforms bound at set 0
		void Render(DH::CommandList& cmd, const View& view) const;

		// The named bodies (brightest first) and their orbits, for their labels
		struct Named
		{
			std::string name;
			SmallBodyOrbit orbit;
			SmallBodyKind kind;
		};
		[[nodiscard]] const std::vector<Named>& GetNamed() const { return named; }
		[[nodiscard]] size_t GetCount() const { return count; }

		float brightness = 1.0f;

	private:
		sRef<DH::GPUMesh> quadMesh;
		sRef<DH::Buffer> instances;
		size_t count = 0;
		sRef<DH::GraphicsPipeline> pipeline;
		std::vector<Named> named;
	};
}
