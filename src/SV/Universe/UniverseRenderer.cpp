#include "UniverseRenderer.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/transform.hpp>

#include "Dahlia/Graphics/BindGroup.h"
#include "Dahlia/Graphics/Buffer.h"
#include "Dahlia/Graphics/CommandList.h"
#include "Dahlia/Graphics/Framebuffer.h"
#include "Dahlia/Graphics/GPUMesh.h"
#include "Dahlia/Graphics/GraphicsPipeline.h"
#include "Dahlia/Graphics/Texture.h"
#include "Dahlia/Maths/Geometry.h"
#include "SV/Graphics/NoiseVolume.hpp"
#include "SV/Graphics/DisplaySettings.hpp"
#include "SV/Graphics/ShaderSources.hpp"
#include "SV/Universe/Coordinates.hpp"
#include "SV/Universe/CompactObject.hpp"
#include "SV/Graphics/Profiler.hpp"
#include "SV/Universe/Galaxy.hpp"
#include "SV/Universe/Nebula.hpp"
#include "SV/Universe/Star.hpp"

namespace SV
{
	namespace
	{
		// Mirrors UniverseUniforms in Shaders/Include/Universe.glsl (std140)
		struct UniverseUniforms
		{
			glm::mat4 viewProjection;
			glm::mat4 view;
			glm::vec4 cameraHigh;
			glm::vec4 cameraLow;
			glm::vec4 viewport; // x = pixel angle, y = width, z = height, w = time
			glm::vec4 stars;    // x = star brightness, y = gain for stars, z = zoom (pc), w = the Sun's visibility
			glm::vec4 extended; // x = galaxy surface gain, y = gain for unresolved galaxies, z = nebula surface gain, w = nebula markers
			glm::vec4 markers;  // x = neutron star markers, y = black hole markers, z = stars shown, w = exposure
			// The galaxy, nebula and point shown close up (xyz = their positions' high parts), and
			// how much of each of their sprites or markers is still drawn (w)
			glm::vec4 hiddenGalaxy;
			glm::vec4 hiddenNebula;
			glm::vec4 hiddenPoint;
			glm::vec4 hiddenMilkyWay; // The Milky Way's sprite, while the galaxy model draws it
			// The nebula close up's region, whose other sprites are hidden as it fades in (they are
			// parts of it the close-up draws): x = its radius across the line of sight from the Sun,
			// y = its depth along it (pc)
			glm::vec4 hiddenNebulaRegion;
			// The stars shown close up (xyz = their positions' high parts), and how much of each of
			// their points is still drawn (w)
			glm::vec4 hiddenStars[UniverseRenderer::MAX_STAR_CLOSE_UPS];
			// x = star clusters' surface gain, y = their points' gain
			glm::vec4 clusters;
			// The globular cluster shown close up (xyz = its position's high part), and how much of
			// its sprite's stars is still drawn (w)
			glm::vec4 hiddenCluster;
			glm::vec4 motion; // x = Julian years since J2000.0, for the stars' motions
		};

		// Mirrors UniversePushConstants in Shaders/Include/Universe.glsl
		struct UniversePushConstants
		{
			glm::vec4 pass;
		};

		// Mirrors PASS_* in Shaders/Include/Universe.glsl
		enum class Pass
		{
			Points,
			GalaxyPoints,
			GalaxyDiscs,
			GalaxySpheroids,
			NebulaPoints,
			NebulaSprites,
			ClusterPoints,
			ClusterSprites
		};

		// A star cluster, as UniverseClusters.vert reads it (per instance)
		struct ClusterInstance
		{
			glm::vec4 high;   // xyz = position (high part), w = half-light radius (pc)
			glm::vec4 low;    // xyz = position (low part), w = 1 for a globular cluster, 0 for an open one
			glm::vec4 colour; // rgb = colour (luminance 1), w = luminosity
			glm::vec4 extra;  // x = seed, y = core radius (pc), z = tidal radius (pc)
		};

		// Mirrors ClusterStarPushConstants in Shaders/ClusterStars.vert
		struct ClusterStarPushConstants
		{
			glm::vec4 high;   // xyz = the cluster's centre (high part), w = its half-light radius (pc)
			glm::vec4 low;    // xyz = the low part, w = the light of its stars (solar luminosities)
			glm::vec4 colour; // rgb = their colour, w = how far the close-up has faded in
		};

		// Stars drawn of a globular cluster close up, and the share of its light in them (the rest
		// is its unresolved glow, the sprite's)
		constexpr size_t CLUSTER_STARS = 30000;
		constexpr float CLUSTER_STAR_SHARE = 0.6f;
		// A globular is shown close up as the camera comes within CLUSTER_CLOSE_UP_START of its
		// half-light radii, fully by CLUSTER_CLOSE_UP_END
		constexpr double CLUSTER_CLOSE_UP_START = 25.0;
		constexpr double CLUSTER_CLOSE_UP_END = 8.0;
		// Clusters' sprites' surface brightness, and their points', relative to their true brightness
		constexpr float CLUSTER_SURFACE_GAIN = 1.2f;
		constexpr float CLUSTER_POINT_GAIN = 1.0f;

		// Mirrors KIND_* in Shaders/UniversePoints.vert
		enum class PointKind
		{
			Star,
			Pulsar,
			MillisecondPulsar,
			Magnetar,
			NeutronStar,
			XrayBinary,
			StellarBlackHole,
			SupermassiveBlackHole,
			Sun
		};

		// A star, neutron star or black hole, as UniversePoints.vert reads it (per instance)
		struct PointInstance
		{
			glm::vec4 high;   // xyz = position (high part), w = luminosity
			glm::vec4 low;    // xyz = position (low part), w = kind
			glm::vec4 colour; // rgb = colour (luminance 1), w = spin period
			glm::vec4 velocity{ 0.0f }; // xyz = pc per Julian year (stars)
		};

		// A galaxy or nebula, as UniverseSprites.vert reads it (per instance)
		struct SpriteInstance
		{
			glm::vec4 high;   // xyz = position (high part), w = radius
			glm::vec4 low;    // xyz = position (low part), w = shape
			glm::vec4 major;  // xyz = major axis, w = axis ratio
			glm::vec4 normal; // xyz = the disc's normal, w = T-type
			glm::vec4 colour; // rgb = colour, w = luminosity
			glm::vec4 extra;  // x = seed, y = the bulge's share of the light
		};

		// A position as a float and the remainder
		void Split(const glm::dvec3& position, glm::vec4& high, glm::vec4& low)
		{
			const glm::vec3 h(position);
			high = glm::vec4(h, high.w);
			low = glm::vec4(glm::vec3(position - glm::dvec3(h)), low.w);
		}

		// The markers' colours: pulsars blue, millisecond pulsars violet, magnetars magenta, isolated
		// neutron stars white, X-ray binaries orange and black holes (their rings) gold
		glm::vec3 MarkerColour(const CatalogueKind kind)
		{
			switch (kind)
			{
			case CatalogueKind::Pulsar: return { 0.45f, 0.75f, 1.0f };
			case CatalogueKind::MillisecondPulsar: return { 0.7f, 0.6f, 1.0f };
			case CatalogueKind::Magnetar: return { 1.0f, 0.35f, 0.85f };
			case CatalogueKind::NeutronStar: return { 0.9f, 0.95f, 1.0f };
			case CatalogueKind::XrayBinary: return { 1.0f, 0.65f, 0.3f };
			default: return { 1.0f, 0.72f, 0.35f };
			}
		}

		PointKind PointKindOf(const CompactSource& source)
		{
			switch (source.kind)
			{
			case CatalogueKind::Pulsar: return PointKind::Pulsar;
			case CatalogueKind::MillisecondPulsar: return PointKind::MillisecondPulsar;
			case CatalogueKind::Magnetar: return PointKind::Magnetar;
			case CatalogueKind::NeutronStar: return PointKind::NeutronStar;
			case CatalogueKind::XrayBinary: return PointKind::XrayBinary;
			default: return source.name == "Sagittarius A*" ? PointKind::SupermassiveBlackHole : PointKind::StellarBlackHole;
			}
		}

		// The share of a galaxy's light in its bulge, by its T-type (de Vaucouleurs)
		float BulgeShare(const ExtendedObject& galaxy)
		{
			if (galaxy.shape == SpriteShape::EllipticalGalaxy)
				return 1.0f;
			if (galaxy.shape == SpriteShape::IrregularGalaxy)
				return 0.0f;
			return std::clamp(0.45f - 0.06f * galaxy.typeCode, 0.03f, 0.5f);
		}

		SpriteInstance MakeSprite(const ExtendedObject& object)
		{
			SpriteInstance sprite{};
			sprite.high.w = object.radius;
			sprite.low.w = (float)object.shape;
			Split(object.position, sprite.high, sprite.low);
			sprite.major = glm::vec4(object.majorAxis, object.axisRatio);
			sprite.normal = glm::vec4(object.normal, object.typeCode);
			sprite.colour = glm::vec4(BlackbodyColour(object.temperature), object.luminosity);
			sprite.extra = glm::vec4(object.seed, object.kind == CatalogueKind::Galaxy ? BulgeShare(object) : 0.0f, 0.0f, 0.0f);
			return sprite;
		}

		// Galaxies' and nebulae's sprites are lit by these gains on their surface brightness (in
		// reference fluxes per steradian), so they show at the stars' exposure (the eye sees them
		// much fainter)
		constexpr float GALAXY_SURFACE_GAIN = 400.0f;
		constexpr float NEBULA_SURFACE_GAIN = 40.0f;
		// Galaxies too small to see as sprites are raised by the square of the zoom past this (pc),
		// so the far ones still show as the camera zooms out
		constexpr double GALAXY_GAIN_ZOOM = 2.0e7;
		constexpr double MAX_GALAXY_GAIN = 1.0e4;
		// Likewise stars past this zoom (pc), up to a limit
		constexpr double STAR_GAIN_ZOOM = 40.0;
		constexpr double MAX_STAR_GAIN = 2000.0;
		// The stars fade out as the camera leaves them this far behind (pc): they are only the Sun's
		// neighbourhood, where the Milky Way's own stars take over
		constexpr double STAR_FADE_START = 2000.0;
		constexpr double STAR_FADE_END = 6000.0;
		// And the galaxy model's stars are cleared around the Sun, where the real stars are
		constexpr float LOCAL_HOLE_RADIUS = 700.0f;
		// Neutron stars and nebulae are marked as the zoom passes these (pc), until the Milky Way is
		// too small to see them apart
		constexpr double MARKER_ZOOM_START = 5.0;
		constexpr double MARKER_ZOOM_END = 60.0;
		constexpr double MARKER_FADE_START = 1.0e5;
		constexpr double MARKER_FADE_END = 4.0e5;
		constexpr double NEBULA_MARKER_ZOOM_START = 300.0;
		constexpr double NEBULA_MARKER_ZOOM_END = 2000.0;
		// Marker brightnesses, in reference fluxes
		constexpr float NEUTRON_STAR_MARKER = 0.1f;
		constexpr float BLACK_HOLE_MARKER = 0.06f;
		constexpr float NEBULA_MARKER = 0.02f;
		// The Milky Way's glow relative to the galaxy test's exposure (GalaxyParameters::brightness).
		// Seen from inside, the diffuse glow of its unresolved stars would be a haze over the whole
		// sky at an exposure for its stars, as the eye's adaptation never lets it be: it is dimmed
		// to INSIDE_GLOW until the zoom passes the disc's thickness, and further (to
		// solarSystemMilkyWay of that) while the camera is in the solar system.
		constexpr float MILKY_WAY_SCALE = 1.0f;
		constexpr float INSIDE_GLOW = 0.05f;
		constexpr double INSIDE_GLOW_ZOOM_START = 500.0;
		constexpr double INSIDE_GLOW_ZOOM_END = 6000.0;
		// The pulsars' time is kept within this (s), so it stays precise in a float
		constexpr double TIME_WRAP = 3600.0;

		// The Milky Way's radius (pc): the galaxy model draws it while it is larger than the first
		// size on screen (pixels, as a radius), fading out to its sprite below it
		constexpr double MILKY_WAY_RADIUS = 15000.0;
		constexpr double MILKY_WAY_SPRITE_START = 8.0;
		constexpr double MILKY_WAY_SPRITE_END = 30.0;

		// Close-ups fade in over their sprites as these grow from the first size (pixels, as a
		// radius) to the second
		constexpr float GALAXY_CLOSE_UP_START = 70.0f;
		constexpr float GALAXY_CLOSE_UP_END = 180.0f;
		// The Magellanic Clouds fill so much of the sky that they'd be shown close up from the Sun:
		// theirs fade in only as the camera comes within this many of their radii, finishing by
		// CLOSE_UP_REACH_FULL of it (inside "Go to"'s three radii)
		constexpr double MAGELLANIC_REACH_RADII = 5.0;
		constexpr double CLOSE_UP_REACH_FULL = 0.7;
		constexpr float NEBULA_CLOSE_UP_START = 60.0f;
		constexpr float NEBULA_CLOSE_UP_END = 160.0f;
		// The nebula sprites hidden by a nebula close-up: within this many of its model's largest
		// semi-axis across the line of sight from the Sun, and this share of its distance along it
		// (the catalogues' distances for a complex such as Orion's differ by tens of parsecs)
		constexpr float NEBULA_HIDE_RADIUS = 1.6f;
		constexpr double NEBULA_HIDE_DEPTH = 0.25;
		constexpr double NEBULA_HIDE_MIN_DEPTH = 30.0;
		// And black holes and neutron stars as the zoom closes from COMPACT_CLOSE_UP_START to half of
		// it (in their Schwarzschild radii), when the camera is centred within COMPACT_REACH of one. A
		// system with companions starts further out, from SYSTEM_CLOSE_UP_START times the zoom of its
		// first view.
		constexpr double COMPACT_CLOSE_UP_START = 1000.0;
		constexpr double SYSTEM_CLOSE_UP_START = 2.5;
		constexpr double COMPACT_REACH = 50.0;
		// And stars as the Sun is in the solar system: its point gives way to its flare as the camera
		// closes from the first distance to the second (AU: Application.cpp's SOLAR_SYSTEM_EXTENT and
		// SUN_POINT_START), and its flare to its disc as that grows (StarRenderer). A star is taken at
		// the distance it would be at to look as bright as the Sun does, so brighter stars flare from
		// further away. (Should a star's disc ever grow past the first size before its flare is in
		// (pixels, as a radius), it fades in over its point by the second.) The closest zoom to a
		// star the camera is centred on (its radii).
		constexpr double STAR_FLARE_START = 20000.0;
		constexpr double STAR_FLARE_END = 2000.0;
		constexpr double AU_PER_PC = 206264.806;
		constexpr float STAR_CLOSE_UP_START = 1.0f;
		constexpr float STAR_CLOSE_UP_END = 3.0f;
		constexpr double STAR_MIN_ZOOM = 1.3;
		// The solar radius (pc), and the limits on stars' radii (solar radii) worked out from the
		// catalogue's luminosities and temperatures
		constexpr double SOLAR_RADIUS_PC = 6.957e5 / 3.0856776e13;
		constexpr float MIN_STAR_RADIUS = 0.08f, MAX_STAR_RADIUS = 2000.0f;
		// The billboard of a star's corona (stellar radii; Shaders/Include/CoronaPushConstants.glsl)
		constexpr float CORONA_EXTENT = 4.0f;
		// The closest zoom to them, and the zoom "Go to" ends at (Schwarzschild radii)
		constexpr double BLACK_HOLE_MIN_ZOOM = 2.2;
		constexpr double NEUTRON_STAR_MIN_ZOOM = 4.0;
		constexpr double BLACK_HOLE_VIEW_ZOOM = 22.0;
		constexpr double NEUTRON_STAR_VIEW_ZOOM = 45.0;
		// Schwarzschild radius (pc) per solar mass, and the masses taken for stellar black holes
		// and neutron stars whose masses aren't known
		constexpr double SCHWARZSCHILD_PC_PER_SOLAR_MASS = 2953.25 / 3.0856776e16;
		constexpr double STELLAR_BLACK_HOLE_MASS = 10.0;
		constexpr double NEUTRON_STAR_MASS = 1.4;
		// Pulsars spinning faster than this (s) are shown spinning at it, so their beams don't flicker
		// past the display's frame rate
		constexpr float MIN_SHOWN_SPIN_PERIOD = 0.5f;

		// How a black hole or neutron star of the catalogues is drawn close up
		CompactSystemType CompactSystemOf(const CompactSource& source)
		{
			switch (source.kind)
			{
			case CatalogueKind::BlackHole:
				if (source.companions == 0)
					return CompactSystemType::BlackHole; // (Sagittarius A*)
				if (source.name.find("V404") != std::string::npos)
					return CompactSystemType::BlackHoleTriple;
				return source.massiveCompanion ? CompactSystemType::BlackHoleHighMassBinary : CompactSystemType::BlackHoleLowMassBinary;
			case CatalogueKind::XrayBinary:
				return source.massiveCompanion ? CompactSystemType::NeutronStarHighMassBinary : CompactSystemType::NeutronStarLowMassBinary;
			case CatalogueKind::Magnetar:
				return CompactSystemType::Magnetar;
			case CatalogueKind::NeutronStar:
				return CompactSystemType::IsolatedNeutronStar;
			default:
				// Radio pulsars: alone, or with the white dwarfs that spun them up
				return source.companions >= 2 ? CompactSystemType::TriplePulsar
					   : source.companions == 1 ? CompactSystemType::BinaryPulsar
												 : CompactSystemType::RadioPulsar;
			}
		}

		// Its parameters: the system's, with what the catalogue knows of it
		CompactObjectParameters CompactParameters(const CompactSystemType system, const float mass, const float spinPeriod)
		{
			CompactObjectParameters p = GetCompactSystemPreset(system).parameters;
			if (mass > 0.0f)
				p.mass = mass;
			if (spinPeriod > 0.0f && p.type == CompactObjectType::NeutronStar)
				p.spinPeriod = std::max(spinPeriod, MIN_SHOWN_SPIN_PERIOD);
			return p;
		}

		// The objects shown close up by the test scenes' presets, by designation
		constexpr std::pair<const char*, GalaxyType> GALAXY_FEATURES[] = {
			{ "M31", GalaxyType::Andromeda }, { "M33", GalaxyType::Triangulum }, { "M51", GalaxyType::Whirlpool },
			{ "M101", GalaxyType::Pinwheel }, { "M104", GalaxyType::Sombrero }, { "NGC1300", GalaxyType::Ngc1300 },
			{ "UGC1810", GalaxyType::RoseGalaxy }, { "NGC6946", GalaxyType::Fireworks }, { "M63", GalaxyType::Sunflower },
			{ "NGC3115", GalaxyType::Spindle }, { "M64", GalaxyType::BlackEye }, { "M81", GalaxyType::Bodes },
			{ "NGC4565", GalaxyType::Needle }, { "NGC253", GalaxyType::Sculptor }, { "NGC1316", GalaxyType::FornaxA },
			{ "M82", GalaxyType::Cigar }, { "ESO350-40", GalaxyType::Cartwheel }, { "NGC4151", GalaxyType::EyeOfSauron },
			{ "NGC7742", GalaxyType::FriedEgg }, { "NGC6822", GalaxyType::Barnards }, { "LMC", GalaxyType::LargeMagellanicCloud },
			{ "SMC", GalaxyType::SmallMagellanicCloud } };
		constexpr std::pair<const char*, NebulaType> NEBULA_FEATURES[] = {
			{ "M1", NebulaType::Crab }, { "M42", NebulaType::Orion }, { "M16", NebulaType::PillarsOfCreation },
			{ "NGC7635", NebulaType::Bubble }, { "NGC6905", NebulaType::BlueFlash }, { "NGC6309", NebulaType::Box },
			{ "NGC6960", NebulaType::Veil }, { "NGC7000", NebulaType::NorthAmerica }, { "NGC3372", NebulaType::Carina },
			{ "NGC6188", NebulaType::Rim }, { "NGC2238", NebulaType::Rosette }, { "IC405", NebulaType::FlamingStar }, { "M8", NebulaType::Lagoon } };
		// Nebulae so near and large that they'd be shown close up from the Sun, filling the solar
		// system's sky (G276.5+19.0, 24 degrees across at 200 pc): their sprites are drawn from
		// there, and their close-ups fade in only within MAGELLANIC_REACH_RADII of their radii and
		// NEAR_NEBULA_REACH_SUN of their distance from the Sun (still full by "Go to"'s three radii)
		constexpr const char* NEAR_NEBULAE[] = { "SNRG276.5+19.0" };
		constexpr double NEAR_NEBULA_REACH_SUN = 0.95;

		// Whether a designation ("M31 / NGC 224, ...") includes an id ("M31"), ignoring spaces
		bool HasDesignation(const std::string& designation, const char* id)
		{
			std::string compact;
			for (const char c : designation)
			{
				if (c != ' ')
					compact += c;
			}
			const std::string wanted(id);
			for (size_t start = 0; start < compact.size();)
			{
				size_t end = compact.find_first_of("/,", start);
				if (end == std::string::npos)
					end = compact.size();
				if (compact.compare(start, end - start, wanted) == 0)
					return true;
				start = end + 1;
			}
			return false;
		}

		// The turn from a preset's model axes to the world's that shows the object from the Sun as
		// the preset's first view (pitch and yaw, as Camera3D) shows it, north up
		glm::dmat3 PresetToWorld(const glm::dvec3& position, const float pitch, const float yaw)
		{
			const glm::dvec3 forward = glm::normalize(position);
			const glm::dvec3 north = Universe::EquatorialDirectionToWorld(0.0, 90.0);
			glm::dvec3 up = north - glm::dot(north, forward) * forward;
			up = glm::length(up) > 1e-6 ? glm::normalize(up) : glm::dvec3(0.0, 1.0, 0.0);
			const glm::dvec3 right = glm::cross(forward, up);
			// World to the Sun's camera (rows right, up, back), and the preset's model to its camera
			const glm::dmat3 skyToWorld(right, up, -forward);
			const glm::dmat3 modelToCamera(glm::rotate(glm::radians((double)pitch), glm::dvec3(1.0, 0.0, 0.0)) *
										   glm::rotate(glm::radians((double)yaw), glm::dvec3(0.0, 1.0, 0.0)));
			return skyToWorld * modelToCamera;
		}

		// The turn from a galaxy model's axes to the world's that lines it up with its sprite: +x
		// along the catalogue's major axis and +y along its normal
		glm::dmat3 CatalogueFrame(const ExtendedObject& galaxy)
		{
			const glm::dvec3 major = glm::normalize(glm::dvec3(galaxy.majorAxis));
			const glm::dvec3 normal = glm::normalize(glm::dvec3(galaxy.normal));
			return glm::dmat3(major, normal, glm::cross(major, normal));
		}

		// The turn from a nebula model's axes to the world's that lines it up with its sprite: +x
		// along the catalogue's major axis and +z towards the Sun (the model is seen from +z)
		glm::dmat3 NebulaCatalogueFrame(const ExtendedObject& nebula)
		{
			const glm::dvec3 back = glm::normalize(glm::dvec3(nebula.normal));
			glm::dvec3 major = glm::dvec3(nebula.majorAxis) - glm::dot(glm::dvec3(nebula.majorAxis), back) * back;
			major = glm::length(major) > 1e-6 ? glm::normalize(major) : glm::normalize(glm::cross(back, glm::dvec3(0.0, 0.0, 1.0)));
			return glm::dmat3(major, glm::cross(back, major), back);
		}

		double SmoothStep(const double edge0, const double edge1, const double x)
		{
			const double t = std::clamp((x - edge0) / (edge1 - edge0), 0.0, 1.0);
			return t * t * (3.0 - 2.0 * t);
		}

		// The Milky Way's model as the universe shows it: without its satellites (the catalogue has
		// the Magellanic Clouds) and with its H II regions where the catalogue's are, so the two
		// agree as the camera leaves the Sun's neighbourhood
		GalaxyParameters MilkyWayParameters(const Catalogue& catalogue)
		{
			GalaxyParameters parameters = GetGalaxyPreset(GalaxyType::MilkyWay).parameters;
			parameters.companions.clear();

			const glm::dmat3 worldToGalaxy = glm::transpose(GetGalacticModelToWorld());
			const glm::dvec3 centre = GetGalacticCentre();
			std::vector<const ExtendedObject*> regions;
			std::vector<float> surfaces;
			for (const ExtendedObject& nebula : catalogue.nebulae)
			{
				if (nebula.shape != SpriteShape::HIIRegion || nebula.radius <= 0.0f)
					continue;
				regions.push_back(&nebula);
				surfaces.push_back(nebula.luminosity / (nebula.radius * nebula.radius));
			}
			if (regions.empty())
				return parameters;
			// Their brightnesses relative to the median surface brightness (compressed, as the
			// catalogue's luminosities are rough)
			std::vector<float> sorted = surfaces;
			std::nth_element(sorted.begin(), sorted.begin() + (std::ptrdiff_t)(sorted.size() / 2), sorted.end());
			const float median = std::max(sorted[sorted.size() / 2], 1e-12f);
			for (size_t i = 0; i < regions.size(); i++)
			{
				GalaxyNebulaSeed seed;
				seed.position = glm::vec3(worldToGalaxy * (regions[i]->position - centre));
				seed.radius = regions[i]->radius;
				seed.brightness = std::clamp(std::sqrt(surfaces[i] / median), 0.4f, 2.5f);
				parameters.fixedNebulae.push_back(seed);
			}
			return parameters;
		}

		// Disc galaxies at least this luminous (solar, B band) without presets get close-ups
		constexpr float MIN_GENERIC_LUMINOSITY = 1e9f;

		// The galaxy model's parameters for a disc galaxy without a preset, from its catalogue
		// entry: its size, Hubble type (T-type), bar, colour and luminosity, scaled from the Milky
		// Way's (whose disc is 15 kpc across, with a T-type of about 4)
		GalaxyParameters GenericGalaxyParameters(const ExtendedObject& galaxy)
		{
			GalaxyParameters p;
			const float radius = std::max(galaxy.radius, 1000.0f);
			const float type = galaxy.typeCode;
			const float bulge = BulgeShare(galaxy);
			const bool barred = galaxy.shape == SpriteShape::BarredSpiralGalaxy;
			// Further random choices from its seed
			const float seed2 = std::fmod(galaxy.seed * 7.31f, 1.0f), seed3 = std::fmod(galaxy.seed * 13.7f, 1.0f);

			p.discRadius = radius;
			p.discScaleLength = 0.18f * radius;
			p.discScaleHeight = std::clamp(0.02f * radius, 100.0f, 450.0f);
			p.youngScaleHeight = 0.27f * p.discScaleHeight;
			p.dustScaleHeight = 0.33f * p.discScaleHeight;

			// The bulge (as its sprite: larger for earlier types), its glow keeping its share of
			// the light against the disc's
			p.bulgeRadius = 0.03f * (0.6f + 2.0f * bulge) * radius;
			const float bulgeToDisc = (bulge / (1.0f - bulge)) / (0.21f / 0.79f);
			const float scale = (p.discScaleLength / 2600.0f) / (p.bulgeRadius / 400.0f);
			p.bulgeGlow = std::clamp(5.0f * bulgeToDisc * scale * scale, 0.5f, 25.0f);
			p.bulgeTemperature = 4400.0f;
			p.discTemperature = std::clamp(galaxy.temperature, 4300.0f, 6500.0f);

			// A bar (in barred spirals) or a small oval, at a random angle
			p.barAngle = 180.0f * galaxy.seed;
			p.barShare = barred ? 0.75f : 0.15f;
			p.barHalfLength = barred ? 0.25f * radius : 2.5f * p.bulgeRadius;
			p.barWidthRatio = barred ? 0.3f : 0.6f;
			p.barHeightRatio = barred ? 0.3f : 0.5f;
			p.peanut = barred ? 0.8f : 0.0f;

			// The arms: two in early types (and half of the later ones), otherwise three or four,
			// opening out in later types
			p.armCount = type < 3.0f || seed2 < 0.5f ? 2 : seed2 < 0.8f ? 3 : 4;
			p.minorArmStrength = p.armCount == 4 ? 0.5f : 1.0f;
			p.armPitch = glm::mix(11.0f, 26.0f, std::clamp((type - 1.0f) / 6.0f, 0.0f, 1.0f)) + 4.0f * (seed3 - 0.5f);
			p.armRadius = barred ? 0.9f * p.barHalfLength : std::max(0.1f * radius, 2.0f * p.bulgeRadius);
			p.armWidth = 0.028f * radius * (1.0f + 0.05f * std::max(type, 0.0f));
			p.dustLaneOffset = 0.5f * p.armWidth;

			// Star formation: none in lenticulars, most in late types
			p.youngStars = std::clamp((type + 0.5f) / 4.0f, 0.0f, 1.3f);
			// Later types' light is more in their arms (as the Whirlpool preset's), less in the disc
			const float late = std::clamp((type - 2.0f) / 4.0f, 0.0f, 1.0f);
			p.discGlow = glm::mix(1.25f, 0.7f, late);
			p.armGlow = std::min(p.youngStars, 1.0f) * glm::mix(1.0f, 1.8f, late) * (type > 7.0f ? 0.6f : 1.0f);
			p.nebulaGlow = 0.8f * std::min(p.youngStars, 1.0f);
			p.dustDepth = type < 0.5f ? 2.0f : type > 7.0f ? 2.5f : 5.0f;
			p.youngTemperature = 18000.0f;

			// More stars in more luminous galaxies, each the brighter for fewer
			p.starCount = (int)std::clamp(40000.0f * std::sqrt(galaxy.luminosity / 1e10f), 30000.0f, 120000.0f);
			p.starBrightness = 0.05f * 250000.0f / (float)p.starCount * 0.4f;
			p.noiseOffset = glm::vec3(9000.0f * galaxy.seed, 3000.0f * seed2, 9000.0f * seed3);
			return p;
		}

		// A number in [0, 1) from a nebula's seed and a salt, for its further random choices
		float SeedFraction(const float seed, const float salt)
		{
			const float x = std::sin(seed * 127.1f + salt * 311.7f) * 43758.5453f;
			return x - std::floor(x);
		}

		// The nebula model's parameters for a nebula without a preset, from its catalogue entry: its
		// kind, size, axis ratio and seed, scaled from the presets of its kind (whose detail and
		// turbulence go with their size). Lined up with its sprite by NebulaCatalogueFrame.
		NebulaParameters GenericNebulaParameters(const ExtendedObject& nebula)
		{
			NebulaParameters p;
			const float seed = nebula.seed;
			auto Random = [&](const float salt) { return SeedFraction(seed, salt); };
			auto Between = [&](const float salt, const float low, const float high) { return low + (high - low) * Random(salt); };
			// A point at a random direction, `reach` of the way out of the semi-axes
			auto Around = [&](const float salt, const float reach)
			{
				const float azimuth = 6.2831853f * Random(salt);
				const float cosine = 2.0f * Random(salt + 0.5f) - 1.0f;
				const float sine = std::sqrt(std::max(1.0f - cosine * cosine, 0.0f));
				return reach * p.size * glm::vec3(sine * std::cos(azimuth), sine * std::sin(azimuth), cosine);
			};

			// Its extent on the sky as the sprite's: the major axis along x, the minor along y, and
			// its depth between the two
			float extent = 0.85f;
			switch (nebula.shape)
			{
			case SpriteShape::PlanetaryNebula: extent = 0.6f; break;
			case SpriteShape::ShellRemnant: extent = 0.95f; break;
			case SpriteShape::FilledRemnant: extent = 0.9f; break;
			default: break;
			}
			const float radius = extent * std::max(nebula.radius, 0.01f);
			p.size = radius * glm::vec3(1.0f, nebula.axisRatio, glm::mix(nebula.axisRatio, 1.0f, Random(1.0f)));
			p.seed = seed;
			p.starFieldBrightness = 0.0f;
			p.hydrogen = Between(2.0f, 0.85f, 1.15f);
			p.sulphur = Between(3.0f, 0.5f, 0.9f);

			switch (nebula.shape)
			{
			case SpriteShape::PlanetaryNebula:
			{
				// A bright inner shell around its hot core, and (in most) lobes blown out along
				// its long axis, tilted a little, with knots at their tips (as the Blue Flash's)
				p.kind = NebulaKind::PlanetaryNebula;
				p.oxygen = Between(4.0f, 1.0f, 1.8f);
				p.continuum = 0.0f;
				p.dust = 0.5f;
				p.detail = 0.9f / radius;
				p.turbulence = 0.15f * radius;
				p.tilt = Between(5.0f, -25.0f, 25.0f);
				if (Random(6.0f) < 0.7f)
				{
					// The shell narrower across the lobes' axis, and the lobes reaching out to the
					// sprite's edge
					p.size = radius * glm::vec3(0.55f, 0.55f * std::max(nebula.axisRatio, 0.7f), 0.55f);
					const float reach = 1.45f * radius;
					const float lean = Between(7.0f, -0.1f, 0.1f) * radius;
					const float width = Between(8.0f, 0.35f, 0.55f) * radius * std::max(nebula.axisRatio, 0.6f);
					const float brightness = Between(9.0f, 0.4f, 0.8f);
					p.clouds = {
						{ { 0.45f * radius, 0.0f, 0.0f }, { reach, lean, 0.3f * lean }, width, 0.45f * width, brightness },
						{ { -0.45f * radius, 0.0f, 0.0f }, { -reach, -lean, -0.3f * lean }, width, 0.45f * width, brightness },
					};
				}
				p.stars = { { "", { 0.0f, 0.0f, 0.0f }, Between(10.0f, 0.7f, 1.3f), Between(11.0f, 40000.0f, 60000.0f) } };
				p.brightness = 1.4f;
				break;
			}
			case SpriteShape::ShellRemnant:
				// A rippled sheet of shocked gas, oxygen at its front (as the Veil's)
				p.kind = NebulaKind::SupernovaShell;
				p.oxygen = Between(4.0f, 1.0f, 1.8f);
				p.continuum = 0.0f;
				p.dust = 0.3f;
				p.detail = 2.5f / radius;
				p.turbulence = 0.05f * radius;
				p.filaments = 1.0f;
				p.filamentSharpness = Between(5.0f, 60.0f, 90.0f);
				p.brightness = 2.2f;
				p.steps = 300;
				break;
			case SpriteShape::FilledRemnant:
				// A pulsar's synchrotron glow in a cage of filaments (as the Crab's)
				p.kind = NebulaKind::SupernovaRemnant;
				p.oxygen = Between(4.0f, 0.5f, 0.9f);
				p.sulphur = Between(3.0f, 0.9f, 1.3f);
				p.continuum = 1.0f;
				p.dust = 0.4f;
				p.detail = 0.7f / radius;
				p.turbulence = 0.2f * radius;
				p.filaments = 1.0f;
				p.filamentSharpness = 10.0f;
				p.stars = { { "", { 0.0f, 0.0f, 0.0f }, 0.8f, 25000.0f } };
				break;
			default:
			{
				// Gas ionised by a few hot stars near its middle, with clumps of dusty cloud around
				// them (their heads towards the stars, their rims lit), and in some a cavity blown by
				// their winds
				p.kind = NebulaKind::EmissionNebula;
				p.oxygen = Between(4.0f, 0.3f, 1.0f);
				p.continuum = 0.12f;
				p.dust = 1.0f;
				p.detail = 2.5f / radius;
				p.turbulence = 0.1f * radius;
				p.filaments = Between(5.0f, 0.2f, 0.45f);
				p.filamentSharpness = 4.0f;
				const int starCount = 1 + (int)(3.0f * Random(6.0f));
				for (int i = 0; i < starCount; i++)
				{
					const float salt = 20.0f + 3.0f * (float)i;
					const float strength = (i == 0 ? 1.0f : 0.5f) * Between(salt, 0.6f, 1.0f);
					p.stars.push_back({ "", Around(salt + 1.0f, 0.25f), 1.5f * strength + 0.5f, Between(salt + 2.0f, 30000.0f, 42000.0f),
										Between(salt + 2.5f, 0.6f, 0.9f) * radius, strength });
				}
				if (Random(7.0f) < 0.45f)
				{
					const float bubble = Between(8.0f, 0.3f, 0.55f) * radius;
					p.bubble = { p.stars[0].position, bubble, 0.12f * bubble, Between(9.0f, 1.0f, 2.5f), 0.9f, Between(10.0f, 0.3f, 0.5f) };
				}
				const int cloudCount = 2 + (int)(4.0f * Random(11.0f));
				for (int i = 0; i < cloudCount; i++)
				{
					const float salt = 40.0f + 4.0f * (float)i;
					glm::vec3 base = Around(salt, Between(salt + 1.0f, 0.55f, 0.95f));
					// (Mostly in front of or beside the stars, so they show dark against the gas)
					base.z = std::abs(base.z) * 0.6f;
					const bool column = Random(salt + 2.0f) < 0.5f;
					const glm::vec3 head = column ? glm::mix(base, p.stars[0].position, Between(salt + 3.0f, 0.25f, 0.45f)) : base;
					const float width = Between(salt + 3.5f, 0.08f, 0.18f) * radius;
					p.clouds.push_back({ base, head, width, column ? 0.55f * width : width, Between(salt + 2.5f, 0.7f, 1.3f) });
				}
				p.brightness = 1.8f;
				break;
			}
			}
			return p;
		}

		// The Milky Way is drawn relative to the camera's centre in parsecs, so the galaxy's model
		// stays in floats wherever the camera is
		constexpr float GALAXY_NEAR_FRACTION = 1e-3f;
		constexpr float GALAXY_EXTENT = 60000.0f;
	}

	UniverseRenderer::UniverseRenderer(const SceneContext& contextIn, const Catalogue& catalogue) :
		context(contextIn),
		compositor(contextIn)
	{
		quadMesh = DH::GPUMesh::Create(DH::Geometry::CreateQuad());
		exoplanets = umake<ExoplanetRenderer>(context, catalogue.planetarySystems);

		// The star clusters (open clusters near enough to be drawn as the catalogue's stars aren't)
		{
			std::vector<ClusterInstance> clusters;
			clusters.reserve(catalogue.clusters.size());
			for (const StarCluster& cluster : catalogue.clusters)
			{
				if (cluster.resolvedByStars)
					continue;
				ClusterInstance instance{ glm::vec4(0.0f, 0.0f, 0.0f, cluster.radius), glm::vec4(0.0f, 0.0f, 0.0f, cluster.globular ? 1.0f : 0.0f),
										  glm::vec4(BlackbodyColour(cluster.temperature), cluster.luminosity),
										  glm::vec4(cluster.seed, cluster.coreRadius, cluster.tidalRadius, 0.0f) };
				Split(cluster.position, instance.high, instance.low);
				clusters.push_back(instance);
				if (cluster.globular)
					globulars.push_back({ cluster.position, cluster.radius, cluster.luminosity, BlackbodyColour(cluster.temperature) });
			}
			clusterCount = clusters.size();
			if (clusterCount > 0)
				clusterBuffer = DH::Buffer::Create({ clusters.size() * sizeof(ClusterInstance), DH::BufferUsage::Vertex, DH::BufferMemory::Static },
												   clusters.data());

			// A Plummer sphere of unit (projected half-light) radius: radii from its cumulative mass,
			// M(r) = r^3 / (1 + r^2)^(3/2), and each star's share of the light from a steep luminosity
			// function (a few giants hold much of it), the shares adding up to 1
			std::vector<glm::vec4> stars(CLUSTER_STARS);
			uint32_t state = 0x9E3779B9u;
			auto Random = [&state]()
			{
				state ^= state << 13;
				state ^= state >> 17;
				state ^= state << 5;
				return (double)(state & 0xFFFFFF) / (double)0x1000000;
			};
			double total = 0.0;
			for (glm::vec4& star : stars)
			{
				const double mass = std::max(Random(), 1e-4) * 0.995; // Not the sparse outskirts' last 0.5%
				const double radius = 1.0 / std::sqrt(std::pow(mass, -2.0 / 3.0) - 1.0);
				const double z = 2.0 * Random() - 1.0, phi = 6.283185307 * Random();
				const double across = std::sqrt(1.0 - z * z);
				const double light = std::pow(std::max(Random(), 1e-6), -1.6) - 1.0 + 0.05;
				star = glm::vec4((float)(radius * across * std::cos(phi)), (float)(radius * z), (float)(radius * across * std::sin(phi)), (float)light);
				total += light;
			}
			for (glm::vec4& star : stars)
				star.w = (float)(star.w / total);
			clusterStarCount = stars.size();
			clusterStarBuffer = DH::Buffer::Create({ stars.size() * sizeof(glm::vec4), DH::BufferUsage::Vertex, DH::BufferMemory::Static }, stars.data());
		}

		// The points: stars, then compact sources, then the Sun
		std::vector<PointInstance> points;
		points.reserve(catalogue.stars.size() + catalogue.compactSources.size() + 1);
		for (const CatalogueStar& star : catalogue.stars)
		{
			PointInstance point{ glm::vec4(0.0f, 0.0f, 0.0f, star.luminosity), glm::vec4(0.0f, 0.0f, 0.0f, (float)PointKind::Star),
								 glm::vec4(BlackbodyColour(star.temperature), 0.0f), glm::vec4(star.velocity, 0.0f) };
			Split(star.position, point.high, point.low);
			points.push_back(point);
		}
		starCount = catalogue.stars.size();
		for (const CompactSource& source : catalogue.compactSources)
		{
			PointInstance point{ glm::vec4(0.0f), glm::vec4(0.0f, 0.0f, 0.0f, (float)PointKindOf(source)), glm::vec4(MarkerColour(source.kind), source.period) };
			Split(source.position, point.high, point.low);
			points.push_back(point);
		}
		compactCount = catalogue.compactSources.size();

		// The stars' radii, from their luminosities and temperatures (L = R^2 times the surface's
		// luminosity), for their close-ups. The surface's luminosity is looked up in a table: it is
		// slow to work out.
		{
			constexpr int TABLE_SIZE = 96;
			constexpr float TABLE_MIN = 1500.0f, TABLE_MAX = 60000.0f;
			std::array<float, TABLE_SIZE> table{};
			for (int i = 0; i < TABLE_SIZE; i++)
				table[i] = BlackbodyLuminance(TABLE_MIN * std::pow(TABLE_MAX / TABLE_MIN, (float)i / (TABLE_SIZE - 1)));
			auto SurfaceLuminance = [&](const float temperature)
			{
				const float x = std::clamp(std::log(temperature / TABLE_MIN) / std::log(TABLE_MAX / TABLE_MIN), 0.0f, 1.0f) * (TABLE_SIZE - 1);
				const int i = std::min((int)x, TABLE_SIZE - 2);
				return table[i] + (table[i + 1] - table[i]) * (x - (float)i);
			};
			starPoints.reserve(catalogue.stars.size());
			for (const CatalogueStar& star : catalogue.stars)
			{
				if (glm::length(star.position) < 1e-6)
					continue; // The Sun (the solar system draws it)
				const float radius = std::sqrt(std::max(star.luminosity, 0.0f) / std::max(SurfaceLuminance(star.temperature), 1e-12f));
				starPoints.push_back({ star.position, star.position, star.velocity,
									   (float)(std::clamp(radius, MIN_STAR_RADIUS, MAX_STAR_RADIUS) * SOLAR_RADIUS_PC), star.temperature,
									   std::max(star.luminosity, 0.0f) });
			}
		}
		points.push_back({ glm::vec4(0.0f, 0.0f, 0.0f, 1.0f), glm::vec4(0.0f, 0.0f, 0.0f, (float)PointKind::Sun), glm::vec4(BlackbodyColour(5772.0f), 0.0f) });
		pointBuffer = DH::Buffer::Create({ points.size() * sizeof(PointInstance), DH::BufferUsage::Vertex, DH::BufferMemory::Static }, points.data());

		auto CreateSprites = [](const std::vector<ExtendedObject>& objects, size_t& count) -> sRef<DH::Buffer>
		{
			std::vector<SpriteInstance> sprites;
			sprites.reserve(objects.size());
			for (const ExtendedObject& object : objects)
				sprites.push_back(MakeSprite(object));
			count = sprites.size();
			return count > 0 ? DH::Buffer::Create({ count * sizeof(SpriteInstance), DH::BufferUsage::Vertex, DH::BufferMemory::Static }, sprites.data()) : nullptr;
		};
		galaxyBuffer = CreateSprites(catalogue.galaxies, galaxyCount);
		nebulaBuffer = CreateSprites(catalogue.nebulae, nebulaCount);

		// Set 0: the uniforms and the noise (for the sprites' patterns)
		const UniverseUniforms uniforms{};
		uniformBuffer = DH::Buffer::Create({ sizeof(UniverseUniforms), DH::BufferUsage::Uniform, DH::BufferMemory::Dynamic }, &uniforms);
		noiseTexture = GetNoiseVolume();
		noiseSampler = CreateNoiseSampler();
		universeLayout = DH::BindGroupLayout::Create({
			{ 0, DH::ShaderResourceType::UniformBuffer, DH::ShaderStage::AllGraphics },
			{ 1, DH::ShaderResourceType::CombinedTextureSampler3D, DH::ShaderStage::AllGraphics } });
		universeGroup = DH::BindGroup::Create(universeLayout, {
			DH::BindGroupEntry::UniformBuffer(0, uniformBuffer),
			DH::BindGroupEntry::TextureSampler(1, noiseTexture, noiseSampler) });

		// Quads (binding 0) per instance (binding 1), adding up their light
		auto CreatePipeline = [&](const char* vertex, const char* fragment, const uint32_t stride, const std::vector<uint32_t>& offsets)
		{
			DH::GraphicsPipelineDesc desc;
			desc.vertexShader = Shaders::Create(vertex);
			desc.fragmentShader = Shaders::Create(fragment);
			desc.vertexBindings = quadMesh->GetVertexBindings();
			desc.vertexBindings.push_back({ 1, stride, true });
			desc.vertexAttributes = quadMesh->GetVertexAttributes();
			for (size_t i = 0; i < offsets.size(); i++)
				desc.vertexAttributes.push_back({ (uint32_t)(i + 1), 1, DH::Format::RGBA32F, offsets[i] });
			desc.raster.cullMode = DH::CullMode::None;
			desc.depth = { false, false, DH::CompareOp::Always };
			desc.blend = DH::BlendPreset::AdditiveOne;
			desc.targetLayout = BloomCompositor::GetSceneLayout();
			desc.bindGroupLayouts = { universeLayout };
			desc.pushConstantSize = sizeof(UniversePushConstants);
			return DH::GraphicsPipeline::Create(desc);
		};
		pointPipeline = CreatePipeline("UniversePoints.vert", "UniversePoints.frag", sizeof(PointInstance),
									   { offsetof(PointInstance, high), offsetof(PointInstance, low), offsetof(PointInstance, colour),
										 offsetof(PointInstance, velocity) });
		spritePipeline = CreatePipeline("UniverseSprites.vert", "UniverseSprites.frag", sizeof(SpriteInstance),
										{ offsetof(SpriteInstance, high), offsetof(SpriteInstance, low), offsetof(SpriteInstance, major),
										  offsetof(SpriteInstance, normal), offsetof(SpriteInstance, colour), offsetof(SpriteInstance, extra) });
		clusterPipeline = CreatePipeline("UniverseClusters.vert", "UniverseClusters.frag", sizeof(ClusterInstance),
										 { offsetof(ClusterInstance, high), offsetof(ClusterInstance, low), offsetof(ClusterInstance, colour),
										   offsetof(ClusterInstance, extra) });
		{
			DH::GraphicsPipelineDesc desc;
			desc.vertexShader = Shaders::Create("ClusterStars.vert");
			desc.fragmentShader = Shaders::Create("UniversePoints.frag");
			desc.vertexBindings = quadMesh->GetVertexBindings();
			desc.vertexBindings.push_back({ 1, (uint32_t)sizeof(glm::vec4), true });
			desc.vertexAttributes = quadMesh->GetVertexAttributes();
			desc.vertexAttributes.push_back({ 1, 1, DH::Format::RGBA32F, 0 });
			desc.raster.cullMode = DH::CullMode::None;
			desc.depth = { false, false, DH::CompareOp::Always };
			desc.blend = DH::BlendPreset::AdditiveOne;
			desc.targetLayout = BloomCompositor::GetSceneLayout();
			desc.bindGroupLayouts = { universeLayout };
			desc.pushConstantSize = sizeof(ClusterStarPushConstants);
			clusterStarPipeline = DH::GraphicsPipeline::Create(desc);
		}

		// The Milky Way: the galaxy test's model, seen through its own camera
		const FrameUniforms frame{};
		galaxyFrameBuffer = DH::Buffer::Create({ sizeof(FrameUniforms), DH::BufferUsage::Uniform, DH::BufferMemory::Dynamic }, &frame);
		galaxyFrameGroup = DH::BindGroup::Create(context.frameLayout, { DH::BindGroupEntry::UniformBuffer(0, galaxyFrameBuffer) });
		SceneContext galaxyContext = context;
		galaxyContext.frameGroup = galaxyFrameGroup;
		milkyWay = umake<GalaxyRenderer>(galaxyContext, MilkyWayParameters(catalogue));
		galaxyToWorld = GetGalacticModelToWorld();

		// Close-ups: the galaxies and nebulae with presets, and the black holes and neutron stars
		std::vector<bool> hasPreset(catalogue.galaxies.size(), false);
		for (const auto& [id, type] : GALAXY_FEATURES)
		{
			for (size_t i = 0; i < catalogue.galaxies.size(); i++)
			{
				const ExtendedObject& galaxy = catalogue.galaxies[i];
				if (!HasDesignation(galaxy.designation, id))
					continue;
				const GalaxyPreset& preset = GetGalaxyPreset(type);
				// (The Magellanic Clouds' presets are built in the catalogue's frames for them, and
				// are only shown close up near them)
				const bool magellanic = type == GalaxyType::LargeMagellanicCloud || type == GalaxyType::SmallMagellanicCloud;
				Feature feature{ galaxy.position, galaxy.radius, (int)type,
								 magellanic ? CatalogueFrame(galaxy) : PresetToWorld(galaxy.position, preset.overviewPitch, preset.overviewYaw) };
				if (magellanic)
					feature.reach = MAGELLANIC_REACH_RADII * galaxy.radius;
				galaxyFeatures.push_back(feature);
				hasPreset[i] = true;
				break;
			}
		}
		// The other bright disc galaxies (not the Milky Way, which is drawn from the inside),
		// turned as their sprites are: the model's +x along the major axis and +y along the normal
		const glm::dvec3 galacticCentre = GetGalacticCentre();
		for (size_t i = 0; i < catalogue.galaxies.size(); i++)
		{
			const ExtendedObject& galaxy = catalogue.galaxies[i];
			if (hasPreset[i] || galaxy.luminosity < MIN_GENERIC_LUMINOSITY ||
				(galaxy.shape != SpriteShape::SpiralGalaxy && galaxy.shape != SpriteShape::BarredSpiralGalaxy) ||
				glm::length(galaxy.position - galacticCentre) < 1000.0)
				continue;
			genericGalaxyFeatures.push_back({ galaxy.position, galaxy.radius, GENERIC_GALAXY - (int)genericGalaxies.size(), CatalogueFrame(galaxy) });
			ExtendedObject traits = galaxy;
			traits.name.clear();
			traits.description.clear();
			traits.designation.clear();
			genericGalaxies.push_back(std::move(traits));
		}
		std::vector<bool> hasNebulaPreset(catalogue.nebulae.size(), false);
		for (const auto& [id, type] : NEBULA_FEATURES)
		{
			for (const ExtendedObject& nebula : catalogue.nebulae)
			{
				if (!HasDesignation(nebula.designation, id))
					continue;
				const NebulaPreset& preset = GetNebulaPreset(type);
				const glm::vec3& size = preset.parameters.size;
				Feature feature{ nebula.position, nebula.radius, (int)type, PresetToWorld(nebula.position, preset.overviewPitch, preset.overviewYaw) };
				feature.hideRadius = NEBULA_HIDE_RADIUS * std::max({ size.x, size.y, size.z });
				feature.hideDepth = std::max(NEBULA_HIDE_DEPTH * glm::length(nebula.position), NEBULA_HIDE_MIN_DEPTH);
				nebulaFeatures.push_back(feature);
				hasNebulaPreset[(size_t)(&nebula - catalogue.nebulae.data())] = true;
				break;
			}
		}
		// The other nebulae, drawn close up by the nebula model with parameters made from what the
		// catalogue says of them (not those within a preset's region, which its close-up draws),
		// turned as their sprites are
		for (size_t i = 0; i < catalogue.nebulae.size(); i++)
		{
			const ExtendedObject& nebula = catalogue.nebulae[i];
			if (hasNebulaPreset[i] || nebula.radius <= 0.0f ||
				std::any_of(nebulaFeatures.begin(), nebulaFeatures.end(), [&](const Feature& f) { return IsInNebulaRegion(f, nebula.position); }))
				continue;
			Feature feature{ nebula.position, nebula.radius, GENERIC_NEBULA - (int)genericNebulae.size(), NebulaCatalogueFrame(nebula) };
			// (Hiding only its own sprite)
			feature.hideRadius = nebula.radius;
			feature.hideDepth = nebula.radius;
			if (std::any_of(std::begin(NEAR_NEBULAE), std::end(NEAR_NEBULAE), [&](const char* id) { return HasDesignation(nebula.designation, id); }))
				feature.reach = std::min(MAGELLANIC_REACH_RADII * nebula.radius, NEAR_NEBULA_REACH_SUN * glm::length(nebula.position));
			genericNebulaFeatures.push_back(feature);
			ExtendedObject traits = nebula;
			traits.name.clear();
			traits.description.clear();
			traits.designation.clear();
			genericNebulae.push_back(std::move(traits));
		}
		for (const CompactSource& source : catalogue.compactSources)
		{
			const bool blackHole = source.kind == CatalogueKind::BlackHole;
			const double mass = source.mass > 0.0f ? (double)source.mass
								: !blackHole	   ? NEUTRON_STAR_MASS
								: source.name == "Sagittarius A*" ? SGR_A_MASS
																  : STELLAR_BLACK_HOLE_MASS;
			CompactPoint point{ source.position, mass * SCHWARZSCHILD_PC_PER_SOLAR_MASS, blackHole };
			const CompactSystemType system = CompactSystemOf(source);
			const CompactSystemPreset& preset = GetCompactSystemPreset(system);
			point.system = (int)system;
			point.mass = (float)mass;
			point.spinPeriod = source.period;
			const bool companions = !preset.parameters.companions.empty();
			point.viewZoom = companions ? preset.overviewZoom : blackHole ? BLACK_HOLE_VIEW_ZOOM : NEUTRON_STAR_VIEW_ZOOM;
			point.closeUpZoom = std::max(COMPACT_CLOSE_UP_START, SYSTEM_CLOSE_UP_START * point.viewZoom);
			compactPoints.push_back(point);
		}
		featuredGalaxyFrame = CreateLocalFrame();
		featuredNebulaFrame = CreateLocalFrame();
		compactFrame = CreateLocalFrame();
		exoplanetFrame = CreateLocalFrame();
		for (LocalFrame& starFrame : starFrames)
			starFrame = CreateLocalFrame();
	}

	UniverseRenderer::LocalFrame UniverseRenderer::CreateLocalFrame() const
	{
		const FrameUniforms frame{};
		LocalFrame local;
		local.buffer = DH::Buffer::Create({ sizeof(FrameUniforms), DH::BufferUsage::Uniform, DH::BufferMemory::Dynamic }, &frame);
		local.group = DH::BindGroup::Create(context.frameLayout, { DH::BindGroupEntry::UniformBuffer(0, local.buffer) });
		return local;
	}

	void UniverseRenderer::UpdateLocalFrame(LocalFrame& frame, const UniverseView& view, const glm::dmat3& modelToWorld, const glm::dvec3& centre,
											const double unit, const float extent, const float aspect, const glm::vec4& times,
											const glm::vec4& display) const
	{
		// The camera in the model's axes and units, from its offset from the render origin (precise
		// even for neutron stars kiloparsecs from the Sun)
		const glm::dmat3 worldToModel = glm::transpose(modelToWorld);
		const glm::vec3 camera(worldToModel * ((view.origin - centre) + view.offset) / unit);
		glm::mat4 viewMatrix(view.rotation * glm::mat3(modelToWorld));
		viewMatrix = viewMatrix * glm::translate(glm::mat4(1.0f), -camera);
		const float distance = glm::length(camera);
		const glm::mat4 projection = glm::perspective(view.fieldOfView, aspect, std::max(1e-3f * distance, 1e-6f), distance + 4.0f * extent);

		FrameUniforms uniforms{};
		uniforms.viewProjection = projection * viewMatrix;
		uniforms.view = viewMatrix;
		uniforms.projection = projection;
		uniforms.cameraPosition = glm::vec4(camera, 1.0f);
		uniforms.cameraCentre = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
		uniforms.times = times;
		uniforms.display = display;
		uniforms.display.w = (float)GetDisplaySettings().toneMap;
		frame.uniforms = uniforms;
		frame.buffer->Update(&uniforms, sizeof(uniforms));
	}

	const UniverseRenderer::CompactPoint* UniverseRenderer::FindCompactAt(const glm::dvec3& centre) const
	{
		const CompactPoint* nearest = nullptr;
		double nearestDistance = 0.0;
		for (const CompactPoint& point : compactPoints)
		{
			const double distance = glm::distance(point.position, centre) / point.schwarzschildRadius;
			if (distance < COMPACT_REACH && (nearest == nullptr || distance < nearestDistance))
			{
				nearest = &point;
				nearestDistance = distance;
			}
		}
		return nearest;
	}

	void UniverseRenderer::FindStarCloseUps(const UniverseView& view, const float pixelAngle)
	{
		starCloseUps.clear();
		if (!showCloseUps || !showStars || starRenderer == nullptr)
			return;

		// Those near enough to flare, or (should one be) large enough on screen to show its disc
		const double flareReach = STAR_FLARE_START / AU_PER_PC;
		const double pixelAngle2 = (double)pixelAngle * pixelAngle;
		for (const StarPoint& star : starPoints)
		{
			const glm::dvec3 relative = star.position - view.camera;
			const double distance2 = glm::dot(relative, relative);
			const double radius2 = (double)star.radius * star.radius;
			if (distance2 >= flareReach * flareReach * star.luminosity && radius2 <= distance2 * pixelAngle2 * STAR_CLOSE_UP_START * STAR_CLOSE_UP_START)
				continue;

			StarCloseUp closeUp;
			closeUp.star = &star;
			closeUp.distance = std::max(std::sqrt(distance2), 1e-30);
			const double equivalentAU = closeUp.distance * AU_PER_PC / std::sqrt(std::max((double)star.luminosity, 1e-12));
			closeUp.flare = (float)SmoothStep(STAR_FLARE_START, STAR_FLARE_END, equivalentAU);
			closeUp.disc = (float)SmoothStep(STAR_CLOSE_UP_START, STAR_CLOSE_UP_END, star.radius / closeUp.distance / pixelAngle);
			// (Without flares, its point stays until its disc shows, as the stars' did before)
			closeUp.hidden = std::max(closeUp.flare * std::min(starRenderer->flareIntensity, 1.0f), closeUp.disc);
			starCloseUps.push_back(closeUp);
		}

		// The brightest few (as seen from here), then furthest first, so the nearer are drawn over them
		auto Brightness = [](const StarCloseUp& closeUp) { return closeUp.star->luminosity / (closeUp.distance * closeUp.distance); };
		std::sort(starCloseUps.begin(), starCloseUps.end(), [&](const StarCloseUp& a, const StarCloseUp& b) {
			return std::max(a.flare, a.disc) != std::max(b.flare, b.disc) ? std::max(a.flare, a.disc) > std::max(b.flare, b.disc)
																		   : Brightness(a) > Brightness(b);
		});
		if (starCloseUps.size() > MAX_STAR_CLOSE_UPS)
			starCloseUps.resize(MAX_STAR_CLOSE_UPS);
		std::sort(starCloseUps.begin(), starCloseUps.end(), [](const StarCloseUp& a, const StarCloseUp& b) { return a.distance > b.distance; });
	}

	const UniverseRenderer::StarPoint* UniverseRenderer::FindStarAt(const glm::dvec3& centre) const
	{
		for (const StarPoint& star : starPoints)
		{
			const glm::dvec3 relative = star.position - centre;
			if (glm::dot(relative, relative) < (double)star.radius * star.radius)
				return &star;
		}
		return nullptr;
	}

	const UniverseRenderer::Feature* UniverseRenderer::FindFeature(const std::vector<Feature>& features, const UniverseView& view,
																   const float pixelAngle, float& radiusPixels)
	{
		const Feature* largest = nullptr;
		radiusPixels = 0.0f;
		for (const Feature& feature : features)
		{
			const glm::dvec3 relative = feature.position - view.camera;
			const double distance = std::max(glm::length(relative), 1e-9);
			// (In front of the camera, or around it)
			if (glm::dot(glm::dvec3(view.rotation * glm::vec3(relative / distance)), glm::dvec3(0.0, 0.0, -1.0)) < 0.0 && distance > feature.radius)
				continue;
			// (Or out of its reach)
			if (feature.reach > 0.0 && distance >= feature.reach)
				continue;
			const float pixels = (float)(feature.radius / distance / pixelAngle);
			if (pixels > radiusPixels)
			{
				radiusPixels = pixels;
				largest = &feature;
			}
		}
		return largest;
	}

	float UniverseRenderer::ReachPresence(const Feature& feature, const UniverseView& view)
	{
		if (feature.reach <= 0.0)
			return 1.0f;
		return (float)(1.0 - SmoothStep(CLOSE_UP_REACH_FULL * feature.reach, feature.reach, glm::distance(feature.position, view.camera)));
	}

	bool UniverseRenderer::IsInNebulaRegion(const Feature& nebula, const glm::dvec3& position)
	{
		// Mirrors ShownNebula in Shaders/Include/Universe.glsl
		const glm::dvec3 direction = glm::normalize(nebula.position);
		const glm::dvec3 relative = position - nebula.position;
		const double along = glm::dot(relative, direction);
		return glm::length(relative - along * direction) <= nebula.hideRadius && std::abs(along) <= nebula.hideDepth;
	}

	double UniverseRenderer::GetMinZoom(const glm::dvec3& centre) const
	{
		const CompactPoint* point = showCloseUps ? FindCompactAt(centre) : nullptr;
		if (point != nullptr)
			return (point->blackHole ? BLACK_HOLE_MIN_ZOOM : NEUTRON_STAR_MIN_ZOOM) * point->schwarzschildRadius;
		// Outside a star the camera is centred on
		const StarPoint* star = showCloseUps && showStars ? FindStarAt(centre) : nullptr;
		return star != nullptr ? STAR_MIN_ZOOM * star->radius : 0.0;
	}

	double UniverseRenderer::GetLandmarkZoom(const CatalogueLandmark& landmark) const
	{
		const CompactPoint* point = showCloseUps && landmark.radius <= 0.0f && landmark.kind != CatalogueKind::Star ? FindCompactAt(landmark.position) : nullptr;
		if (point == nullptr)
			return 0.0;
		return point->viewZoom * point->schwarzschildRadius;
	}

	UniverseRenderer::~UniverseRenderer() = default;

	float UniverseRenderer::GetProminence(const CatalogueLandmark& landmark, const UniverseView& view, const float pixelAngle, const bool picking) const
	{
		// The light (after the exposure, as the shaders' points) and size (pixels) to be labelled,
		// or picked: about the faintest point that shows, and a sprite a few pixels across
		const float LABEL_LIGHT = picking ? 0.02f : 0.5f;
		const float LABEL_RADIUS = picking ? 1.5f : 4.0f;
		const double zoom = view.zoom;
		const double distance = std::max(glm::distance(landmark.position, view.camera), 1e-9);
		const float radiusPixels = (float)(landmark.radius / distance / pixelAngle);
		// Hidden behind a star shown close up (not counting the star itself)
		for (const StarCloseUp& closeUp : starCloseUps)
		{
			const StarPoint& star = *closeUp.star;
			if (closeUp.hidden <= 0.5f)
				continue;
			const glm::dvec3 toStar = star.position - view.camera;
			const double starDistance = glm::length(toStar);
			const glm::dvec3 toLandmark = (landmark.position - view.camera) / distance;
			const double across = glm::length(glm::cross(toLandmark, toStar));
			if (distance > starDistance + star.radius && glm::dot(toLandmark, toStar) > 0.0 && across < star.radius)
				return -1.0f;
		}
		switch (landmark.kind)
		{
		case CatalogueKind::Star:
		{
			if (!showStars)
				return -1.0f;
			const double gain = zoomGain ? std::min(std::pow(std::max(zoom / STAR_GAIN_ZOOM, 1.0), 2.0), MAX_STAR_GAIN) : 1.0;
			const double shown = 1.0 - SmoothStep(STAR_FADE_START, STAR_FADE_END, glm::length(view.camera));
			const double light = landmark.luminosity / (distance * distance) / 0.855 * starBrightness * gain * shown * exposure;
			if (light < LABEL_LIGHT)
				return -1.0f;
			// Those known only by a designation after those with proper names (their priority is
			// lowered for it: see LoadStars in Catalogue.cpp)
			const float designated = landmark.priority - std::log10(std::max(landmark.luminosity, 1e-4f));
			return std::max((float)std::log10(light / LABEL_LIGHT) + 0.01f + 0.5f * designated, 0.0f);
		}
		case CatalogueKind::Galaxy:
		{
			if (!showGalaxies)
				return -1.0f;
			const double gain = zoomGain ? std::min(std::pow(std::max(zoom / GALAXY_GAIN_ZOOM, 1.0), 2.0), MAX_GALAXY_GAIN) : 1.0;
			const double light = landmark.luminosity / (distance * distance) / 0.855 * GALAXY_SURFACE_GAIN * galaxyBrightness * gain * exposure;
			// Large enough to see, or bright and well known (with a common name: see the priority in
			// Catalogue.cpp's FinishGalaxy)
			const bool wellKnown = landmark.priority - (std::log10(std::max(landmark.luminosity, 1.0f)) - 6.0f) >= 2.5f;
			// (For picking, any that shows, and the well known ones however faint)
			if (radiusPixels < LABEL_RADIUS && (picking ? light < LABEL_LIGHT && !wellKnown : light < LABEL_LIGHT || !wellKnown))
				return -1.0f;
			return landmark.priority + (float)std::log10(std::max(light, 1e-3)) * 0.5f + std::log10(std::max(radiusPixels, 0.1f));
		}
		case CatalogueKind::PlanetarySystem:
		{
			// Labelled near enough to see its orbits (its radius is its widest orbit's), and picked
			// from afar too (its star is there)
			if (!showExoplanets)
				return -1.0f;
			if (picking)
				return landmark.priority;
			if (distance > 200.0 * landmark.radius)
				return -1.0f;
			return landmark.priority + std::log10(std::max(radiusPixels, 0.1f));
		}
		case CatalogueKind::OpenCluster:
		case CatalogueKind::GlobularCluster:
		{
			if (!showClusters)
				return -1.0f;
			const double gain = zoomGain ? std::min(std::pow(std::max(zoom / STAR_GAIN_ZOOM, 1.0), 2.0), MAX_STAR_GAIN) : 1.0;
			const double light = landmark.luminosity / (distance * distance) / 0.855 * clusterBrightness * gain * exposure;
			// Bright enough to see, or large enough, or (for picking) well known (with a common name or
			// a Messier number: see the priorities in Catalogue.cpp's LoadStarClusters)
			const bool known = landmark.priority >= 2.0f;
			if (radiusPixels < LABEL_RADIUS && light < LABEL_LIGHT && !(picking && known))
				return -1.0f;
			return landmark.priority + (float)std::log10(std::max(light, 1e-3)) * 0.3f + std::log10(std::max(radiusPixels, 0.1f));
		}
		case CatalogueKind::PlanetaryNebula:
		case CatalogueKind::HIIRegion:
		case CatalogueKind::SupernovaRemnant:
		{
			if (!showNebulae)
				return -1.0f;
			// Parts of the nebula shown close up (other than itself) are drawn by it, and left unlabelled
			if (hiddenNebula != nullptr && hiddenNebulaPresence > 0.5f && IsInNebulaRegion(*hiddenNebula, landmark.position) &&
				glm::distance(landmark.position, hiddenNebula->position) > 1e-3)
				return -1.0f;
			// Large enough to see, or a well known one marked while the galaxy is in view
			// (Any marked one, for picking)
			const bool marked = (landmark.priority >= 2.0f || picking) && zoom >= NEBULA_MARKER_ZOOM_START && (distance < 3.0 * zoom || picking);
			// For picking, also one bright enough to show as a point, and the well known ones (with
			// common names: see the priority in Catalogue.cpp's LoadNebulae) wherever they are: from
			// the solar system most are far too small to see, but where they are is known
			const bool known = landmark.priority - std::log10(std::max(landmark.radius, 1e-6f)) >= 2.5f;
			const double light = landmark.luminosity / (distance * distance) / 0.855 * NEBULA_SURFACE_GAIN * nebulaBrightness * exposure;
			if (radiusPixels < LABEL_RADIUS && !marked && !(picking && (known || light >= LABEL_LIGHT)))
				return -1.0f;
			return landmark.priority + std::log10(std::max(radiusPixels, 0.1f));
		}
		default:
		{
			const bool blackHole = landmark.kind == CatalogueKind::BlackHole;
			// Picked wherever their markers show, and the notable ones (Sagittarius A*, the stellar
			// black holes, and the pulsars with names or in supernova remnants: see their priorities in
			// Catalogue.cpp) at any closer zoom too, such as from the solar system
			const bool notable = picking && landmark.priority >= -1.5f;
			if (!(blackHole ? showBlackHoles : showNeutronStars) || zoom > MARKER_FADE_START ||
				(zoom < (picking ? MARKER_ZOOM_START : MARKER_ZOOM_END) && !notable))
				return -1.0f;
			// Sagittarius A* while the galaxy is in view; the others when near the camera's centre
			const double reach = landmark.priority >= 10.0f ? 100.0 : landmark.priority >= -1.0f ? 2.0 : 0.7;
			if (distance > reach * zoom && !picking)
				return -1.0f;
			const float prominence = landmark.priority - (float)std::log10(distance / zoom);
			return picking ? std::max(prominence, 0.0f) : prominence;
		}
		}
	}

	void UniverseRenderer::RenderMilkyWay(DH::CommandList& cmd, const DH::Framebuffer& scene, const UniverseView& view, const float pixelAngle)
	{
		// The camera in the galaxy's axes, in parsecs from the render origin
		const glm::dmat3 worldToGalaxy = glm::transpose(galaxyToWorld);
		const glm::vec3 camera(worldToGalaxy * (view.camera - view.origin));
		const glm::vec3 centre(worldToGalaxy * (GetGalacticCentre() - view.origin));
		const glm::mat3 rotation = view.rotation * glm::mat3(galaxyToWorld);
		glm::mat4 viewMatrix(rotation);
		viewMatrix = viewMatrix * glm::translate(glm::mat4(1.0f), -camera);

		const float aspect = (float)scene.GetWidth() / (float)std::max<size_t>(scene.GetHeight(), 1);
		const float nearPlane = std::max(GALAXY_NEAR_FRACTION * view.zoom, 1e-6f);
		const float farPlane = glm::length(camera - centre) + GALAXY_EXTENT;
		const glm::mat4 projection = glm::perspective(view.fieldOfView, aspect, nearPlane, farPlane);

		FrameUniforms frame{};
		frame.viewProjection = projection * viewMatrix;
		frame.view = viewMatrix;
		frame.projection = projection;
		frame.cameraPosition = glm::vec4(camera, 1.0f);
		frame.cameraCentre = glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
		galaxyFrameBuffer->Update(&frame, sizeof(frame));

		// The model's own stars are cleared around the Sun while the camera is near enough to see
		// the real ones
		const double sunDistance = glm::length(view.camera);
		GalaxyView galaxyView;
		galaxyView.centre = centre;
		galaxyView.pixelAngle = pixelAngle;
		galaxyView.holeCentre = glm::vec3(worldToGalaxy * -GetGalacticCentre());
		const float leftSun = (float)SmoothStep(STAR_FADE_START, STAR_FADE_END, sunDistance);
		galaxyView.holeRadius = LOCAL_HOLE_RADIUS * (1.0f - leftSun);
		// The catalogue's H II regions in the model take over from their sprites as the stars do
		galaxyView.fixedNebulae = leftSun;
		galaxyView.cacheGlow = cacheMilkyWay;
		galaxyView.camera = camera;
		galaxyView.frame = &frame;
		milkyWay->RenderLayers(cmd, scene.GetWidth(), scene.GetHeight(), galaxyView);
	}

	void UniverseRenderer::MoveStars(const double days)
	{
		const double years = YearsSinceJ2000(days);
		if (std::abs(years - starYears) < STAR_MOTION_STEP)
			return;
		starYears = years;
		for (StarPoint& star : starPoints)
			star.position = star.base + glm::dvec3(star.velocity) * years;
	}

	void UniverseRenderer::Render(DH::CommandList& cmd, DH::Framebuffer& target, const UniverseView& view)
	{
		MoveStars(view.days);
		DH::Framebuffer& scene = compositor.GetSceneTarget(target.GetWidth(), target.GetHeight(), 1.0f);
		const float aspect = (float)scene.GetWidth() / (float)std::max<size_t>(scene.GetHeight(), 1);
		// In points: what is sized in pixels (points of light, markers, when to show close-ups) looks the
		// same at any pixel scale (see DisplaySettings::pixelScale)
		const float pixelScale = GetDisplaySettings().pixelScale;
		const float pixelAngle = 2.0f * std::tan(0.5f * view.fieldOfView) / std::max((float)scene.GetHeight() / pixelScale, 1.0f);
		// The target's own, for the ray-marched close-ups (which pick their own resolution)
		const float targetPixelAngle = pixelAngle / pixelScale;

		// The close-ups shown, and how far each has faded in
		float galaxyPixels = 0.0f, nebulaPixels = 0.0f;
		const Feature* galaxy = showCloseUps && showGalaxies ? FindFeature(galaxyFeatures, view, pixelAngle, galaxyPixels) : nullptr;
		if (showCloseUps && showGalaxies)
		{
			float genericPixels = 0.0f;
			const Feature* generic = FindFeature(genericGalaxyFeatures, view, pixelAngle, genericPixels);
			if (generic != nullptr && genericPixels > galaxyPixels)
			{
				galaxy = generic;
				galaxyPixels = genericPixels;
			}
		}
		const Feature* nebula = showCloseUps && showNebulae ? FindFeature(nebulaFeatures, view, pixelAngle, nebulaPixels) : nullptr;
		if (showCloseUps && showNebulae)
		{
			float genericPixels = 0.0f;
			const Feature* generic = FindFeature(genericNebulaFeatures, view, pixelAngle, genericPixels);
			if (generic != nullptr && genericPixels > nebulaPixels)
			{
				nebula = generic;
				nebulaPixels = genericPixels;
			}
		}
		CloseUps closeUps;
		closeUps.galaxy = galaxy;
		hiddenNebula = nebula;
		closeUps.galaxyPresence = galaxy != nullptr ? (float)SmoothStep(GALAXY_CLOSE_UP_START, GALAXY_CLOSE_UP_END, galaxyPixels) * ReachPresence(*galaxy, view) : 0.0f;
		closeUps.nebula = nebula;
		closeUps.nebulaPresence = nebula != nullptr ? (float)SmoothStep(NEBULA_CLOSE_UP_START, NEBULA_CLOSE_UP_END, nebulaPixels) * ReachPresence(*nebula, view) : 0.0f;
		hiddenNebulaPresence = closeUps.nebulaPresence;
		const CompactPoint* compact = showCloseUps ? FindCompactAt(view.origin) : nullptr;
		if (compact != nullptr && !(compact->blackHole ? showBlackHoles : showNeutronStars))
			compact = nullptr;
		closeUps.compact = compact;
		closeUps.compactPresence = compact != nullptr
									   ? (float)SmoothStep(compact->closeUpZoom, 0.5 * compact->closeUpZoom, view.zoom / compact->schwarzschildRadius)
									   : 0.0f;
		FindStarCloseUps(view, pixelAngle);

		// The universe (unless a black hole or neutron star close up hides all of it)
		if (closeUps.compactPresence < 1.0f)
		{
			RenderScene(cmd, scene, view, pixelAngle, aspect, closeUps);
			{
				const GpuScope scope(cmd, "Universe bloom");
				compositor.Composite(cmd, target, exposure, bloom);
			}

			// The stars close up, over their points
			if (!starCloseUps.empty())
			{
				const GpuScope scope(cmd, "Stars close up");
				for (size_t i = 0; i < starCloseUps.size(); i++)
					RenderStarCloseUp(cmd, target, view, starCloseUps[i], starFrames[i], aspect);
			}

			// The planetary system nearest the camera, in AU about its star
			if (showExoplanets && exoplanets != nullptr)
			{
				exoplanets->Update(view.camera, view.days);
				if (const PlanetarySystemEntry* system = exoplanets->GetShown(); system != nullptr && exoplanets->GetPresence() > 0.0f)
				{
					UpdateLocalFrame(exoplanetFrame, view, glm::dmat3(1.0), system->position, 1.0 / AU_PER_PC, (float)(4.0 * exoplanets->GetExtent()),
									 aspect, view.times, glm::vec4(view.starExposure, 0.0f, 0.0f, 0.0f));
					const GpuScope scope(cmd, "Exoplanets");
					exoplanets->Render(cmd, target, *exoplanetFrame.group, (float)target.GetHeight() / pixelScale, (float)std::fmod(view.time, 100000.0));
				}
			}
		}

		// The nebula's light over it (its own background stars left out: the universe has them)
		if (closeUps.nebulaPresence > 0.0f && closeUps.compactPresence < 1.0f)
		{
			if (featuredNebula == nullptr || featuredNebulaPreset != nebula->preset)
			{
				SceneContext nebulaContext = context;
				nebulaContext.frameGroup = featuredNebulaFrame.group;
				const NebulaParameters parameters = nebula->preset >= 0 ? GetNebulaPreset((NebulaType)nebula->preset).parameters
																		: GenericNebulaParameters(genericNebulae[(size_t)(GENERIC_NEBULA - nebula->preset)]);
				featuredNebula = umake<NebulaRenderer>(nebulaContext, parameters);
				featuredNebulaPreset = nebula->preset;
			}
			featuredNebula->parameters.starFieldBrightness = 0.0f;
			featuredNebula->compositeMode = CompositeMode::Over;
			featuredNebula->opacity = closeUps.nebulaPresence * nebulaBrightness;
			UpdateLocalFrame(featuredNebulaFrame, view, nebula->modelToWorld, nebula->position, 1.0, 3.0f * nebula->radius, aspect);
			featuredNebula->Update(view.deltaTime);
			const GpuScope scope(cmd, "Nebula close up");
			featuredNebula->Render(cmd, target, NebulaView{ glm::vec3(0.0f), targetPixelAngle, &featuredNebulaFrame.uniforms });
		}

		// The black hole or neutron star, fading in over everything (with its own sky, bent by it)
		if (closeUps.compactPresence > 0.0f)
		{
			// Drawn as its kind of system (a radio pulsar alone, a black hole feeding on its
			// companion, ...), with its own mass and spin
			if (compactCloseUp == nullptr || compactCloseUpPoint != compact)
			{
				const CompactObjectParameters parameters = CompactParameters((CompactSystemType)compact->system, compact->mass, compact->spinPeriod);
				if (compactCloseUp == nullptr)
				{
					SceneContext compactContext = context;
					compactContext.frameGroup = compactFrame.group;
					compactCloseUp = umake<CompactObjectRenderer>(compactContext, parameters);
				}
				compactCloseUp->parameters = parameters;
				compactCloseUp->ResetOrbits();
			}
			compactCloseUpPoint = compact;
			compactCloseUp->compositeMode = closeUps.compactPresence < 1.0f ? CompositeMode::Blend : CompositeMode::Replace;
			compactCloseUp->opacity = closeUps.compactPresence;
			// Centred on it exactly (its position is only as precise as a double far from the Sun)
			const glm::dvec3 centre = glm::distance(view.origin, compact->position) < 5.0 * compact->schwarzschildRadius ? view.origin : compact->position;
			UpdateLocalFrame(compactFrame, view, galaxyToWorld, centre, compact->schwarzschildRadius, 2000.0f, aspect);
			compactCloseUp->Update(view.deltaTime);
			const GpuScope scope(cmd, "Black hole or neutron star close up");
			compactCloseUp->Render(cmd, target, CompactObjectView{ glm::vec3(0.0f), targetPixelAngle, &compactFrame.uniforms });
		}
	}

	void UniverseRenderer::RenderStarCloseUp(DH::CommandList& cmd, DH::Framebuffer& target, const UniverseView& view, const StarCloseUp& closeUp,
											 LocalFrame& frame, const float aspect)
	{
		const StarPoint& star = *closeUp.star;
		const float presence = std::max(closeUp.flare, closeUp.disc);
		if (presence <= 0.0f)
			return;

		// In solar radii around the star, with the solar system's animation times and exposure
		const float radius = (float)(star.radius / SOLAR_RADIUS_PC);
		UpdateLocalFrame(frame, view, glm::dmat3(1.0), star.position, SOLAR_RADIUS_PC, CORONA_EXTENT * radius, aspect, view.times,
						 glm::vec4(view.starExposure, 0.0f, 0.0f, 0.0f));

		// Each star turned its own way, so their surfaces differ
		const glm::dvec3 seed = glm::fract(star.position * glm::dvec3(12.9898, 78.233, 37.719));
		const glm::mat4 transform = glm::rotate(glm::mat4(1.0f), (float)(seed.x * 6.2831853), glm::normalize(glm::vec3(seed) + glm::vec3(0.1f))) *
									glm::scale(glm::mat4(1.0f), glm::vec3(radius));

		DH::RenderPassDesc pass;
		pass.target = &target;
		pass.colourLoadOp = DH::LoadOp::Load;
		cmd.BeginRenderPass(pass);
		cmd.BindGroup(0, *frame.group);
		starRenderer->RenderCloseUp(cmd, transform, star.temperature, radius, presence);

		// Its flare over it (as the Sun's, for the distance at which the Sun looks as bright), on
		// its disc on screen in view units (half the viewport's height)
		const glm::vec3 toStar((star.position - view.camera) / closeUp.distance);
		const glm::mat4 projection = glm::perspective(view.fieldOfView, aspect, 1.0f, 2.0f);
		const glm::vec4 clip = projection * glm::vec4(view.rotation * toStar, 1.0f);
		if (clip.w > 0.0f)
		{
			const glm::vec2 centre(clip.x / clip.w * aspect, clip.y / clip.w);
			const float discRadius = (float)(star.radius / closeUp.distance) / clip.w * projection[1][1];
			const double distanceAU = closeUp.distance * AU_PER_PC / std::sqrt(std::max((double)star.luminosity, 1e-12));
			starRenderer->RenderFlare(cmd, centre, discRadius, aspect, 2.0f / std::max((float)target.GetHeight() / GetDisplaySettings().pixelScale, 1.0f), distanceAU,
									  star.temperature, closeUp.flare);
		}
		cmd.EndRenderPass();
	}

	void UniverseRenderer::RenderScene(DH::CommandList& cmd, DH::Framebuffer& scene, const UniverseView& view, const float pixelAngle,
									   const float aspect, const CloseUps& closeUps)
	{
		// In points, as pixelAngle
		const float pixelScale = GetDisplaySettings().pixelScale;
		const float width = (float)scene.GetWidth() / pixelScale, height = std::max((float)scene.GetHeight() / pixelScale, 1.0f);
		const glm::mat4 viewMatrix(view.rotation);
		const glm::mat4 projection = glm::perspective(view.fieldOfView, aspect, 1.0f, 2.0f);
		const double zoom = view.zoom;
		const double sunDistance = glm::length(view.camera);
		const float starGain = zoomGain ? (float)std::min(std::pow(std::max(zoom / STAR_GAIN_ZOOM, 1.0), 2.0), MAX_STAR_GAIN) : 1.0f;
		const float galaxyGain = zoomGain ? (float)std::min(std::pow(std::max(zoom / GALAXY_GAIN_ZOOM, 1.0), 2.0), MAX_GALAXY_GAIN) : 1.0f;
		const float starsShown = showStars ? (float)(1.0 - SmoothStep(STAR_FADE_START, STAR_FADE_END, sunDistance)) : 0.0f;
		const float fade = (float)(1.0 - SmoothStep(MARKER_FADE_START, MARKER_FADE_END, zoom));
		const float markers = (float)SmoothStep(MARKER_ZOOM_START, MARKER_ZOOM_END, zoom) * fade * markerBrightness;
		const float nebulaMarkers = (float)SmoothStep(NEBULA_MARKER_ZOOM_START, NEBULA_MARKER_ZOOM_END, zoom) * fade * markerBrightness * NEBULA_MARKER;

		UniverseUniforms uniforms{};
		uniforms.viewProjection = projection * viewMatrix;
		uniforms.view = viewMatrix;
		Split(view.camera, uniforms.cameraHigh, uniforms.cameraLow);
		uniforms.viewport = glm::vec4(pixelAngle, width, height, (float)std::fmod(view.time, TIME_WRAP));
		uniforms.motion = glm::vec4((float)YearsSinceJ2000(view.days), 0.0f, 0.0f, 0.0f);
		uniforms.stars = glm::vec4(starBrightness, starGain, (float)zoom, view.sunVisibility * (showStars ? 1.0f : 0.0f));
		uniforms.extended = glm::vec4(GALAXY_SURFACE_GAIN * galaxyBrightness, galaxyGain, NEBULA_SURFACE_GAIN * nebulaBrightness, nebulaMarkers);
		uniforms.markers = glm::vec4(showNeutronStars ? NEUTRON_STAR_MARKER * markers : 0.0f, showBlackHoles ? BLACK_HOLE_MARKER * markers : 0.0f,
									 starsShown, exposure);
		// The sprites and markers of what is shown close up fade out as it fades in
		// (Faster, so the last of a sprite, which may be brighter than the close-up's edge, is gone
		// as it finishes)
		auto Hidden = [](const glm::dvec3& position, const float presence)
		{
			const float shown = std::max(1.0f - 1.5f * presence, 0.0f);
			return glm::vec4(glm::vec3(position), shown * shown);
		};
		uniforms.hiddenGalaxy = closeUps.galaxy != nullptr ? Hidden(closeUps.galaxy->position, closeUps.galaxyPresence) : glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
		uniforms.hiddenNebula = closeUps.nebula != nullptr ? Hidden(closeUps.nebula->position, closeUps.nebulaPresence) : glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
		uniforms.hiddenPoint = closeUps.compact != nullptr ? Hidden(closeUps.compact->position, closeUps.compactPresence) : glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
		// (The stars' points cross fade with their flares, as the Sun's does)
		for (size_t i = 0; i < MAX_STAR_CLOSE_UPS; i++)
			uniforms.hiddenStars[i] = i < starCloseUps.size() ? glm::vec4(glm::vec3(starCloseUps[i].star->base), 1.0f - starCloseUps[i].hidden)
															  : glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
		// The Milky Way: the galaxy model while it is large enough on screen, otherwise its sprite
		// (the model's stars would pile up in a few pixels)
		const double milkyWayPixels = MILKY_WAY_RADIUS / std::max(glm::distance(view.camera, GetGalacticCentre()), 1.0) / pixelAngle;
		const float milkyWayPresence = showMilkyWay ? (float)SmoothStep(MILKY_WAY_SPRITE_START, MILKY_WAY_SPRITE_END, milkyWayPixels) : 0.0f;
		uniforms.hiddenMilkyWay = Hidden(GetGalacticCentre(), milkyWayPresence);
		uniforms.hiddenNebulaRegion = closeUps.nebula != nullptr ? glm::vec4(closeUps.nebula->hideRadius, (float)closeUps.nebula->hideDepth, 0.0f, 0.0f)
																 : glm::vec4(0.0f);

		// The globular cluster nearest the camera (in its radii), close up if near enough
		closeUpGlobular = nullptr;
		globularPresence = 0.0f;
		if (showClusters)
		{
			double nearest = CLUSTER_CLOSE_UP_START;
			for (const GlobularPoint& globular : globulars)
			{
				const double radii = glm::distance(view.camera, globular.position) / globular.radius;
				if (radii < nearest)
				{
					nearest = radii;
					closeUpGlobular = &globular;
				}
			}
			if (closeUpGlobular != nullptr)
				globularPresence = (float)(1.0 - SmoothStep(CLUSTER_CLOSE_UP_END, CLUSTER_CLOSE_UP_START, nearest));
		}
		const float clustersShown = showClusters ? clusterBrightness * fade : 0.0f;
		uniforms.clusters = glm::vec4(CLUSTER_SURFACE_GAIN * clustersShown, CLUSTER_POINT_GAIN * clustersShown * starGain, 0.0f, 0.0f);
		uniforms.hiddenCluster = closeUpGlobular != nullptr ? glm::vec4(glm::vec3(closeUpGlobular->position), 1.0f - globularPresence)
															: glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
		uniformBuffer->Update(&uniforms, sizeof(uniforms));

		if (milkyWayPresence > 0.0f)
		{
			const GpuScope scope(cmd, "Milky Way");
			RenderMilkyWay(cmd, scene, view, pixelAngle);
		}

		// The galaxy close up: the galaxy model with its preset, turned as it is seen from the Sun
		if (closeUps.galaxyPresence > 0.0f)
		{
			const Feature& galaxy = *closeUps.galaxy;
			if (featuredGalaxy == nullptr || featuredGalaxyPreset != galaxy.preset)
			{
				SceneContext galaxyContext = context;
				galaxyContext.frameGroup = featuredGalaxyFrame.group;
				const GalaxyParameters parameters = galaxy.preset >= 0 ? GetGalaxyPreset((GalaxyType)galaxy.preset).parameters
																		: GenericGalaxyParameters(genericGalaxies[(size_t)(GENERIC_GALAXY - galaxy.preset)]);
				featuredGalaxy = umake<GalaxyRenderer>(galaxyContext, parameters);
				featuredGalaxyPreset = galaxy.preset;
			}
			UpdateLocalFrame(featuredGalaxyFrame, view, galaxy.modelToWorld, galaxy.position, 1.0, std::max(GALAXY_EXTENT, 3.0f * galaxy.radius), aspect);
			GalaxyView galaxyView;
			galaxyView.pixelAngle = pixelAngle;
			const GpuScope scope(cmd, "Galaxy close up");
			featuredGalaxy->RenderLayers(cmd, scene.GetWidth(), scene.GetHeight(), galaxyView);
		}

		DH::RenderPassDesc pass;
		pass.target = &scene;
		pass.clearColour = glm::vec4(0.0f);
		pass.depthLoadOp = DH::LoadOp::DontCare;
		const GpuScope scope(cmd, "Stars, nebulae and galaxies");
		cmd.BeginRenderPass(pass);

		if (milkyWayPresence > 0.0f)
		{
			const float inside = (float)(INSIDE_GLOW + (1.0 - INSIDE_GLOW) * SmoothStep(INSIDE_GLOW_ZOOM_START, INSIDE_GLOW_ZOOM_END, zoom)) *
							   glm::mix(solarSystemMilkyWay, 1.0f, view.sunVisibility);
			milkyWay->AddTo(cmd, milkyWayPresence * inside * milkyWayBrightness * MILKY_WAY_SCALE * milkyWay->parameters.brightness / std::max(exposure, 1e-3f));
		}
		if (closeUps.galaxyPresence > 0.0f)
			featuredGalaxy->AddTo(cmd, closeUps.galaxyPresence * galaxyBrightness * featuredGalaxy->parameters.brightness / std::max(exposure, 1e-3f));

		auto Draw = [&](DH::GraphicsPipeline& pipeline, DH::Buffer& instances, const size_t count, const Pass which)
		{
			if (count == 0)
				return;
			cmd.BindPipeline(pipeline);
			cmd.BindGroup(0, *universeGroup);
			cmd.BindVertexBuffer(1, instances);
			cmd.PushConstants(UniversePushConstants{ glm::vec4((float)which, 0.0f, 0.0f, 0.0f) });
			quadMesh->Draw(cmd, (uint32_t)count);
		};
		if (showGalaxies && galaxyBuffer != nullptr)
		{
			Draw(*spritePipeline, *galaxyBuffer, galaxyCount, Pass::GalaxyDiscs);
			Draw(*spritePipeline, *galaxyBuffer, galaxyCount, Pass::GalaxySpheroids);
			Draw(*spritePipeline, *galaxyBuffer, galaxyCount, Pass::GalaxyPoints);
		}
		if (showNebulae && nebulaBuffer != nullptr)
		{
			Draw(*spritePipeline, *nebulaBuffer, nebulaCount, Pass::NebulaSprites);
			Draw(*spritePipeline, *nebulaBuffer, nebulaCount, Pass::NebulaPoints);
		}
		if (showClusters && clusterBuffer != nullptr)
		{
			Draw(*clusterPipeline, *clusterBuffer, clusterCount, Pass::ClusterSprites);
			Draw(*clusterPipeline, *clusterBuffer, clusterCount, Pass::ClusterPoints);
		}
		// The globular close up: its brighter stars in 3D, over its glow
		if (closeUpGlobular != nullptr && globularPresence > 0.0f)
		{
			ClusterStarPushConstants constants{ glm::vec4(0.0f, 0.0f, 0.0f, closeUpGlobular->radius),
												glm::vec4(0.0f, 0.0f, 0.0f, closeUpGlobular->luminosity * CLUSTER_STAR_SHARE * clusterBrightness * 2.0f),
												glm::vec4(closeUpGlobular->colour, globularPresence) };
			Split(closeUpGlobular->position, constants.high, constants.low);
			cmd.BindPipeline(*clusterStarPipeline);
			cmd.BindGroup(0, *universeGroup);
			cmd.BindVertexBuffer(1, *clusterStarBuffer);
			cmd.PushConstants(constants);
			quadMesh->Draw(cmd, (uint32_t)clusterStarCount);
		}
		// Stars (and the Sun) and the compact sources
		Draw(*pointPipeline, *pointBuffer, starCount + compactCount + 1, Pass::Points);
		cmd.EndRenderPass();
	}
}
