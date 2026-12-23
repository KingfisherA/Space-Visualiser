#include "SkyLines.hpp"

#include <cmath>

#include "Dahlia/Graphics/CommandList.h"
#include "Dahlia/Graphics/GPUMesh.h"
#include "Dahlia/Graphics/GraphicsPipeline.h"
#include "Dahlia/Maths/Geometry.h"
#include "SV/Graphics/ShaderSources.hpp"
#include "SV/Universe/Catalogue.hpp"
#include "SV/Universe/Coordinates.hpp"
#include "SV/Graphics/DisplaySettings.hpp"

namespace SV
{
	namespace
	{
		// Mirrors Shaders/Include/SkyLinesPushConstants.glsl
		struct SkyLinesPushConstants
		{
			glm::mat4 transform; // The lines' directions to clip space
			glm::vec4 colour;    // rgb, a = opacity
			glm::vec4 motion;    // x = Julian years since J2000.0, for the lines' motions
		};

		// The grid: meridians every MERIDIAN_STEP degrees and parallels every PARALLEL_STEP, as
		// segments of SEGMENT_STEP degrees, short of the poles by POLE_GAP
		constexpr int MERIDIAN_STEP = 15;
		constexpr int PARALLEL_STEP = 10;
		constexpr int SEGMENT_STEP = 2;
		constexpr int POLE_GAP = 10;

		const glm::vec3 GRID_COLOURS[] = { glm::vec3(0.0f), glm::vec3(0.45f, 0.7f, 1.0f), glm::vec3(1.0f, 0.8f, 0.45f),
										   glm::vec3(0.85f, 0.55f, 1.0f) };
		const glm::vec3 CONSTELLATION_COLOUR(0.55f, 0.75f, 1.0f);
		constexpr float CONSTELLATION_OPACITY = 0.45f;
		constexpr float GRID_OPACITY = 0.3f;

		glm::vec3 Direction(const double longitude, const double latitude)
		{
			const double l = longitude * Universe::DEGREES, b = latitude * Universe::DEGREES;
			return { (float)(std::cos(b) * std::cos(l)), (float)(std::cos(b) * std::sin(l)), (float)std::sin(b) };
		}

		// Lines between pairs of directions, each moving across the sky by its motion (the change in
		// its unit direction per year, kept in the mesh's normals)
		sRef<DH::GPUMesh> CreateLines(const std::vector<glm::vec3>& points, const std::vector<glm::vec3>& motions)
		{
			DH::Mesh_F32 mesh(3, points.size() * 3, points.size() * 3, 0, 0);
			std::vector<float>& vertices = mesh.GetVertexArray();
			std::vector<float>& normals = mesh.GetNormalsArray();
			for (size_t i = 0; i < points.size(); i++)
			{
				for (int c = 0; c < 3; c++)
				{
					vertices[3 * i + c] = points[i][c];
					normals[3 * i + c] = i < motions.size() ? motions[i][c] : 0.0f;
				}
			}
			return DH::GPUMesh::Create(mesh);
		}
	}

	SkyLinesRenderer::SkyLinesRenderer(const SceneContext& contextIn) :
		context(contextIn)
	{
		std::vector<glm::vec3> grid;
		for (int longitude = 0; longitude < 360; longitude += MERIDIAN_STEP)
		{
			for (int latitude = -90 + POLE_GAP; latitude < 90 - POLE_GAP; latitude += SEGMENT_STEP)
			{
				grid.push_back(Direction(longitude, latitude));
				grid.push_back(Direction(longitude, latitude + SEGMENT_STEP));
			}
		}
		for (int latitude = -90 + PARALLEL_STEP; latitude < 90; latitude += PARALLEL_STEP)
		{
			for (int longitude = 0; longitude < 360; longitude += SEGMENT_STEP)
			{
				grid.push_back(Direction(longitude, latitude));
				grid.push_back(Direction(longitude + SEGMENT_STEP, latitude));
			}
		}
		gridMesh = CreateLines(grid, {});

		DH::GraphicsPipelineDesc desc;
		desc.vertexShader = Shaders::Create("SkyLines.vert");
		desc.fragmentShader = Shaders::Create("SkyLines.frag");
		desc.vertexBindings = gridMesh->GetVertexBindings();
		desc.vertexAttributes = gridMesh->GetVertexAttributes();
		desc.topology = DH::PrimitiveTopology::Lines;
		// At the far plane: behind (and hidden by) everything else drawn
		desc.depth = { true, false, DH::CompareOp::LessOrEqual };
		desc.blend = DH::BlendPreset::Alpha;
		desc.targetLayout = context.targetLayout;
		desc.bindGroupLayouts = { context.frameLayout }; // (For the tone map their colours are for)
		desc.pushConstantSize = sizeof(SkyLinesPushConstants);
		pipeline = DH::GraphicsPipeline::Create(desc);
	}

	SkyLinesRenderer::~SkyLinesRenderer() = default;

	void SkyLinesRenderer::SetConstellations(const std::vector<Constellation>& constellations)
	{
		std::vector<glm::vec3> lines, motions;
		for (const Constellation& constellation : constellations)
		{
			for (size_t f = 0; f < constellation.figures.size(); f++)
			{
				const std::vector<glm::dvec3>& figure = constellation.figures[f];
				const std::vector<glm::dvec3>* figureMotions = f < constellation.motions.size() ? &constellation.motions[f] : nullptr;
				auto Motion = [&](const size_t i) { return figureMotions != nullptr && i < figureMotions->size() ? glm::vec3((*figureMotions)[i]) : glm::vec3(0.0f); };
				for (size_t i = 1; i < figure.size(); i++)
				{
					lines.push_back(glm::vec3(figure[i - 1]));
					motions.push_back(Motion(i - 1));
					lines.push_back(glm::vec3(figure[i]));
					motions.push_back(Motion(i));
				}
			}
		}
		constellationMesh = lines.empty() ? nullptr : CreateLines(lines, motions);
	}

	glm::dmat3 SkyLinesRenderer::GetGridToWorld(const SkyGrid grid)
	{
		using namespace Universe;
		auto Columns = [](const glm::dvec3& x, const glm::dvec3& z) { return glm::dmat3(x, glm::cross(z, x), z); };
		switch (grid)
		{
		case SkyGrid::Equatorial:
			return Columns(EquatorialDirectionToWorld(0.0, 0.0), EquatorialDirectionToWorld(0.0, 90.0));
		case SkyGrid::Galactic:
			// The galactic centre (l = 0) and north galactic pole, J2000 (IAU 1958, precessed)
			return Columns(EquatorialDirectionToWorld(266.40499, -28.93617), EquatorialDirectionToWorld(192.85948, 27.12825));
		default:
			return Columns(EclipticToWorld({ 1.0, 0.0, 0.0 }), EclipticToWorld({ 0.0, 0.0, 1.0 }));
		}
	}

	void SkyLinesRenderer::Render(DH::CommandList& cmd, const glm::mat4& viewProjection, const SkyGrid grid, const float gridOpacity,
								  const float constellationOpacity, const double years) const
	{
		const bool drawGrid = grid != SkyGrid::None && gridOpacity > 0.0f;
		const bool drawConstellations = constellationMesh != nullptr && constellationOpacity > 0.0f;
		if (!drawGrid && !drawConstellations)
			return;
		cmd.BindPipeline(*pipeline);
		cmd.BindGroup(0, *context.frameGroup);
		if (drawGrid)
		{
			// The galactic grid is pinned by orthogonalising its two J2000 directions
			glm::dmat3 toWorld = GetGridToWorld(grid);
			toWorld[1] = glm::normalize(toWorld[1]);
			toWorld[0] = glm::cross(toWorld[1], toWorld[2]);
			cmd.PushConstants(SkyLinesPushConstants{ viewProjection * glm::mat4(glm::mat3(toWorld)),
													 glm::vec4(GRID_COLOURS[(size_t)grid], LineOpacity(GRID_OPACITY * gridOpacity)), glm::vec4(0.0f) });
			gridMesh->Draw(cmd);
		}
		if (drawConstellations)
		{
			cmd.PushConstants(SkyLinesPushConstants{ viewProjection, glm::vec4(CONSTELLATION_COLOUR, LineOpacity(CONSTELLATION_OPACITY * constellationOpacity)),
													 glm::vec4((float)years, 0.0f, 0.0f, 0.0f) });
			constellationMesh->Draw(cmd);
		}
	}
}
