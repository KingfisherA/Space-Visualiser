#include "OrbitLines.hpp"

#include <cmath>

#include "Dahlia/Graphics/CommandList.h"
#include "Dahlia/Graphics/GPUMesh.h"
#include "Dahlia/Graphics/GraphicsPipeline.h"
#include "Dahlia/Maths/Geometry.h"
#include "SV/Graphics/ShaderSources.hpp"
#include "SV/Universe/PlanetarySystem.hpp"
#include "SV/Graphics/DisplaySettings.hpp"

namespace SV
{
	namespace
	{
		constexpr double PI = 3.14159265358979323846;
		// Vertices around each orbit (the strip's first and last are both on the body)
		constexpr uint32_t ORBIT_SEGMENTS = 720;

		// Mirrors Shaders/Include/OrbitPushConstants.glsl
		struct OrbitPushConstants
		{
			glm::vec4 body;      // xyz = the body (render coordinates), w = its true anomaly
			glm::vec4 majorAxis; // xyz, w = opacity
			glm::vec4 minorAxis; // xyz
			glm::vec4 colour;    // rgb, a = sqrt((1 - e) / (1 + e))
		};
		static_assert(sizeof(OrbitPushConstants) == 64);
	}

	glm::dvec3 OrbitEllipse::CentreFromBody() const
	{
		return -(majorAxis * std::cos(eccentricAnomaly) + minorAxis * std::sin(eccentricAnomaly));
	}

	std::optional<OrbitEllipse> OsculatingEllipse(const glm::dvec3& position, const glm::dvec3& velocity, const double mu)
	{
		using Universe::METRES_PER_UNIT;
		const glm::dvec3 r = position * METRES_PER_UNIT;
		const double distance = glm::length(r);
		const glm::dvec3 h = glm::cross(r, velocity);
		const double angularMomentum = glm::length(h);
		if (distance <= 0.0 || angularMomentum <= 0.0 || mu <= 0.0)
			return std::nullopt;

		// From the orbit's energy, and the eccentricity vector (towards periapsis)
		const double inverseA = 2.0 / distance - glm::dot(velocity, velocity) / mu;
		if (inverseA <= 0.0)
			return std::nullopt;
		const double a = 1.0 / inverseA;
		const glm::dvec3 eccentricityVector = glm::cross(velocity, h) / mu - r / distance;
		const double e = glm::length(eccentricityVector);
		if (e >= 1.0)
			return std::nullopt;

		// Periapsis' direction (for a near-circular orbit, any: the body's), and the direction of
		// motion there
		const glm::dvec3 p = e > 1e-9 ? eccentricityVector / e : r / distance;
		const glm::dvec3 q = glm::cross(h / angularMomentum, p);
		const double b = a * std::sqrt(1.0 - e * e);

		OrbitEllipse ellipse;
		ellipse.semiMajorAxis = a / METRES_PER_UNIT;
		ellipse.eccentricity = e;
		ellipse.majorAxis = p * ellipse.semiMajorAxis;
		ellipse.minorAxis = q * (b / METRES_PER_UNIT);
		ellipse.centre = -e * ellipse.majorAxis;
		ellipse.eccentricAnomaly = std::atan2(glm::dot(r, q) / b, glm::dot(r, p) / a + e);
		ellipse.trueAnomaly = std::atan2(glm::dot(r, q), glm::dot(r, p));
		ellipse.period = 2.0 * PI * std::sqrt(a * a * a / mu);
		return ellipse;
	}

	OrbitRenderer::OrbitRenderer(const SceneContext& context)
	{
		// Each vertex is only its share of the way around (x), the shader placing it
		DH::Mesh_F32 data(2, (size_t)(ORBIT_SEGMENTS + 1) * 2, 0, 0, 0);
		std::vector<float>& vertices = data.GetVertexArray();
		for (uint32_t i = 0; i <= ORBIT_SEGMENTS; i++)
		{
			vertices[2 * i] = (float)i / (float)ORBIT_SEGMENTS;
			vertices[2 * i + 1] = 0.0f;
		}
		mesh = DH::GPUMesh::Create(data);

		DH::GraphicsPipelineDesc desc;
		desc.vertexShader = Shaders::Create("Orbit.vert");
		desc.fragmentShader = Shaders::Create("Orbit.frag");
		desc.vertexBindings = mesh->GetVertexBindings();
		desc.vertexAttributes = mesh->GetVertexAttributes();
		desc.topology = DH::PrimitiveTopology::LineStrip;
		// Faint lines hidden by the bodies in front of them, never hiding anything themselves
		desc.depth = { true, false, DH::CompareOp::Less };
		desc.blend = DH::BlendPreset::Alpha;
		desc.targetLayout = context.targetLayout;
		desc.bindGroupLayouts = { context.frameLayout };
		desc.pushConstantSize = sizeof(OrbitPushConstants);
		pipeline = DH::GraphicsPipeline::Create(desc);
	}

	OrbitRenderer::~OrbitRenderer() = default;

	void OrbitRenderer::Render(DH::CommandList& cmd, const std::vector<Line>& lines, const glm::dvec3& origin) const
	{
		bool bound = false;
		for (const Line& line : lines)
		{
			if (line.opacity <= 0.0f)
				continue;
			if (!bound)
			{
				cmd.BindPipeline(*pipeline);
				bound = true;
			}
			cmd.PushConstants(OrbitPushConstants{
				glm::vec4(glm::vec3(line.body - origin), (float)line.ellipse.trueAnomaly),
				glm::vec4(glm::vec3(line.ellipse.majorAxis), LineOpacity(line.opacity)),
				glm::vec4(glm::vec3(line.ellipse.minorAxis), 0.0f),
				glm::vec4(line.colour, (float)std::sqrt((1.0 - line.ellipse.eccentricity) / (1.0 + line.ellipse.eccentricity))) });
			mesh->Draw(cmd);
		}
	}
}
