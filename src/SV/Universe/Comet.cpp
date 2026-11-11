#include "Comet.hpp"

#include <algorithm>
#include <cmath>
#include <map>

#include "Dahlia/Graphics/CommandList.h"
#include "Dahlia/Graphics/GPUMesh.h"
#include "Dahlia/Graphics/GraphicsPipeline.h"
#include "Dahlia/Maths/Geometry.h"
#include "SV/Atmosphere/Atmosphere.hpp"
#include "SV/Graphics/ShaderSources.hpp"
#include "SV/Universe/Coordinates.hpp"
#include "SV/Universe/PlanetarySystem.hpp"
#include "SV/Universe/SolarSystem.hpp"

namespace SV
{
	namespace
	{
		constexpr double TWO_PI = 6.283185307179586;
		// Gauss' gravitational constant: the mean motion (radians per day) of an orbit 1 AU across
		constexpr double GAUSSIAN_CONSTANT = 0.01720209895;
		constexpr double METRES_PER_AU = 149597870700.0;
		constexpr double SECONDS_PER_DAY = 86400.0;

		// A nucleus' density (kg/m^3), for its mass, and its geometric albedo (comets' nuclei are
		// among the darkest bodies in the solar system)
		constexpr double NUCLEUS_DENSITY = 500.0;
		constexpr float NUCLEUS_ALBEDO = 0.04f;

		// Activity: how bright a comet's coma and tails are from its absolute magnitude (compressed,
		// so faint comets still show), rising as the inverse square of its distance from the Sun (up
		// to MAX_SUNLIGHT), from nothing beyond ACTIVITY_END AU to fully on by ACTIVITY_START
		constexpr double REFERENCE_MAGNITUDE = 5.0;
		constexpr double MAGNITUDE_SCALE = 0.12;
		constexpr double MAX_SUNLIGHT = 25.0;
		constexpr double ACTIVITY_START = 2.5;
		constexpr double ACTIVITY_END = 5.0;

		// The tails and coma, for an activity of 1 (they grow as its square root, to at most
		// MAX_TAIL_SCALE times this): lengths (AU) and widths at their ends (fractions of
		// their lengths), and the coma's radius (km)
		constexpr double ION_TAIL_LENGTH = 0.25;
		constexpr double DUST_TAIL_LENGTH = 0.15;
		constexpr double MAX_TAIL_SCALE = 6.0;
		constexpr float ION_BASE_WIDTH = 0.01f, ION_END_WIDTH = 0.05f;
		constexpr float DUST_BASE_WIDTH = 0.03f, DUST_END_WIDTH = 0.25f;
		// The dust tail curves back along the orbit by this share of its length
		constexpr double DUST_LAG = 0.35;
		constexpr double COMA_RADIUS_KM = 150000.0;
		// Not drawn below this activity
		constexpr float MIN_ACTIVITY = 0.01f;

		constexpr uint32_t STRIP_SEGMENTS = 48;

		// Mirrors Shaders/Include/CometPushConstants.glsl
		struct CometPushConstants
		{
			glm::vec4 nucleus; // xyz = the nucleus (render coordinates), w = part (PART_*)
			glm::vec4 along;   // xyz = the tail's straight run, w = its width at the nucleus
			glm::vec4 curve;   // xyz = how far its end curves aside, w = its width at the end
			glm::vec4 colour;  // rgb, a = brightness
		};
		static_assert(sizeof(CometPushConstants) == 64);
		constexpr float PART_COMA = 0.0f;
		constexpr float PART_ION_TAIL = 1.0f;
		constexpr float PART_DUST_TAIL = 2.0f;

		// x - sin x, precise for small x (where the difference would cancel)
		double XMinusSin(const double x)
		{
			if (std::abs(x) > 0.1)
				return x - std::sin(x);
			const double x2 = x * x;
			return x * x2 / 6.0 * (1.0 - x2 / 20.0 * (1.0 - x2 / 42.0 * (1.0 - x2 / 72.0)));
		}

		// Kepler's equation M = E - e sin E, written as (1 - e) E + e (E - sin E) so it stays precise
		// for the near-parabolic orbits (e within 1e-4 of 1) near perihelion
		double EccentricAnomaly(const double meanAnomaly, const double e)
		{
			double E = std::abs(meanAnomaly) < 1e-3 ? std::cbrt(6.0 * meanAnomaly) : meanAnomaly + 0.85 * e * (std::sin(meanAnomaly) < 0.0 ? -1.0 : 1.0);
			for (int i = 0; i < 60; i++)
			{
				const double s = std::sin(0.5 * E);
				const double f = (1.0 - e) * E + e * XMinusSin(E) - meanAnomaly;
				const double derivative = (1.0 - e) + 2.0 * e * s * s;
				const double step = f / derivative;
				E -= step;
				if (std::abs(step) < 1e-14 * std::max(1.0, std::abs(E)))
					break;
			}
			return E;
		}
	}

	const std::vector<CometData>& GetCometData()
	{
		// JPL Small-Body Database elements (heliocentric, ecliptic J2000); nuclei's radii from the
		// missions that visited them, or estimates
		static const std::vector<CometData> comets = {
			{ "Halley", 0.574863831374, 0.967935995695, 162.1905300439, 59.0989472061, 112.2414314638, -5075.026384, 5.5, 5.5,
			  "1P/Halley: the best-known periodic comet, returning every 76 years (next perihelion 2061)" },
			{ "Encke", 0.339412446125, 0.846996922613, 11.3396123910, 334.0138093663, 187.2834304669, 8695.034840, 2.4, 15.8,
			  "2P/Encke: the shortest-period bright comet, every 3.3 years" },
			{ "67P/Churyumov-Gerasimenko", 1.243265640702, 0.640908130900, 7.0402949375, 50.1355737716, 12.7982497023, 5702.588658, 1.7, 12.9,
			  "Rosetta's comet, orbited from 2014 to 2016" },
			{ "Tempel 1", 1.542540469976, 0.509702832696, 10.4734281544, 68.7535746805, 179.1972753699, 6058.070725, 3.0, 12.9,
			  "9P/Tempel 1: struck by Deep Impact in 2005" },
			{ "Wild 2", 1.595856073148, 0.537398907385, 3.2370041736, 136.1102208501, 41.7252308511, 8384.284580, 2.0, 9.8,
			  "81P/Wild 2: Stardust brought its dust back to Earth in 2006" },
			{ "Swift-Tuttle", 0.959516155069, 0.963225755046, 113.4538169972, 139.3811920816, 152.9821676306, -2576.500215, 13.0, 4.5,
			  "109P/Swift-Tuttle: the parent of the Perseid meteors, returning every 133 years" },
			{ "Pons-Brooks", 0.780861133778, 0.954561244242, 74.1909102515, 255.8553515784, 198.9879991136, 8876.631158, 15.0, 5.0,
			  "12P/Pons-Brooks: a Halley-type comet with outbursts, at perihelion in 2024" },
			{ "Hale-Bopp", 0.890537663548, 0.994981002763, 89.2875942474, 282.7334213962, 130.4146670659, -1007.865093, 30.0, 4.8,
			  "C/1995 O1 (Hale-Bopp): the Great Comet of 1997, seen with the naked eye for 18 months" },
			{ "Hyakutake", 0.230223531026, 0.999891647045, 124.9220493922, 188.0451319922, 130.1751209781, -1340.105855, 2.1, 7.4,
			  "C/1996 B2 (Hyakutake): the Great Comet of 1996, passing 0.1 AU from Earth, its ion tail 3.8 AU long" },
			{ "NEOWISE", 0.294651249381, 0.999178026253, 128.9375027595, 61.0104281854, 37.2786584481, 7489.178898, 2.5, 12.1,
			  "C/2020 F3 (NEOWISE): the brightest comet of the northern sky since Hale-Bopp, in July 2020" },
		};
		return comets;
	}

	Comet::Comet(const CometData& dataIn) :
		Planet(4.0 / 3.0 * 3.14159265358979 * std::pow(dataIn.radiusKm * 1000.0, 3.0) * NUCLEUS_DENSITY, nullptr),
		data(dataIn)
	{
		mytype = CelestrialBodyType::Comet;
		scaling = glm::vec3((float)(data.radiusKm / Universe::KM_PER_UNIT));

		// The nuclei share an atmosphere (a vacuum, lit as at 1 AU)
		static std::weak_ptr<SV::Atmosphere::IAtmosphere> vacuum;
		planetAtmo = vacuum.lock();
		if (planetAtmo == nullptr)
		{
			planetAtmo = make<SV::Atmosphere::AirlessAtmosphere>(1.0);
			vacuum = planetAtmo;
		}
		diffuseMap = GetColourTexture(glm::vec3(1.0f, 0.95f, 0.9f));
		litSurface = true;
		surfaceAlbedo = 1.25f * NUCLEUS_ALBEDO;

		// The orbit's axes (to perihelion, and along the motion there) in world coordinates
		using Universe::DEGREES;
		const double w = data.argumentOfPerihelion * DEGREES, node = data.ascendingNode * DEGREES;
		const double inclination = data.inclination * DEGREES;
		const double cw = std::cos(w), sw = std::sin(w), cn = std::cos(node), sn = std::sin(node);
		const double ci = std::cos(inclination), si = std::sin(inclination);
		periapsisAxis = Universe::EclipticToWorld({ cw * cn - sw * sn * ci, cw * sn + sw * cn * ci, sw * si });
		motionAxis = Universe::EclipticToWorld({ -sw * cn - cw * sn * ci, -sw * sn + cw * cn * ci, cw * si });
		semiMajorAxis = data.perihelionDistance / (1.0 - data.eccentricity);
		meanMotion = GAUSSIAN_CONSTANT / (semiMajorAxis * std::sqrt(semiMajorAxis));
	}

	void Comet::GetHeliocentricState(const double days, glm::dvec3& position, glm::dvec3& velocity) const
	{
		const double e = data.eccentricity, a = semiMajorAxis;
		const double daysTT = days + Universe::TT_MINUS_UTC_DAYS;
		const double meanAnomaly = std::remainder(meanMotion * (daysTT - data.perihelionTime), TWO_PI);
		const double E = EccentricAnomaly(meanAnomaly, e);
		const double s = std::sin(0.5 * E);
		// x = a (cos E - e) = q - 2 a sin^2(E / 2), precise near perihelion
		const double x = data.perihelionDistance - 2.0 * a * s * s;
		const double b = a * std::sqrt((1.0 - e) * (1.0 + e));
		const double y = b * std::sin(E);
		position = (periapsisAxis * x + motionAxis * y) * Universe::AU_IN_UNITS;

		const double rate = meanMotion / ((1.0 - e) + 2.0 * e * s * s); // dE/dt (radians per day)
		velocity = (periapsisAxis * (-a * std::sin(E)) + motionAxis * (b * std::cos(E))) * rate * METRES_PER_AU / SECONDS_PER_DAY;
	}

	CometRenderer::CometRenderer(const SceneContext& context)
	{
		// A strip along the tail: each vertex its share of the way along (x) and its side (y)
		DH::Mesh_F32 data(2, (size_t)(STRIP_SEGMENTS + 1) * 4, 0, 0, 0);
		std::vector<float>& vertices = data.GetVertexArray();
		for (uint32_t i = 0; i <= STRIP_SEGMENTS; i++)
		{
			const float t = (float)i / (float)STRIP_SEGMENTS;
			vertices[4 * i] = t;
			vertices[4 * i + 1] = -1.0f;
			vertices[4 * i + 2] = t;
			vertices[4 * i + 3] = 1.0f;
		}
		strip = DH::GPUMesh::Create(data);

		DH::GraphicsPipelineDesc desc;
		desc.vertexShader = Shaders::Create("Comet.vert");
		desc.fragmentShader = Shaders::Create("Comet.frag");
		desc.vertexBindings = strip->GetVertexBindings();
		desc.vertexAttributes = strip->GetVertexAttributes();
		desc.topology = DH::PrimitiveTopology::TriangleStrip;
		desc.raster.cullMode = DH::CullMode::None;
		// Glowing gas and dust: hidden by the bodies in front, adding to what is behind
		desc.depth = { true, false, DH::CompareOp::Less };
		desc.blend = DH::BlendPreset::AdditiveOne;
		desc.targetLayout = context.targetLayout;
		desc.bindGroupLayouts = { context.frameLayout };
		desc.pushConstantSize = sizeof(CometPushConstants);
		pipeline = DH::GraphicsPipeline::Create(desc);
	}

	CometRenderer::~CometRenderer() = default;

	void CometRenderer::Render(DH::CommandList& cmd, const std::vector<const Comet*>& comets, const glm::vec3& sun, const float opacity) const
	{
		if (opacity <= 0.0f || brightness <= 0.0f)
			return;
		bool bound = false;
		for (const Comet* comet : comets)
		{
			const float activity = comet->GetActivity();
			if (activity < MIN_ACTIVITY)
				continue;
			if (!bound)
			{
				cmd.BindPipeline(*pipeline);
				bound = true;
			}

			const glm::vec3 nucleus = comet->GetTranslation();
			const glm::dvec3 awayFromSun = glm::normalize(glm::dvec3(nucleus - sun));
			const glm::dvec3 velocity = comet->GetHeliocentricVelocity();
			const glm::dvec3 forward = glm::length(velocity) > 0.0 ? glm::normalize(velocity) : glm::dvec3(0.0);
			const double scale = std::min(std::sqrt((double)activity), MAX_TAIL_SCALE);
			const float light = brightness * opacity * std::min(activity, 4.0f);

			auto Draw = [&](const float part, const glm::dvec3& along, const glm::dvec3& curve, const float baseWidth,
							const float endWidth, const glm::vec3& colour, const float strength)
			{
				cmd.PushConstants(CometPushConstants{ glm::vec4(nucleus, part), glm::vec4(glm::vec3(along), baseWidth),
													  glm::vec4(glm::vec3(curve), endWidth), glm::vec4(colour, strength) });
				strip->Draw(cmd);
			};

			// The dust tail: away from the Sun, bending back along the orbit
			const double dustLength = DUST_TAIL_LENGTH * scale * Universe::AU_IN_UNITS;
			Draw(PART_DUST_TAIL, awayFromSun * dustLength, -forward * (DUST_LAG * dustLength), DUST_BASE_WIDTH * (float)dustLength,
				 DUST_END_WIDTH * (float)dustLength, glm::vec3(1.0f, 0.9f, 0.74f), 1.2f * light);
			// The ion tail: straight away from the Sun
			const double ionLength = ION_TAIL_LENGTH * scale * Universe::AU_IN_UNITS;
			Draw(PART_ION_TAIL, awayFromSun * ionLength, glm::dvec3(0.0), ION_BASE_WIDTH * (float)ionLength,
				 ION_END_WIDTH * (float)ionLength, glm::vec3(0.42f, 0.66f, 1.0f), 0.8f * light);
			// The coma around the nucleus
			const double comaRadius = COMA_RADIUS_KM * scale / Universe::KM_PER_UNIT;
			Draw(PART_COMA, glm::dvec3(0.0), glm::dvec3(0.0), (float)comaRadius, (float)comaRadius, glm::vec3(0.75f, 1.0f, 0.85f), light);
		}
	}

	float CometActivity(const CometData& data, const double sunDistanceAU)
	{
		const double sunlight = std::min(1.0 / (sunDistanceAU * sunDistanceAU), MAX_SUNLIGHT);
		const double t = std::clamp((ACTIVITY_END - sunDistanceAU) / (ACTIVITY_END - ACTIVITY_START), 0.0, 1.0);
		const double onset = t * t * (3.0 - 2.0 * t);
		return (float)(std::pow(10.0, -MAGNITUDE_SCALE * (data.absoluteMagnitude - REFERENCE_MAGNITUDE)) * sunlight * onset);
	}
}
