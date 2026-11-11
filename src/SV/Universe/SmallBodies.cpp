#include "SmallBodies.hpp"

#include <cctype>
#include <cmath>
#include <cstddef>

#include "Dahlia/Graphics/Buffer.h"
#include "Dahlia/Graphics/CommandList.h"
#include "Dahlia/Graphics/GPUMesh.h"
#include "Dahlia/Graphics/GraphicsPipeline.h"
#include "Dahlia/Maths/Geometry.h"
#include "SV/Graphics/ShaderSources.hpp"
#include "SV/Universe/Coordinates.hpp"

namespace SV
{
	namespace
	{
		constexpr double TWO_PI = 6.283185307179586;
		// Gauss' gravitational constant: the mean motion (radians per day) of an orbit 1 AU across
		constexpr double GAUSSIAN_CONSTANT = 0.01720209895;
		// The time the mean anomalies are given at (2026-06-19, JD 2461200.5, the epoch of the
		// database's elements), so the shader's time from it stays small enough for floats
		constexpr double SMALL_BODY_EPOCH = 9655.5;

		// A small body, as SmallBodies.vert reads it (per instance)
		struct SmallBodyInstance
		{
			glm::vec4 major; // xyz = to perihelion, the semi-major axis long (AU), w = eccentricity
			glm::vec4 minor; // xyz = the semi-minor axis (AU), w = mean anomaly at SMALL_BODY_EPOCH
			glm::vec4 extra; // x = mean motion (radians per day), y = absolute magnitude, z = kind
		};

		// Mirrors Shaders/Include/SmallBodiesPushConstants.glsl
		struct SmallBodiesPushConstants
		{
			glm::vec4 sun;      // xyz = the Sun (render coordinates), w = days since SMALL_BODY_EPOCH
			glm::vec4 params;   // x = world units per AU, y = brightness, z = zoom (AU), w = opacity
			glm::vec4 viewport; // xy = size (pixels)
		};

		double Kepler(const double meanAnomaly, const double e)
		{
			double E = meanAnomaly + 0.85 * e * (std::sin(meanAnomaly) < 0.0 ? -1.0 : 1.0);
			for (int i = 0; i < 30; i++)
			{
				const double step = (E - e * std::sin(E) - meanAnomaly) / (1.0 - e * std::cos(E));
				E -= step;
				if (std::abs(step) < 1e-12)
					break;
			}
			return E;
		}
	}

	SmallBodyOrbit::SmallBodyOrbit(const SmallBody& body)
	{
		using Universe::DEGREES;
		const double a = body.semiMajorAxis, e = body.eccentricity;
		const double w = body.argumentOfPeriapsis * DEGREES, node = body.ascendingNode * DEGREES;
		const double inclination = body.inclination * DEGREES;
		const double cw = std::cos(w), sw = std::sin(w), cn = std::cos(node), sn = std::sin(node);
		const double ci = std::cos(inclination), si = std::sin(inclination);
		// The orbit's axes (perihelion, and 90 degrees on along the motion) in ecliptic coordinates
		const glm::dvec3 p(cw * cn - sw * sn * ci, cw * sn + sw * cn * ci, sw * si);
		const glm::dvec3 q(-sw * cn - cw * sn * ci, -sw * sn + cw * cn * ci, cw * si);
		majorAxis = Universe::EclipticToWorld(p) * a;
		minorAxis = Universe::EclipticToWorld(q) * (a * std::sqrt(1.0 - e * e));
		eccentricity = e;
		meanMotion = GAUSSIAN_CONSTANT / (a * std::sqrt(a));
		meanAnomaly = std::fmod(body.meanAnomaly * DEGREES + meanMotion * (SMALL_BODY_EPOCH - body.epoch), TWO_PI);
		if (meanAnomaly < 0.0)
			meanAnomaly += TWO_PI;
	}

	glm::dvec3 SmallBodyOrbit::PositionAt(const double days) const
	{
		const double daysTT = days + Universe::TT_MINUS_UTC_DAYS;
		const double M = std::remainder(meanAnomaly + meanMotion * (daysTT - SMALL_BODY_EPOCH), TWO_PI);
		const double E = Kepler(M, eccentricity);
		return majorAxis * (std::cos(E) - eccentricity) + minorAxis * std::sin(E);
	}

	SmallBodyRenderer::SmallBodyRenderer(const SceneContext& context, const std::vector<SmallBody>& bodies)
	{
		quadMesh = DH::GPUMesh::Create(DH::Geometry::CreateQuad());

		std::vector<SmallBodyInstance> data;
		data.reserve(bodies.size());
		for (const SmallBody& body : bodies)
		{
			const SmallBodyOrbit orbit(body);
			data.push_back({ glm::vec4(glm::vec3(orbit.majorAxis), (float)orbit.eccentricity),
							 glm::vec4(glm::vec3(orbit.minorAxis), (float)orbit.meanAnomaly),
							 glm::vec4((float)orbit.meanMotion, body.absoluteMagnitude, (float)body.kind, 0.0f) });
			if (named.size() < MAX_NAMED)
			{
				// "3 Juno (A804 RA)" is labelled "Juno"; those known only by their provisional
				// designations ("(2002 TX300)") aren't labelled
				std::string name = body.name;
				const size_t space = name.find(' ');
				if (space != std::string::npos && space > 0 && std::isdigit((unsigned char)name[0]))
					name = name.substr(space + 1);
				const size_t bracket = name.find(" (");
				if (bracket != std::string::npos)
					name = name.substr(0, bracket);
				if (!name.empty() && name.front() != '(')
					named.push_back({ name, orbit, body.kind });
			}
		}
		count = data.size();
		if (count == 0)
			return;
		instances = DH::Buffer::Create({ data.size() * sizeof(SmallBodyInstance), DH::BufferUsage::Vertex, DH::BufferMemory::Static },
									   data.data());

		DH::GraphicsPipelineDesc desc;
		desc.vertexShader = Shaders::Create("SmallBodies.vert");
		desc.fragmentShader = Shaders::Create("SmallBodies.frag");
		desc.vertexBindings = quadMesh->GetVertexBindings();
		desc.vertexBindings.push_back({ 1, (uint32_t)sizeof(SmallBodyInstance), true });
		desc.vertexAttributes = quadMesh->GetVertexAttributes();
		desc.vertexAttributes.push_back({ 1, 1, DH::Format::RGBA32F, (uint32_t)offsetof(SmallBodyInstance, major) });
		desc.vertexAttributes.push_back({ 2, 1, DH::Format::RGBA32F, (uint32_t)offsetof(SmallBodyInstance, minor) });
		desc.vertexAttributes.push_back({ 3, 1, DH::Format::RGBA32F, (uint32_t)offsetof(SmallBodyInstance, extra) });
		desc.raster.cullMode = DH::CullMode::None;
		// Hidden by the bodies in front of them, and adding up where they crowd together
		desc.depth = { true, false, DH::CompareOp::Less };
		desc.blend = DH::BlendPreset::AdditiveOne;
		desc.targetLayout = context.targetLayout;
		desc.bindGroupLayouts = { context.frameLayout };
		desc.pushConstantSize = sizeof(SmallBodiesPushConstants);
		pipeline = DH::GraphicsPipeline::Create(desc);
	}

	SmallBodyRenderer::~SmallBodyRenderer() = default;

	void SmallBodyRenderer::Render(DH::CommandList& cmd, const View& view) const
	{
		if (count == 0 || view.opacity <= 0.0f || brightness <= 0.0f)
			return;
		const double daysTT = view.days + Universe::TT_MINUS_UTC_DAYS;
		cmd.BindPipeline(*pipeline);
		cmd.BindVertexBuffer(1, *instances);
		cmd.PushConstants(SmallBodiesPushConstants{ glm::vec4(view.sun, (float)(daysTT - SMALL_BODY_EPOCH)),
													glm::vec4(view.auInUnits, brightness, view.zoom, view.opacity),
													glm::vec4(view.viewport, 0.0f, 0.0f) });
		quadMesh->Draw(cmd, (uint32_t)count);
	}
}
