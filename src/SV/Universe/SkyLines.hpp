#pragma once
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "Dahlia/Utilities/Memory.h"
#include "SV/Graphics/SceneContext.hpp"

namespace DH
{
	class CommandList;
	class GPUMesh;
	class GraphicsPipeline;
}

namespace SV
{
	struct Constellation;

	// The coordinate grids that can be drawn on the sky
	enum class SkyGrid
	{
		None,
		Equatorial, // Right ascension (every hour) and declination (every 10 degrees)
		Ecliptic,   // Ecliptic longitude and latitude
		Galactic,   // Galactic longitude and latitude
		Count
	};

	// Draws lines on the sky, as directions (seen the same from anywhere near the Sun): the
	// constellations' stick figures and a coordinate grid, behind everything else drawn
	class SkyLinesRenderer
	{
	public:
		explicit SkyLinesRenderer(const SceneContext& context);
		~SkyLinesRenderer();

		void SetConstellations(const std::vector<Constellation>& constellations);

		// Inside a pass into the scene. `viewProjection` is the camera's rotation then
		// its projection (no translation). The constellations' stars are where they are `years` (Julian
		// years) from J2000.0.
		void Render(DH::CommandList& cmd, const glm::mat4& viewProjection, SkyGrid grid, float gridOpacity,
					float constellationOpacity, double years = 0.0) const;

		// The turn from a grid's own axes (its pole along +z, longitude 0 along +x) to world axes
		[[nodiscard]] static glm::dmat3 GetGridToWorld(SkyGrid grid);

	private:
		SceneContext context;
		sRef<DH::GPUMesh> gridMesh;
		sRef<DH::GPUMesh> constellationMesh;
		sRef<DH::GraphicsPipeline> pipeline;
	};
}
