#pragma once
#include <vector>

#include <glm/glm.hpp>

#include "Dahlia/Utilities/Memory.h"
#include "SV/Graphics/SceneContext.hpp"
#include "CelestrialBody.hpp"
#include "SpacecraftData.hpp"

namespace DH
{
	class Buffer;
	class CommandList;
	class GraphicsPipeline;
}

namespace SV
{
	// A spacecraft on its path through the solar system (JPL Horizons' trajectory, interpolated):
	// placed by PlanetarySystem rather than integrated, and drawn as a label and a trail
	// (SpacecraftRenderer). Before its launch and after its data ends it isn't shown.
	class Spacecraft : public CelestrialBody
	{
	public:
		explicit Spacecraft(const Universe::SpacecraftData& data);

		[[nodiscard]] const Universe::SpacecraftData& GetData() const noexcept { return data; }
		// The times (days since J2000.0) its path covers
		[[nodiscard]] double GetFirstDay() const noexcept;
		[[nodiscard]] double GetLastDay() const noexcept;
		// Whether it is shown: its path covers the time it was last placed at
		[[nodiscard]] bool IsActive() const noexcept { return active; }
		// Its velocity relative to the Sun (m/s), as last placed
		[[nodiscard]] const glm::dvec3& GetHeliocentricVelocity() const noexcept { return heliocentricVelocity; }

		// Its position from the Sun (world units, world axes) and velocity (m/s) at a time, by cubic
		// Hermite interpolation of its samples (clamped to its path's ends); whether the path covers it
		bool GetHeliocentricState(double days, glm::dvec3& outPosition, glm::dvec3& outVelocity) const;

	private:
		friend class Universe::PlanetarySystem;

		const Universe::SpacecraftData& data;
		bool active = false;
		glm::dvec3 heliocentricVelocity{ 0.0 };
	};

	// Draws the spacecraft's paths: where each has been brightest near it, fading back along it,
	// and where it will go as a faint line
	class SpacecraftRenderer
	{
	public:
		explicit SpacecraftRenderer(const SceneContext& context);
		~SpacecraftRenderer();

		struct View
		{
			glm::dvec3 sun{ 0.0 };    // The Sun (render coordinates, kept in double: the paths are
			                          // drawn relative to it, and reach hundreds of AU out)
			glm::dvec3 camera{ 0.0 }; // The camera (render coordinates)
			double days = 0.0;        // Now
			float opacity = 1.0f;
		};
		// Inside the scene's render pass, with the frame bound at set 0
		void Render(DH::CommandList& cmd, const std::vector<const Spacecraft*>& spacecraft, const View& view) const;

	private:
		// A run of a path's vertices, stored relative to its own origin so that float vertices stay
		// precise however far out the path goes
		struct Chunk
		{
			glm::dvec3 origin{ 0.0 }; // From the Sun (world units)
			double firstDay = 0.0;    // Days since J2000.0 (vertex w is days since this)
			double lastDay = 0.0;
			uint32_t first = 0;       // Its vertices in the path's buffer
			uint32_t count = 0;
		};
		struct Path
		{
			const Universe::SpacecraftData* data = nullptr;
			sRef<DH::Buffer> vertices; // xyz = from the chunk's origin (world units), w = days since its first
			std::vector<Chunk> chunks;
		};
		std::vector<Path> paths;
		// The path's chunks, and its stretch around the spacecraft (computed exactly, relative to the
		// camera, so that it runs through the spacecraft however close the camera is)
		sRef<DH::GraphicsPipeline> pipeline;
		sRef<DH::GraphicsPipeline> nearPipeline;
	};
}
