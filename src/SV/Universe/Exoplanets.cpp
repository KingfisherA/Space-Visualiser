#include "Exoplanets.hpp"

#include <algorithm>
#include <cmath>

#include "Dahlia/Graphics/BindGroup.h"
#include "Dahlia/Graphics/CommandList.h"
#include "Dahlia/Graphics/Framebuffer.h"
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
		constexpr double AU_PER_PC = 206264.806247;
		constexpr double EARTH_RADII_PER_AU = 149597870.7 / 6371.0;
		constexpr double SOLAR_RADII_PER_AU = 215.032;

		// A system is shown as the camera comes within SHOW_START of its widest orbits, fully by
		// SHOW_END (in those orbits' radii)
		constexpr double SHOW_START = 60.0;
		constexpr double SHOW_END = 20.0;
		constexpr float ORBIT_OPACITY = 0.4f;
		const glm::vec3 ORBIT_COLOUR(0.55f, 0.8f, 0.7f);

		// Mirrors KIND_* in Shaders/Exoplanet.frag
		enum class ExoplanetKind
		{
			Lava,
			Rocky,
			Ocean,
			Ice,
			SubNeptune,
			HotGiant,
			WarmGiant,
			ColdGiant
		};

		ExoplanetKind Classify(const Exoplanet& planet)
		{
			const float t = planet.temperature;
			if (planet.radius >= 6.0f)
				return t > 1000.0f ? ExoplanetKind::HotGiant : t > 200.0f ? ExoplanetKind::WarmGiant : ExoplanetKind::ColdGiant;
			if (planet.radius >= 2.0f)
				return ExoplanetKind::SubNeptune;
			if (t > 1100.0f)
				return ExoplanetKind::Lava;
			if (t >= 230.0f && t <= 330.0f)
				return ExoplanetKind::Ocean;
			if (t < 200.0f)
				return ExoplanetKind::Ice;
			return ExoplanetKind::Rocky;
		}

		// Mirrors Shaders/Include/ExoplanetPushConstants.glsl
		struct ExoplanetPushConstants
		{
			glm::vec4 planet;
			glm::vec4 surface;
			glm::vec4 star;
			glm::vec4 params;
		};

		float Hash(const std::string& text)
		{
			uint32_t hash = 2166136261u;
			for (const char c : text)
				hash = (hash ^ (uint8_t)c) * 16777619u;
			return (float)(hash & 0xFFFFFF) / (float)0x1000000;
		}

		double SolveKepler(const double meanAnomaly, const double e)
		{
			double E = meanAnomaly + 0.85 * e * (std::sin(meanAnomaly) < 0.0 ? -1.0 : 1.0);
			for (int i = 0; i < 40; i++)
			{
				const double step = (E - e * std::sin(E) - meanAnomaly) / (1.0 - e * std::cos(E));
				E -= step;
				if (std::abs(step) < 1e-12)
					break;
			}
			return E;
		}

		// A star's colour (luminance about 1) from its temperature (K), after Tanner Helland's fit
		glm::vec3 StarColour(const float kelvin)
		{
			const float t = std::clamp(kelvin, 1500.0f, 40000.0f) / 100.0f;
			glm::vec3 c;
			c.r = t <= 66.0f ? 1.0f : std::clamp(1.2929f * std::pow(t - 60.0f, -0.1332f), 0.0f, 1.0f);
			c.g = t <= 66.0f ? std::clamp(0.3901f * std::log(t) - 0.6318f, 0.0f, 1.0f) : std::clamp(1.1299f * std::pow(t - 60.0f, -0.0755f), 0.0f, 1.0f);
			c.b = t >= 66.0f ? 1.0f : t <= 19.0f ? 0.0f : std::clamp(0.5432f * std::log(t - 10.0f) - 1.1962f, 0.0f, 1.0f);
			return c / std::max(0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b, 0.1f);
		}
	}

	ExoplanetRenderer::ExoplanetRenderer(const SceneContext& context, std::vector<PlanetarySystemEntry> systemsIn) :
		systems(std::move(systemsIn))
	{
		using Universe::DEGREES;
		orbits.reserve(systems.size());
		for (const PlanetarySystemEntry& system : systems)
		{
			System entry;
			// The line of sight from the star to the Sun, and the sky's axes about it
			const glm::dvec3 toSun = -glm::normalize(system.position);
			const glm::dvec3 skyX = glm::normalize(glm::cross(toSun, std::abs(toSun.y) < 0.99 ? glm::dvec3(0.0, 1.0, 0.0) : glm::dvec3(1.0, 0.0, 0.0)));
			const glm::dvec3 skyY = glm::cross(toSun, skyX);
			for (const Exoplanet& planet : system.planets)
			{
				Orbit orbit;
				orbit.seed = Hash(planet.name);
				orbit.a = planet.semiMajorAxis;
				orbit.e = planet.eccentricity;
				orbit.kind = (int)Classify(planet);
				orbit.meanMotion = TWO_PI / planet.period;
				// Its orbit's pole, at its inclination from the line of sight (the node's angle on the
				// sky unknown: by its system's seed, so a system's planets share a plane as most do),
				// and its periastron from its ascending node
				const double inclination = planet.inclination * DEGREES;
				const double node = TWO_PI * Hash(system.host + " node");
				const glm::dvec3 pole = std::cos(inclination) * toSun + std::sin(inclination) * (std::cos(node) * skyX + std::sin(node) * skyY);
				glm::dvec3 ascending = glm::cross(toSun, pole);
				ascending = glm::length(ascending) > 1e-9 ? glm::normalize(ascending) : skyX;
				const double w = planet.argumentOfPeriastron * DEGREES;
				orbit.periapsis = std::cos(w) * ascending + std::sin(w) * glm::cross(pole, ascending);
				orbit.motion = glm::cross(pole, orbit.periapsis);

				if (planet.transits)
				{
					// In front of its star (towards the Sun) at its transits
					const double trueAnomaly = std::atan2(glm::dot(toSun, orbit.motion), glm::dot(toSun, orbit.periapsis));
					const double E = 2.0 * std::atan2(std::sqrt(1.0 - orbit.e) * std::sin(0.5 * trueAnomaly),
													  std::sqrt(1.0 + orbit.e) * std::cos(0.5 * trueAnomaly));
					orbit.meanAnomaly = E - orbit.e * std::sin(E);
					orbit.epoch = planet.transitTime;
				}
				else
				{
					orbit.meanAnomaly = TWO_PI * orbit.seed;
					orbit.epoch = 0.0;
				}
				entry.orbits.push_back(orbit);
				entry.extent = std::max(entry.extent, orbit.a * (1.0 + orbit.e));
			}
			orbits.push_back(std::move(entry));
		}

		orbitRenderer = umake<OrbitRenderer>(context);
		quadMesh = DH::GPUMesh::Create(DH::Geometry::CreateQuad());
		DH::GraphicsPipelineDesc desc;
		desc.vertexShader = Shaders::Create("Exoplanet.vert");
		desc.fragmentShader = Shaders::Create("Exoplanet.frag");
		desc.vertexBindings = quadMesh->GetVertexBindings();
		desc.vertexAttributes = quadMesh->GetVertexAttributes();
		desc.raster.cullMode = DH::CullMode::None;
		desc.depth = { true, true, DH::CompareOp::Less };
		desc.blend = DH::BlendPreset::Alpha;
		desc.targetLayout = context.targetLayout;
		desc.bindGroupLayouts = { context.frameLayout };
		desc.pushConstantSize = sizeof(ExoplanetPushConstants);
		pipeline = DH::GraphicsPipeline::Create(desc);
	}

	ExoplanetRenderer::~ExoplanetRenderer() = default;

	double ExoplanetRenderer::GetExtent() const
	{
		return shownOrbits != nullptr ? shownOrbits->extent : 1.0;
	}

	const PlanetarySystemEntry* ExoplanetRenderer::Find(const std::string& host) const
	{
		for (const PlanetarySystemEntry& system : systems)
		{
			if (system.host == host)
				return &system;
		}
		return nullptr;
	}

	void ExoplanetRenderer::Update(const glm::dvec3& camera, const double days)
	{
		// The systems' stars move (as the catalogue's stars do)
		const double years = YearsSinceJ2000(days);
		if (basePositions.size() != systems.size())
		{
			basePositions.clear();
			for (const PlanetarySystemEntry& system : systems)
				basePositions.push_back(system.position);
			movedYears = 0.0;
		}
		if (std::abs(years - movedYears) >= 0.01)
		{
			movedYears = years;
			for (size_t i = 0; i < systems.size(); i++)
				systems[i].position = basePositions[i] + glm::dvec3(systems[i].velocity) * years;
		}

		// The nearest, in its widest orbits' radii
		shown = nullptr;
		shownOrbits = nullptr;
		presence = 0.0f;
		double nearest = SHOW_START;
		for (size_t i = 0; i < systems.size(); i++)
		{
			const double radii = glm::distance(camera, systems[i].position) * AU_PER_PC / orbits[i].extent;
			if (radii < nearest)
			{
				nearest = radii;
				shown = &systems[i];
				shownOrbits = &orbits[i];
			}
		}
		placed.clear();
		if (shown == nullptr)
			return;
		const double t = std::clamp((SHOW_START - nearest) / (SHOW_START - SHOW_END), 0.0, 1.0);
		presence = (float)(t * t * (3.0 - 2.0 * t));

		for (const Orbit& orbit : shownOrbits->orbits)
		{
			const double M = std::remainder(orbit.meanAnomaly + orbit.meanMotion * (days - orbit.epoch), TWO_PI);
			const double E = SolveKepler(M, orbit.e);
			const double b = orbit.a * std::sqrt(1.0 - orbit.e * orbit.e);
			Placed planet;
			planet.position = orbit.periapsis * (orbit.a * (std::cos(E) - orbit.e)) + orbit.motion * (b * std::sin(E));
			planet.ellipse.majorAxis = orbit.periapsis * orbit.a;
			planet.ellipse.minorAxis = orbit.motion * b;
			planet.ellipse.centre = -orbit.e * planet.ellipse.majorAxis;
			planet.ellipse.semiMajorAxis = orbit.a;
			planet.ellipse.eccentricity = orbit.e;
			planet.ellipse.eccentricAnomaly = E;
			planet.ellipse.trueAnomaly = 2.0 * std::atan2(std::sqrt(1.0 + orbit.e) * std::sin(0.5 * E), std::sqrt(1.0 - orbit.e) * std::cos(0.5 * E));
			planet.ellipse.period = TWO_PI / orbit.meanMotion * 86400.0;
			placed.push_back(planet);
		}
	}

	void ExoplanetRenderer::Render(DH::CommandList& cmd, DH::Framebuffer& target, DH::BindGroup& frameGroup, const float viewportHeight,
								   const float time) const
	{
		if (shown == nullptr || presence <= 0.0f)
			return;
		DH::RenderPassDesc pass;
		pass.target = &target;
		pass.colourLoadOp = DH::LoadOp::Load;
		cmd.BeginRenderPass(pass);
		cmd.BindGroup(0, frameGroup);

		// The orbits, about the star (at the origin)
		std::vector<OrbitRenderer::Line> lines;
		for (const Placed& planet : placed)
			lines.push_back({ planet.position, planet.ellipse, ORBIT_COLOUR, ORBIT_OPACITY * presence });
		orbitRenderer->Render(cmd, lines, glm::dvec3(0.0));

		// The planets
		cmd.BindPipeline(*pipeline);
		const glm::vec3 starColour = StarColour(shown->starTemperature);
		const float starRadius = (float)(shown->starRadius / SOLAR_RADII_PER_AU);
		for (size_t i = 0; i < placed.size(); i++)
		{
			const Exoplanet& planet = shown->planets[i];
			const Orbit& orbit = shownOrbits->orbits[i];
			cmd.PushConstants(ExoplanetPushConstants{
				glm::vec4(glm::vec3(placed[i].position), (float)(planet.radius / EARTH_RADII_PER_AU)),
				glm::vec4((float)orbit.kind, orbit.seed, planet.temperature, presence),
				glm::vec4(starColour, starRadius),
				glm::vec4(viewportHeight, time, 0.0f, 0.0f) });
			quadMesh->Draw(cmd);
		}
		cmd.EndRenderPass();
	}

	std::vector<ExoplanetRenderer::Label> ExoplanetRenderer::GetLabels() const
	{
		std::vector<Label> labels;
		if (shown == nullptr || presence < 0.5f)
			return labels;
		for (size_t i = 0; i < placed.size(); i++)
		{
			std::string name = shown->planets[i].name;
			if (name.rfind(shown->host + " ", 0) == 0)
				name = name.substr(shown->host.size() + 1);
			labels.push_back({ name, shown->position + placed[i].position / AU_PER_PC, shown->planets[i].radius / EARTH_RADII_PER_AU });
		}
		return labels;
	}
}
