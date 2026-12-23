#include "CompactObject.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <memory>
#include <numbers>

#include "Dahlia/Graphics/BindGroup.h"
#include "Dahlia/Graphics/Buffer.h"
#include "Dahlia/Graphics/CommandList.h"
#include "Dahlia/Graphics/Framebuffer.h"
#include "Dahlia/Graphics/GraphicsPipeline.h"
#include "Dahlia/Graphics/Texture.h"
#include "SV/Graphics/ShaderSources.hpp"
#include "Star.hpp"
#include "SV/Graphics/DisplaySettings.hpp"

namespace SV
{
	namespace
	{
		// Mirrors CompactObjectUniforms in Shaders/CompactObject.frag (std140)
		struct CompactObjectUniforms
		{
			glm::vec4 centre;   // xyz = the object's centre (render coordinates), w = time
			glm::vec4 disc;     // x = inner radius, y = outer radius (0 for no disc), z = opacity, w = brightness
			glm::vec4 discLook; // x = Doppler beaming, y = gravitational redshift, z = peak temperature, w = turbulence
			glm::vec4 jets;     // x = brightness (0 for none), y = speed (c), z = tan(half opening angle), w = length
			glm::vec4 sky;      // x = star brightness, y = sky brightness, z = pixel angle, w = escape radius
			glm::vec4 star;     // x = radius (0 for a black hole), y = brightness, z = temperature, w = cos(hot spot radius)
			glm::vec4 magnetic; // xyz = the magnetic axis, w = hot spot brightness
			glm::vec4 beams;    // x = brightness (0 for none), y = half width (radians), z = length, w = magnetosphere
			glm::vec4 surface;  // xyz = a unit vector across the magnetic axis, turning with the star, w = surface detail
			glm::vec4 glare;    // x = brightness, y = size
			glm::vec4 skyMap;   // x = the angle across a texel of the sky map's first level (0 until it is baked), y = its last level
			glm::vec4 discShape; // x = half thickness (0 for a thin sheet), y = brightness falloff, z = colour saturation, w = the companions' colour saturation
			// The companions: xyz = centre (from the object), w = radius (0 for none; a donor's
			// bounding radius); x = temperature, y = brightness, z = 1 for a Roche lobe filling
			// donor, w = irradiation
			std::array<glm::vec4, MAX_COMPANION_STARS> companion;
			std::array<glm::vec4, MAX_COMPANION_STARS> companionLook;
			// The donor's Roche lobe, in its orbit's units (the separation 1, the centre of mass at
			// the origin): x = the object's share of their mass, y = L1, z = the surface's
			// potential, w = the gravity at its back
			glm::vec4 roche;
			glm::vec4 rocheFrame; // xyz = towards the donor (unit), w = the separation
			// The stream from L1 to the disc: xyz = each point (from the object), w = its width
			std::array<glm::vec4, STREAM_POINTS> stream;
			// x = brightness (0 for none), y = temperature, z = opacity, w = its bounding sphere's radius
			glm::vec4 streamLook;
			glm::vec4 streamBounds; // xyz = its bounding sphere's centre, w = its length
			// Where it strikes the disc: x = the angle (radians, atan2(z, x)), y = the radius, z = 1 if it does
			glm::vec4 impact;
			// The feeding's details (each 0 for none): x = the spiral arms' strength, y = their
			// winding, z = the rim's height (of its radius), w = the rim's radius
			glm::vec4 discDepth;
			glm::vec4 streamImpact; // x = the shock and spray, y = the overflow, z = the stream's acceleration
			glm::vec4 donorLight;   // x = the disc's shadow, y = its half height (tan), z = the nose's glow
			glm::vec4 wind;         // x = brightness, y = focus towards the object, z = reach (the donor's radii)
			// x = the curtains' brightness, y = their field lines' L (star radii), z = the corona's
			// brightness, w = its size
			glm::vec4 engine;
			// The stream's gas at each point: x = density, y = temperature (of the stream's), z = its
			// texture's place along it; and the spheres around each section of its points
			std::array<glm::vec4, STREAM_POINTS> streamGas;
			std::array<glm::vec4, STREAM_SECTIONS> streamSections;
			glm::vec4 streamKind;   // x = its point count, y = 1 for a disrupted star's debris, z = the last of its points that has returned
			glm::vec4 starStretch;  // xyz = the axis the first companion is drawn out along (unit), w = how much
			glm::vec4 jitter;       // TemporalAccumulator::Begin's
			std::array<glm::vec4, BLACKBODY_TABLE_SIZE> blackbody;
		};

		// Rays that have left this far (and are heading away) see the sky. It takes in the disc and
		// the jets or beams, and is far enough out that what bending remains is slight.
		constexpr float MIN_ESCAPE_RADIUS = 40.0f;

		// The stream is this much wider (of its width) where it leaves the donor's nose, narrowing
		// over this fraction of its length into its neck
		constexpr float STREAM_FUNNEL = 1.2f;
		constexpr float STREAM_FUNNEL_LENGTH = 0.06f;
		constexpr float ESCAPE_MARGIN = 1.5f;

		// The time is kept within this, a multiple of the disc's flow period (FLOW_PERIOD in
		// Shaders/CompactObject.frag), so it stays precise in a float
		constexpr double TIME_WRAP = 30.0 * 200.0;
		constexpr double TAU = 2.0 * std::numbers::pi;

		// The sky map's size (texels; its texels are about as fine as a 1080p viewport's pixels,
		// and its mip levels with it take 85 MB) and how many of its texels are baked a frame
		constexpr uint32_t SKY_MAP_SIZE = 4096;
		constexpr size_t SKY_MAP_TEXELS_PER_FRAME = 4096 * 1024;

		// Mirrors SkyBakePushConstants in Shaders/SkyBake.frag
		struct SkyBakePushConstants
		{
			glm::vec4 level; // x = this level's size (texels), y = the angle across one of its texels
		};

		float SkyMapTexelAngle(const uint32_t size)
		{
			// Its texels share the sphere's 4 pi steradians (nearly evenly)
			return 2.0f * std::sqrt(std::numbers::pi_v<float>) / (float)size;
		}

		// ---- The Roche geometry -----------------------------------------------------------------
		// In the turning frame of a circular orbit, in its units: the separation is 1, G times the
		// pair's mass is 1 and so is the orbit's angular speed. The centre of mass is at the origin,
		// the compact object (with `share` of the mass) at x = share - 1 and the donor at x = share,
		// and the orbit turns from +x towards +y.

		// The potential of the gravity and the turning (Shaders/CompactObject.frag's RochePotential)
		double RochePotential(const glm::dvec2& p, const double share)
		{
			const double ra = glm::length(p - glm::dvec2(share - 1.0, 0.0));
			const double rd = glm::length(p - glm::dvec2(share, 0.0));
			return -share / std::max(ra, 1e-9) - (1.0 - share) / std::max(rd, 1e-9) - 0.5 * glm::dot(p, p);
		}

		glm::dvec2 RocheGradient(const glm::dvec2& p, const double share)
		{
			const glm::dvec2 a = p - glm::dvec2(share - 1.0, 0.0), d = p - glm::dvec2(share, 0.0);
			const double ra = std::max(glm::length(a), 1e-9), rd = std::max(glm::length(d), 1e-9);
			return share * a / (ra * ra * ra) + (1.0 - share) * d / (rd * rd * rd) - p;
		}

		// Where the potential's slope along the x axis is 0 between `low` and `high` (where it
		// rises at `low` and falls at `high`): a Lagrange point
		double FindLagrangePoint(double low, double high, const double share)
		{
			for (int i = 0; i < 80; i++)
			{
				const double middle = 0.5 * (low + high);
				(RocheGradient({ middle, 0.0 }, share).x > 0.0 ? low : high) = middle;
			}
			return 0.5 * (low + high);
		}

		// The gas's acceleration in the turning frame: the gravity and the turning, and the Coriolis
		// force, bending it along the orbit as it falls
		glm::dvec2 StreamAcceleration(const glm::dvec2& p, const glm::dvec2& v, const double share)
		{
			return -RocheGradient(p, share) + 2.0 * glm::dvec2(v.y, -v.x);
		}

		// ---- The orbits ---------------------------------------------------------------------------

		// G times a solar mass, in Schwarzschild radii (of an object of `mass`) and the time light
		// takes to cross one: G M = 1/2 for the object itself
		double GravityPerSolarMass(const float mass)
		{
			return 0.5 / std::max((double)mass, 1e-3);
		}

		// A companion's position from the centre of mass of what it orbits, at `orbitTime`
		glm::dvec3 KeplerOffset(const CompanionStar& star, const double innerMass, const double objectMass, const double orbitTime, const bool donor)
		{
			const double a = std::max((double)star.separation, 1e-3);
			const double e = donor ? 0.0 : std::clamp((double)star.eccentricity, 0.0, 0.95);
			const double gm = GravityPerSolarMass((float)objectMass) * (innerMass + star.mass);
			const double meanMotion = std::sqrt(gm / (a * a * a));
			const double meanAnomaly = std::fmod(meanMotion * orbitTime + star.phase, TAU);
			double E = e < 0.8 ? meanAnomaly : std::numbers::pi;
			for (int i = 0; i < 10; i++)
				E -= (E - e * std::sin(E) - meanAnomaly) / (1.0 - e * std::cos(E));
			// In its plane, turning from +x towards +z (as the disc does), then tilted about x and
			// turned about y
			const double x = a * (std::cos(E) - e);
			const double z = a * std::sqrt(1.0 - e * e) * std::sin(E);
			const double inclination = donor ? 0.0 : glm::radians((double)star.inclination);
			const glm::dvec3 tilted(x, -z * std::sin(inclination), z * std::cos(inclination));
			const double w = glm::radians((double)star.periapsis);
			return { tilted.x * std::cos(w) - tilted.z * std::sin(w), tilted.y, tilted.x * std::sin(w) + tilted.z * std::cos(w) };
		}

		size_t CompanionCount(const CompactObjectParameters& p)
		{
			return p.showCompanions ? std::min(p.companions.size(), MAX_COMPANION_STARS) : 0;
		}

		// A companion's mass over the compact object's
		double MassRatio(const CompanionStar& star, const CompactObjectParameters& p)
		{
			return std::max((double)star.mass, 1e-3) / std::max((double)p.mass, 1e-3);
		}
	}

	std::vector<glm::vec3> GetCompanionPositions(const CompactObjectParameters& p, const double orbitTime)
	{
		// Each companion orbits the centre of mass of everything inside its orbit: placing it moves
		// that centre the other way, so all of them move about the whole system's centre of mass
		const size_t count = CompanionCount(p);
		std::vector<glm::dvec3> positions(count + 1, glm::dvec3(0.0)); // The object first
		double innerMass = std::max((double)p.mass, 1e-3);
		for (size_t i = 0; i < count; i++)
		{
			const CompanionStar& star = p.companions[i];
			const double mass = std::max((double)star.mass, 1e-3);
			glm::dvec3 centre(0.0);
			centre += positions[0] * (double)p.mass;
			for (size_t j = 0; j < i; j++)
				centre += positions[j + 1] * (double)std::max(p.companions[j].mass, 1e-3f);
			centre /= innerMass;
			const glm::dvec3 offset = KeplerOffset(star, innerMass, p.mass, orbitTime, i == 0 && star.fillsRocheLobe);
			const double total = innerMass + mass;
			for (size_t j = 0; j <= i; j++)
				positions[j] -= offset * (mass / total);
			positions[i + 1] = centre + offset * (innerMass / total);
			innerMass = total;
		}
		std::vector<glm::vec3> result;
		for (size_t i = 0; i < count; i++)
			result.push_back(glm::vec3(positions[i + 1] - positions[0]));
		return result;
	}

	float GetCompanionExtent(const CompactObjectParameters& p)
	{
		// (The object moves about the inner centres of mass as well, by less than their orbits)
		float reach = 0.0f, extent = 0.0f;
		for (size_t i = 0; i < CompanionCount(p); i++)
		{
			const CompanionStar& star = p.companions[i];
			const bool donor = i == 0 && star.fillsRocheLobe;
			reach += star.separation * (1.0f + (donor ? 0.0f : std::clamp(star.eccentricity, 0.0f, 0.95f)));
			// A donor reaches no further from its centre than towards L1 (a separation at most)
			extent = std::max(extent, reach + (donor ? star.separation : star.radius));
		}
		return extent;
	}

	SkyMap::SkyMap()
	{
		// 8 bits a channel, so the map has mip levels on every backend
		texture = DH::Texture2D::Create({ SKY_MAP_SIZE, SKY_MAP_SIZE }, nullptr, DH::Format::RGBA8, DH::TextureUsage::SampledRenderTarget);
		DH::SamplerDesc samplerDesc;
		samplerDesc.mipmapMode = DH::MipmapMode::Linear;
		sampler = DH::Sampler::Create(samplerDesc);

		// Each level is baked from the sky itself, in strips of rows
		for (uint32_t level = 0; level < texture->GetMipLevelCount(); level++)
		{
			DH::FramebufferSpecification spec;
			spec.attachments = { DH::FramebufferAttachment(texture, level) };
			levels.push_back(DH::Framebuffer::Create(spec));

			const uint32_t size = std::max(SKY_MAP_SIZE >> level, 1u);
			const uint32_t rowsPerStrip = (uint32_t)std::max<size_t>(SKY_MAP_TEXELS_PER_FRAME / size, 1);
			for (uint32_t row = 0; row < size; row += rowsPerStrip)
				work.push_back({ level, row, std::min(rowsPerStrip, size - row) });
		}

		DH::GraphicsPipelineDesc bakeDesc;
		bakeDesc.vertexShader = Shaders::Create("GalaxyGlow.vert"); // A full screen triangle
		bakeDesc.fragmentShader = Shaders::Create("SkyBake.frag");
		bakeDesc.depth = { false, false, DH::CompareOp::Always };
		bakeDesc.blend = DH::BlendPreset::None;
		bakeDesc.targetLayout = levels[0]->GetLayout();
		bakeDesc.pushConstantSize = sizeof(SkyBakePushConstants);
		bakePipeline = DH::GraphicsPipeline::Create(bakeDesc);
	}

	SkyMap::~SkyMap() = default;

	sRef<SkyMap> SkyMap::Get()
	{
		static std::weak_ptr<SkyMap> shared;
		sRef<SkyMap> map = shared.lock();
		if (map == nullptr)
		{
			map = std::make_shared<SkyMap>();
			shared = map;
		}
		return map;
	}

	void SkyMap::Bake(DH::CommandList& cmd)
	{
		size_t texels = 0;
		while (next < work.size() && texels < SKY_MAP_TEXELS_PER_FRAME)
		{
			const Strip& strip = work[next++];
			const uint32_t size = std::max(SKY_MAP_SIZE >> strip.level, 1u);
			texels += (size_t)size * strip.rows;

			// The rest of the level is kept (it is baked by the other strips)
			DH::RenderPassDesc pass;
			pass.target = levels[strip.level].get();
			pass.colourLoadOp = strip.firstRow == 0 ? DH::LoadOp::DontCare : DH::LoadOp::Load;
			pass.depthLoadOp = DH::LoadOp::DontCare;
			cmd.BeginRenderPass(pass);
			cmd.SetScissor(glm::ivec4(0, (int)strip.firstRow, (int)size, (int)strip.rows));
			cmd.BindPipeline(*bakePipeline);
			cmd.PushConstants(SkyBakePushConstants{ glm::vec4((float)size, SkyMapTexelAngle(size), 0.0f, 0.0f) });
			cmd.Draw(3);
			cmd.EndRenderPass();
		}
	}

	float SkyMap::GetTexelAngle() const
	{
		return SkyMapTexelAngle(SKY_MAP_SIZE);
	}

	uint32_t SkyMap::GetLevelCount() const
	{
		return (uint32_t)levels.size();
	}

	CompactObjectParameters GetBlackHolePreset()
	{
		CompactObjectParameters p;
		// A thick disc, white and bright across its width, in a wide, cool glow. Its beaming is
		// softened so its receding side still glows (as Interstellar's, which had none).
		p.discModel = DiscModel::Volumetric;
		p.discFalloff = 1.5f;
		p.discSaturation = 0.6f;
		p.discTemperature = 6500.0f;
		p.dopplerBeaming = 0.45f;
		p.showJets = false;
		p.bloom = 1.0f;
		p.bloomSpread = 0.7f;
		p.bloomTint = glm::vec3(0.85f, 0.92f, 1.0f);
		return p;
	}

	CompactObjectParameters GetPulsarPreset()
	{
		CompactObjectParameters p;
		p.type = CompactObjectType::NeutronStar;
		// The disc is held off by the star's magnetic field, and is cooler and fainter so the star
		// and its beams stand out
		p.discInnerRadius = 9.0f;
		p.discOuterRadius = 28.0f;
		p.discTemperature = 6000.0f;
		p.discBrightness = 1.2f;
		p.discOpacity = 0.7f;
		p.timeScale = 20.0f;
		p.showJets = false;
		p.starBrightness = 4.0f;
		p.beamBrightness = 1.5f;
		// The disc's gas, lifted along the field lines onto the poles (only with a disc)
		p.showCurtains = true;
		return p;
	}

	namespace
	{
		// A disc fed by a companion, broad and bright out to its edge (where the stream strikes it),
		// as a thin sheet (the system's scale is too large for a thick disc's fine steps)
		void FeedDisc(CompactObjectParameters& p, const float outerRadius)
		{
			p.discModel = DiscModel::ThinSheet;
			p.discOuterRadius = outerRadius;
			p.discFalloff = 1.3f;
			p.discOpacity = 0.9f;
			// A thick, fibrous stream, cool and red where it leaves the donor, hotter as it falls,
			// to a white hot spot; colours as vivid as artists' impressions'; and a gentler bloom, so
			// the donor's surface and the stream's fibres show (a strong bloom washes them out)
			p.streamBrightness = 1.6f;
			p.streamWidth = 2.0f;
			p.streamTemperature = 4500.0f;
			p.streamOpacity = 0.5f;
			p.bloom = 0.25f;
			p.bloomSpread = 0.1f;
			p.discSaturation = 2.5f;
			p.companionSaturation = 5.0f;
			// The feeding's details: the tide's spiral arms, the rim the stream strikes and splashes
			// over, the shadow the rim casts on the donor, and the glow where the gas reaches the object
			p.showDiscSpirals = true;
			p.showDiscRim = true;
			p.showStreamShock = true;
			p.showStreamOverflow = true;
			p.showStreamAcceleration = true;
			p.showDiscShadow = true;
			p.showNoseGlow = true;
			p.lensFlare = p.type == CompactObjectType::BlackHole ? 1.0f : 0.0f;
			// (A neutron star's field holds the disc off it: its gas reaches it on the curtains instead)
			p.showCorona = p.type == CompactObjectType::BlackHole;
		}

		CompanionStar Donor(const char* name, const float mass, const float temperature, const float separation, const float fill,
							const float irradiation)
		{
			CompanionStar star;
			star.name = name;
			star.mass = mass;
			star.temperature = temperature;
			star.separation = separation;
			star.fillsRocheLobe = true;
			star.rocheFill = fill;
			star.irradiation = irradiation;
			// (Its surface at full brightness, heated by the X-rays too, is past the tone map's
			// knee, and washes out to white: dimmed, it keeps its colour and its boiling cells)
			star.brightness = 0.3f;
			return star;
		}

		CompanionStar Star(const char* name, const float mass, const float radius, const float temperature, const float separation,
						   const float eccentricity, const float inclination, const float phase)
		{
			CompanionStar star;
			star.name = name;
			star.mass = mass;
			star.radius = radius;
			star.temperature = temperature;
			star.separation = separation;
			star.eccentricity = eccentricity;
			star.inclination = inclination;
			star.phase = phase;
			return star;
		}

		// The systems aren't to scale (see CompanionStar): the companions are as far out as they
		// can be while the compact object can still be seen beside them, with the disc filling
		// about 70% of the compact object's Roche lobe, as real discs do
		std::array<CompactSystemPreset, (size_t)CompactSystemType::Count> CreateSystemPresets()
		{
			std::array<CompactSystemPreset, (size_t)CompactSystemType::Count> presets;
			auto Set = [&](const CompactSystemType type, const char* name, const CompactObjectParameters& p, const float zoom, const float pitch)
			{
				presets[(size_t)type] = { name, p, zoom, pitch };
			};

			Set(CompactSystemType::BlackHole, "Black hole", GetBlackHolePreset(), 22.0f, 3.0f);

			// A black hole of 8 suns eating a K dwarf of 0.7 (a mass ratio of 0.09: the star's lobe is
			// small, and L1 near it), whose gas falls through L1 and winds round onto the disc's edge
			{
				CompactObjectParameters p = GetBlackHolePreset();
				p.mass = 8.0f;
				FeedDisc(p, 32.0f);
				p.discTemperature = 6500.0f;
				p.discBrightness = 1.6f;
				p.dopplerBeaming = 0.7f;
				p.companions = { Donor("Donor star (K dwarf)", 0.7f, 4500.0f, 80.0f, 1.0f, 0.05f) };
				Set(CompactSystemType::BlackHoleLowMassBinary, "Black hole feeding on a companion star (low-mass X-ray binary)", p, 200.0f, 14.0f);
			}

			// Cygnus X-1: a black hole of 21 suns and a blue supergiant of 41 (HDE 226868, 31,000 K),
			// so heavy that its lobe is the larger and the black hole's disc is small. It nearly fills
			// its lobe, and the black hole feeds on its wind, focused towards it, and launches jets.
			{
				CompactObjectParameters p = GetBlackHolePreset();
				p.mass = 21.0f;
				FeedDisc(p, 20.0f);
				p.discTemperature = 11000.0f;
				p.discSaturation = 0.8f;
				p.discBrightness = 2.0f;
				p.dopplerBeaming = 0.7f;
				p.showJets = true;
				p.jetBrightness = 0.5f;
				p.jetLength = 40.0f;
				p.companionSaturation = 1.8f;
				CompanionStar donor = Donor("HDE 226868 (O9.7 Iab supergiant)", 41.0f, 31000.0f, 100.0f, 0.97f, 0.1f);
				donor.brightness = 0.35f;
				p.companions = { donor };
				p.streamBrightness = 1.0f;
				p.streamWidth = 2.5f;
				p.streamTemperature = 20000.0f;
				p.showWind = true;
				Set(CompactSystemType::BlackHoleHighMassBinary, "Black hole feeding on a blue supergiant (Cygnus X-1)", p, 320.0f, 10.0f);
			}

			// V404 Cygni: a black hole of 9 suns feeding on a K subgiant (6.5 days round), and a
			// third star (an F star of 1.2 suns) orbiting the pair 3,500 AU out, every 70,000 years
			{
				CompactObjectParameters p = GetBlackHolePreset();
				p.mass = 9.0f;
				FeedDisc(p, 30.0f);
				p.discTemperature = 7500.0f;
				p.discBrightness = 2.0f;
				p.dopplerBeaming = 0.7f;
				p.companions = { Donor("V404 Cygni B (K0 IV subgiant)", 0.7f, 4300.0f, 75.0f, 1.0f, 0.05f),
								 Star("Third star (F star)", 1.2f, 9.0f, 6300.0f, 380.0f, 0.2f, 25.0f, 2.0f) };
				// (Its orbit takes hundreds of the inner one's: it is sped up to be seen moving)
				Set(CompactSystemType::BlackHoleTriple, "Black hole in a triple (V404 Cygni)", p, 600.0f, 18.0f);
			}

			// A star like the Sun torn apart by a black hole of a hundred thousand suns or so: its debris
			// streams out, falls back, strikes itself and settles into a disc that flares and fades
			{
				CompactObjectParameters p = GetBlackHolePreset();
				p.mass = 1.0e5f;
				p.tidalDisruption = true;
				p.discModel = DiscModel::ThinSheet;
				p.discOuterRadius = 27.0f;
				p.discFalloff = 1.4f;
				p.discOpacity = 0.9f;
				p.discTemperature = 6200.0f;
				p.discBrightness = 2.2f;
				p.discSaturation = 2.2f;
				p.discTurbulence = 0.7f;
				p.dopplerBeaming = 0.6f;
				p.showJets = true;
				p.jetBrightness = 0.7f;
				p.jetLength = 45.0f;
				p.showCorona = true;
				p.lensFlare = 1.4f;
				p.streamBrightness = 1.5f;
				p.streamTemperature = 5200.0f;
				p.streamOpacity = 0.75f;
				p.companionSaturation = 3.0f;
				p.bloom = 0.35f;
				p.bloomSpread = 0.2f;
				Set(CompactSystemType::BlackHoleTidalDisruption, "Black hole tearing a star apart (tidal disruption)", p, 140.0f, 32.0f);
			}

			Set(CompactSystemType::XrayPulsar, "X-ray pulsar (feeding from a disc)", GetPulsarPreset(), 45.0f, 12.0f);

			// A rotation powered pulsar: no disc, its beams and magnetosphere lit by its spin
			{
				CompactObjectParameters p = GetPulsarPreset();
				p.showDisc = false;
				p.beamBrightness = 2.0f;
				p.magnetosphere = 1.3f;
				p.spinPeriod = 1.0f;
				Set(CompactSystemType::RadioPulsar, "Radio pulsar (alone)", p, 30.0f, 12.0f);
			}

			// Slow, with a field a thousand times a pulsar's: a dense, bright magnetosphere and large,
			// hot polar caps
			{
				CompactObjectParameters p = GetPulsarPreset();
				p.showDisc = false;
				p.spinPeriod = 7.0f;
				p.magneticTilt = 25.0f;
				p.magnetosphere = 2.5f;
				p.hotSpotSize = 22.0f;
				p.hotSpotBrightness = 8.0f;
				p.beamBrightness = 0.6f;
				p.starTemperature = 60000.0f;
				Set(CompactSystemType::Magnetar, "Magnetar", p, 30.0f, 12.0f);
			}

			// Seen only by its heat (as the Magnificent Seven are): no beams or disc
			{
				CompactObjectParameters p = GetPulsarPreset();
				p.showDisc = false;
				p.beamBrightness = 0.0f;
				p.magnetosphere = 0.3f;
				p.hotSpotBrightness = 2.0f;
				p.starBrightness = 5.0f;
				p.spinPeriod = 8.0f;
				Set(CompactSystemType::IsolatedNeutronStar, "Isolated neutron star", p, 25.0f, 12.0f);
			}

			// Scorpius X-1 and its kind: a neutron star of 1.4 suns eating an M dwarf of 0.42 (19
			// hours round), heated by the X-rays from the disc and the star
			{
				CompactObjectParameters p = GetPulsarPreset();
				p.mass = 1.4f;
				FeedDisc(p, 26.0f);
				p.discTemperature = 7500.0f;
				p.discBrightness = 1.5f;
				p.beamBrightness = 0.8f;
				p.companions = { Donor("Donor star (M dwarf)", 0.42f, 3800.0f, 85.0f, 1.0f, 0.08f) };
				Set(CompactSystemType::NeutronStarLowMassBinary, "Neutron star feeding on a companion star (low-mass X-ray binary)", p, 200.0f, 14.0f);
			}

			// Centaurus X-3: an X-ray pulsar of 1.2 suns (spinning every 4.8 s) and an O giant of 20,
			// so much heavier that the neutron star's lobe and disc are small beside it. Gas reaches it
			// through L1 and on the giant's wind.
			{
				CompactObjectParameters p = GetPulsarPreset();
				p.mass = 1.2f;
				FeedDisc(p, 18.0f);
				p.discTemperature = 8000.0f;
				p.discBrightness = 1.5f;
				p.spinPeriod = 4.8f;
				p.discSaturation = 1.0f;
				p.companionSaturation = 1.0f;
				CompanionStar donor = Donor("V779 Centauri (O6.5 II giant)", 20.0f, 36000.0f, 140.0f, 0.95f, 0.1f);
				donor.brightness = 0.6f;
				p.companions = { donor };
				p.streamBrightness = 1.0f;
				p.streamWidth = 2.0f;
				p.streamTemperature = 20000.0f;
				p.showWind = true;
				Set(CompactSystemType::NeutronStarHighMassBinary, "Neutron star feeding on a blue giant (Centaurus X-3)", p, 380.0f, 10.0f);
			}

			// A millisecond pulsar, spun up long ago by the gas of its companion, which is now the
			// white dwarf left of it (no longer feeding it: no disc). Its spin is slowed to be seen.
			{
				CompactObjectParameters p = GetPulsarPreset();
				p.mass = 1.4f;
				p.showDisc = false;
				p.spinPeriod = 0.6f;
				p.beamBrightness = 2.0f;
				CompanionStar dwarf = Star("White dwarf", 0.2f, 5.0f, 9000.0f, 120.0f, 0.0f, 15.0f, 1.0f);
				dwarf.brightness = 1.5f;
				p.companions = { dwarf };
				Set(CompactSystemType::BinaryPulsar, "Binary millisecond pulsar (with a white dwarf)", p, 260.0f, 14.0f);
			}

			// PSR J0337+1715: a millisecond pulsar (2.7 ms) with a white dwarf of 0.2 suns 1.6 days
			// round it, and both orbited by another of 0.41 every 327 days, in nearly the same plane
			{
				CompactObjectParameters p = GetPulsarPreset();
				p.mass = 1.44f;
				p.showDisc = false;
				p.spinPeriod = 0.6f;
				p.beamBrightness = 2.0f;
				CompanionStar inner = Star("Inner white dwarf", 0.2f, 5.0f, 15800.0f, 80.0f, 0.0007f, 1.0f, 0.5f);
				CompanionStar outer = Star("Outer white dwarf", 0.41f, 4.0f, 9000.0f, 400.0f, 0.035f, 2.0f, 3.5f);
				inner.brightness = outer.brightness = 1.5f;
				p.companions = { inner, outer };
				Set(CompactSystemType::TriplePulsar, "Pulsar in a triple (PSR J0337+1715)", p, 650.0f, 20.0f);
			}
			return presets;
		}
	}

	const CompactSystemPreset& GetCompactSystemPreset(const CompactSystemType type)
	{
		static const std::array<CompactSystemPreset, (size_t)CompactSystemType::Count> presets = CreateSystemPresets();
		return presets[std::min((size_t)type, presets.size() - 1)];
	}

	CompactObjectRenderer::CompactObjectRenderer(const SceneContext& contextIn, const CompactObjectParameters& parametersIn) :
		parameters(parametersIn),
		context(contextIn),
		compositor(contextIn),
		accumulator(contextIn),
		skyMap(SkyMap::Get())
	{
		const CompactObjectUniforms uniforms{};
		uniformBuffer = DH::Buffer::Create({ sizeof(CompactObjectUniforms), DH::BufferUsage::Uniform, DH::BufferMemory::Dynamic }, &uniforms);

		// Set 1 of the trace: the object's parameters and the sky map
		objectLayout = DH::BindGroupLayout::Create({
			{ 0, DH::ShaderResourceType::UniformBuffer, DH::ShaderStage::AllGraphics },
			{ 1, DH::ShaderResourceType::CombinedTextureSampler, DH::ShaderStage::Fragment } });
		objectGroup = DH::BindGroup::Create(objectLayout, {
			DH::BindGroupEntry::UniformBuffer(0, uniformBuffer),
			DH::BindGroupEntry::TextureSampler(1, skyMap->texture, skyMap->sampler) });

		// The trace: written over the whole scene target
		DH::GraphicsPipelineDesc traceDesc;
		traceDesc.vertexShader = Shaders::Create("GalaxyGlow.vert"); // A full screen triangle with each pixel's NDC
		traceDesc.fragmentShader = Shaders::Create("CompactObject.frag");
		traceDesc.depth = { false, false, DH::CompareOp::Always };
		traceDesc.blend = DH::BlendPreset::None;
		traceDesc.targetLayout = BloomCompositor::GetSceneLayout();
		traceDesc.bindGroupLayouts = { context.frameLayout, objectLayout };
		tracePipeline = DH::GraphicsPipeline::Create(traceDesc);
	}

	CompactObjectRenderer::~CompactObjectRenderer() = default;

	void CompactObjectRenderer::Update(const double deltaTime)
	{
		time = std::fmod(time + deltaTime * (double)parameters.timeScale, TIME_WRAP);
		spinAngle = std::fmod(spinAngle + TAU * deltaTime / std::max((double)parameters.spinPeriod, 1e-3), TAU);
		// (Kept within a long time, so the orbits' angles stay precise)
		orbitTime = std::fmod(orbitTime + deltaTime * (double)parameters.orbitTimeScale, 1e12);
		if (parameters.tidalDisruption && !holdTidal)
			tidalSeconds = std::fmod(tidalSeconds + deltaTime, TIDAL_STORY_LENGTH);
	}

	std::vector<glm::vec3> CompactObjectRenderer::GetCompanionPositions() const
	{
		return SV::GetCompanionPositions(parameters, orbitTime);
	}

	void CompactObjectRenderer::UpdateRocheGeometry()
	{
		const CompactObjectParameters& p = parameters;
		const CompanionStar& donor = p.companions[0];
		const float discRadius = p.showDisc ? p.discOuterRadius : 0.0f;
		if (roche.donorMass == donor.mass && roche.accretorMass == p.mass && roche.fill == donor.rocheFill &&
			roche.separation == donor.separation && roche.discRadius == discRadius)
			return;
		roche.donorMass = donor.mass;
		roche.accretorMass = p.mass;
		roche.fill = donor.rocheFill;
		roche.separation = donor.separation;
		roche.discRadius = discRadius;

		// See RochePotential: the object at x = share - 1, the donor at x = share
		const double share = 1.0 / (1.0 + MassRatio(donor, p));
		const double accretor = share - 1.0;
		const double l1 = FindLagrangePoint(accretor + 1e-6, share - 1e-6, share);
		// Past the donor, the outer Lagrange point (L2) bounds its lobe at the back
		const double l2 = FindLagrangePoint(share + 1e-6, share + 2.0, share);
		const double nose = share - std::clamp((double)donor.rocheFill, 0.3, 1.0) * (share - l1);
		const double surface = RochePotential({ nose, 0.0 }, share);
		// Its back, where the potential rises through the surface's on the way to L2
		double low = share + 1e-6, high = l2;
		for (int i = 0; i < 80; i++)
		{
			const double middle = 0.5 * (low + high);
			(RochePotential({ middle, 0.0 }, share) < surface ? low : high) = middle;
		}
		const double back = 0.5 * (low + high);
		roche.accretorShare = (float)share;
		roche.l1 = (float)l1;
		roche.surfacePotential = (float)surface;
		roche.backRadius = (float)(back - share);
		roche.referenceGravity = (float)glm::length(RocheGradient({ back, 0.0 }, share));

		// The stream: gas let go just inside L1, drifting towards the object at about its sound
		// speed, falls on a path bent along the orbit by the Coriolis force, until it reaches the
		// disc's edge (or, with no disc, the closest it comes to the object). RK4, then resampled
		// evenly along its length.
		const double edge = std::max(0.9 * discRadius / std::max((double)donor.separation, 1e-3), 0.0);
		std::vector<glm::dvec2> path;
		glm::dvec2 x(l1 - 1e-3, 0.0), v(-0.02, 0.0);
		path.push_back(x);
		const double dt = 2e-4;
		double previous = 1e9;
		for (int i = 0; i < 40000; i++)
		{
			auto A = [&](const glm::dvec2& q, const glm::dvec2& u) { return StreamAcceleration(q, u, share); };
			const glm::dvec2 k1v = A(x, v), k1x = v;
			const glm::dvec2 k2v = A(x + 0.5 * dt * k1x, v + 0.5 * dt * k1v), k2x = v + 0.5 * dt * k1v;
			const glm::dvec2 k3v = A(x + 0.5 * dt * k2x, v + 0.5 * dt * k2v), k3x = v + 0.5 * dt * k2v;
			const glm::dvec2 k4v = A(x + dt * k3x, v + dt * k3v), k4x = v + dt * k3v;
			x += dt / 6.0 * (k1x + 2.0 * k2x + 2.0 * k3x + k4x);
			v += dt / 6.0 * (k1v + 2.0 * k2v + 2.0 * k3v + k4v);
			const double r = glm::length(x - glm::dvec2(accretor, 0.0));
			if (i % 10 == 0)
				path.push_back(x);
			if (r < edge || r > previous + 1e-9 || r < 1e-3)
				break;
			previous = r;
		}
		path.push_back(x);
		std::vector<double> lengths(path.size(), 0.0);
		for (size_t i = 1; i < path.size(); i++)
			lengths[i] = lengths[i - 1] + glm::length(path[i] - path[i - 1]);
		size_t j = 0;
		for (size_t i = 0; i < DONOR_STREAM_POINTS; i++)
		{
			const double along = lengths.back() * (double)i / (double)(DONOR_STREAM_POINTS - 1);
			while (j + 2 < path.size() && lengths[j + 1] < along)
				j++;
			const double span = std::max(lengths[j + 1] - lengths[j], 1e-12);
			const glm::dvec2 q = glm::mix(path[j], path[j + 1], std::clamp((along - lengths[j]) / span, 0.0, 1.0));
			roche.stream[i] = glm::vec2(q - glm::dvec2(accretor, 0.0));
		}
	}

	void CompactObjectRenderer::Render(DH::CommandList& cmd, DH::Framebuffer& target, const CompactObjectView& view)
	{
		skyMap->Bake(cmd);
		DH::Framebuffer& scene = compositor.GetSceneTarget(target.GetWidth(), target.GetHeight(), RayMarchScale(parameters.renderScale));

		CompactObjectParameters p = parameters;
		TidalState tidal;
		if (p.tidalDisruption)
		{
			// The disc, its glow and its jets grow as the star's gas falls back, and fade as it runs out
			tidal = GetTidalState(p.tidal, tidalSeconds);
			p.companions.clear();
			p.showDisc = tidal.disc > 0.01f;
			p.discOuterRadius = glm::mix(p.discInnerRadius + 2.0f, p.discOuterRadius, tidal.disc);
			p.discOpacity *= glm::smoothstep(0.0f, 0.5f, tidal.disc);
			p.discBrightness *= tidal.fade * (0.25f * tidal.disc + 1.1f * tidal.flare);
			p.discTemperature *= 0.75f + 0.45f * tidal.flare;
			p.jetBrightness *= tidal.fade * tidal.flare;
			p.coronaBrightness *= tidal.fade * tidal.flare;
			p.lensFlare *= tidal.flare;
			p.streamBrightness *= tidal.fade * tidal.streamDensity;
		}
		const bool isStar = p.type == CompactObjectType::NeutronStar;
		const float pixelAngle = view.pixelAngle * (float)target.GetHeight() / (float)scene.GetHeight();
		const float jetReach = p.showJets ? 2.0f * p.jetLength : 0.0f;
		const float beamReach = isStar ? 2.0f * p.beamLength : 0.0f;
		// The magnetic axis, tilted from the spin axis (y) and turning about it with the star
		const float tilt = glm::radians(p.magneticTilt);
		const glm::vec3 magneticAxis(std::sin(tilt) * (float)std::cos(spinAngle), std::cos(tilt), std::sin(tilt) * (float)std::sin(spinAngle));
		// With it, the star's own frame: a direction across the magnetic axis, turning with the star
		const glm::vec3 acrossAxis(std::cos(tilt) * (float)std::cos(spinAngle), -std::sin(tilt), std::cos(tilt) * (float)std::sin(spinAngle));

		CompactObjectUniforms uniforms{
			glm::vec4(view.centre, (float)time),
			glm::vec4(p.discInnerRadius, p.showDisc ? std::max(p.discOuterRadius, p.discInnerRadius) : 0.0f, p.discOpacity, p.discBrightness),
			glm::vec4(p.dopplerBeaming, p.gravitationalRedshift, p.discTemperature, p.discTurbulence),
			glm::vec4(p.showJets ? p.jetBrightness : 0.0f, p.jetSpeed, std::tan(glm::radians(p.jetOpeningAngle)), p.jetLength),
			glm::vec4(p.starFieldBrightness, p.skyBrightness, pixelAngle,
					  ESCAPE_MARGIN * std::max({ MIN_ESCAPE_RADIUS, p.discOuterRadius, jetReach, beamReach })),
			glm::vec4(isStar ? std::max(p.starRadius, 1.05f) : 0.0f, p.starBrightness, p.starTemperature, std::cos(glm::radians(p.hotSpotSize))),
			glm::vec4(magneticAxis, p.hotSpotBrightness),
			glm::vec4(isStar ? p.beamBrightness : 0.0f, glm::radians(std::max(p.beamWidth, 0.1f)), p.beamLength, isStar ? p.magnetosphere : 0.0f),
			glm::vec4(acrossAxis, p.surfaceDetail),
			glm::vec4(p.glareBrightness, std::max(p.glareSize, 0.05f), 0.0f, 0.0f),
			glm::vec4(skyMap->IsReady() ? skyMap->GetTexelAngle() : 0.0f, (float)skyMap->GetLevelCount() - 1.0f, 0.0f, 0.0f),
			glm::vec4(p.discModel == DiscModel::Volumetric ? std::max(p.discThickness, 0.005f) : 0.0f, p.discFalloff, p.discSaturation,
					  std::max(p.companionSaturation, 0.0f)),
			{}, {}, glm::vec4(0.0f), glm::vec4(0.0f), {}, glm::vec4(0.0f), glm::vec4(0.0f), glm::vec4(0.0f),
			glm::vec4(0.0f), glm::vec4(0.0f), glm::vec4(0.0f), glm::vec4(0.0f), glm::vec4(0.0f),
			{}, {}, glm::vec4(0.0f), glm::vec4(1.0f, 0.0f, 0.0f, 1.0f),
			view.frame != nullptr ? accumulator.Begin(*view.frame, view.centre, Reprojection::Still) : glm::vec4(0.0f),
			BlackbodyTable()
		};

		// The companions, where they are now, and the donor's lobe and stream turning with its orbit
		const std::vector<glm::vec3> positions = GetCompanionPositions();
		for (size_t i = 0; i < positions.size(); i++)
		{
			const CompanionStar& star = p.companions[i];
			const bool donor = i == 0 && star.fillsRocheLobe;
			float radius = std::max(star.radius, 0.05f);
			if (donor)
			{
				UpdateRocheGeometry();
				// Its lobe reaches furthest towards L1
				radius = 1.02f * std::max(roche.accretorShare - roche.l1, roche.backRadius) * star.separation;
			}
			uniforms.companion[i] = glm::vec4(positions[i], radius);
			uniforms.companionLook[i] = glm::vec4(star.temperature, star.brightness, donor ? 1.0f : 0.0f, star.irradiation);
		}
		if (!positions.empty() && p.companions[0].fillsRocheLobe)
		{
			const float separation = glm::length(positions[0]);
			const glm::vec3 towards = positions[0] / std::max(separation, 1e-6f);
			// Along the orbit (the disc's turning, anticlockwise seen from +y)
			const glm::vec3 along(-towards.z, 0.0f, towards.x);
			uniforms.roche = glm::vec4(roche.accretorShare, roche.l1, roche.surfacePotential, roche.referenceGravity);
			uniforms.rocheFrame = glm::vec4(towards, separation);
			if (p.streamBrightness > 0.0f)
			{
				glm::vec3 low(1e9f), high(-1e9f);
				float length = 0.0f, widest = 0.0f;
				for (size_t i = 0; i < DONOR_STREAM_POINTS; i++)
				{
					const glm::vec2 q = roche.stream[i] * separation;
					const float along01 = (float)i / (float)(DONOR_STREAM_POINTS - 1);
					// Funnelling from the donor's nose into a narrow neck just past L1, then
					// spreading as it falls
					const float funnel = STREAM_FUNNEL * std::exp(-along01 / STREAM_FUNNEL_LENGTH);
					const float width = std::max(p.streamWidth, 0.05f) * (1.0f + 1.5f * along01 + funnel);
					uniforms.stream[i] = glm::vec4(towards * q.x + along * q.y, width);
					low = glm::min(low, glm::vec3(uniforms.stream[i]) - width);
					high = glm::max(high, glm::vec3(uniforms.stream[i]) + width);
					widest = std::max(widest, width);
					if (i > 0)
						length += glm::distance(glm::vec3(uniforms.stream[i]), glm::vec3(uniforms.stream[i - 1]));
				}
				// (Out to where its glow fades: STREAM_REACH widths in the shader, and its hot spot's
				// HOT_SPOT_SIZE times further)
				const float reach = 2.5f * 2.0f * widest;
				uniforms.streamLook = glm::vec4(p.streamBrightness, p.streamTemperature, std::clamp(p.streamOpacity, 0.0f, 0.99f),
												 0.5f * glm::length(high - low) + reach);
				uniforms.streamBounds = glm::vec4(0.5f * (low + high), length);
				const glm::vec3 end(uniforms.stream[DONOR_STREAM_POINTS - 1]);
				if (p.showDisc)
					uniforms.impact = glm::vec4(std::atan2(end.z, end.x), glm::length(glm::vec2(end.x, end.z)), 1.0f, 0.0f);
			}
		}
		for (size_t i = 0; i < DONOR_STREAM_POINTS; i++)
			uniforms.streamGas[i] = glm::vec4(1.0f, 1.0f, 0.0f, 0.0f);
		uniforms.streamKind = glm::vec4((float)DONOR_STREAM_POINTS, 0.0f, 0.0f, 0.0f);
		if (p.tidalDisruption)
		{
			if (tidal.starRadius > 0.0f)
			{
				uniforms.companion[0] = glm::vec4(tidal.star, tidal.starRadius * tidal.starStretch);
				uniforms.companionLook[0] = glm::vec4(p.tidal.starTemperature, 0.45f * tidal.fade, 0.0f, 0.0f);
				uniforms.starStretch = glm::vec4(tidal.starAxis, tidal.starStretch);
			}
			if (tidal.streamDensity > 0.0f)
			{
				uniforms.stream = tidal.stream;
				uniforms.streamGas = tidal.gas;
				uniforms.streamKind = glm::vec4((float)STREAM_POINTS, 1.0f, (float)tidal.returned, 0.0f);
				float reach = 0.0f;
				for (const glm::vec4& point : tidal.stream)
					reach = std::max(reach, glm::length(glm::vec3(point)) + 3.0f * point.w);
				uniforms.streamLook = glm::vec4(p.streamBrightness, p.streamTemperature, std::clamp(p.streamOpacity, 0.0f, 0.99f), reach);
				uniforms.streamBounds = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
				uniforms.sky.w = std::max(uniforms.sky.w, ESCAPE_MARGIN * reach);
			}
		}
		// Spheres around the stream's sections (each to its next section's first point), so that most of
		// it can be passed over
		const size_t streamCount = (size_t)uniforms.streamKind.x;
		for (size_t section = 0; section * STREAM_SECTION < streamCount; section++)
		{
			const size_t first = section * STREAM_SECTION, last = std::min(first + STREAM_SECTION, streamCount - 1);
			glm::vec3 low(1e9f), high(-1e9f);
			for (size_t i = first; i <= last; i++)
			{
				low = glm::min(low, glm::vec3(uniforms.stream[i]));
				high = glm::max(high, glm::vec3(uniforms.stream[i]));
			}
			uniforms.streamSections[section] = glm::vec4(0.5f * (low + high), 0.5f * glm::length(high - low));
		}
		// The feeding's details, each 0 where it is switched off or can't be seen
		{
			const bool disc = p.showDisc;
			const bool donor = !positions.empty() && p.companions[0].fillsRocheLobe;
			const bool thin = p.discModel == DiscModel::ThinSheet;
			const bool struck = uniforms.impact.z > 0.0f;
			const float rimHeight = disc && thin && p.showDiscRim ? std::max(p.discRimHeight, 0.0f) : 0.0f;
			const float rimRadius = struck ? uniforms.impact.y : 0.92f * std::max(p.discOuterRadius, p.discInnerRadius);
			uniforms.discDepth = glm::vec4(disc && donor && p.showDiscSpirals ? p.discSpirals : 0.0f, p.discSpiralWinding, rimHeight, rimRadius);
			uniforms.streamImpact = glm::vec4(disc && thin && struck && p.showStreamShock ? p.streamShock : 0.0f,
											  disc && struck && p.showStreamOverflow ? p.streamOverflow : 0.0f,
											  p.showStreamAcceleration ? std::max(p.streamAcceleration, 0.0f) : 0.0f,
											  disc ? std::max(p.lensFlare, 0.0f) : 0.0f);
			// The shadow is as tall as the rim, or (without one) as the disc's edge, which flares
			const float shadowHeight = rimHeight > 0.0f ? rimHeight : (thin ? 0.03f : 2.0f * p.discThickness);
			uniforms.donorLight = glm::vec4(disc && donor && p.showDiscShadow ? std::clamp(p.discShadow, 0.0f, 1.0f) : 0.0f, shadowHeight,
											donor && p.showNoseGlow ? p.noseGlow : 0.0f, 0.0f);
			uniforms.wind = glm::vec4(!positions.empty() && p.showWind ? p.windBrightness : 0.0f, std::max(p.windFocus, 0.0f), 2.5f, 0.0f);
			const bool curtains = isStar && disc && p.showCurtains && p.discInnerRadius > uniforms.star.x * 1.2f;
			uniforms.engine = glm::vec4(curtains ? p.curtainBrightness : 0.0f, p.discInnerRadius / std::max(uniforms.star.x, 1.0f),
										disc && p.showCorona ? p.coronaBrightness : 0.0f, std::max(p.coronaSize, 0.5f));
		}

		// The sky is seen past the companions
		const float companionReach = GetCompanionExtent(p);
		uniforms.sky.w = std::max(uniforms.sky.w, ESCAPE_MARGIN * companionReach);
		uniformBuffer->Update(&uniforms, sizeof(uniforms));

		DH::RenderPassDesc pass;
		pass.target = &scene;
		pass.clearColour = glm::vec4(0.0f);
		pass.depthLoadOp = DH::LoadOp::DontCare;
		cmd.BeginRenderPass(pass);
		cmd.BindPipeline(*tracePipeline);
		cmd.BindGroup(0, *context.frameGroup);
		cmd.BindGroup(1, *objectGroup);
		cmd.Draw(3);
		cmd.EndRenderPass();

		// The bloom's weight moves from its narrowest level to its widest as it spreads
		const float spread = std::clamp(p.bloomSpread, 0.0f, 1.0f);
		const BloomShape bloomShape{ glm::mix(glm::vec3(0.5f, 0.3f, 0.2f), glm::vec3(0.15f, 0.3f, 0.55f), spread), p.bloomTint };
		const sRef<DH::Framebuffer> resolved = view.frame != nullptr
												   ? accumulator.Resolve(cmd, compositor.GetScene(), target.GetWidth(), target.GetHeight(), 1.0f)
												   : nullptr;
		compositor.Composite(cmd, target, p.brightness, p.bloom, compositeMode, opacity, bloomShape, resolved);
	}
}
