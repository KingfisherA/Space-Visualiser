#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

#include "Dahlia/Graphics/GPUMesh.h"
#include "Dahlia/Utilities/Memory.h"
#include "SV/Atmosphere/Atmosphere.hpp"
#include "SV/Graphics/AsyncTexture.hpp"
#include "SV/Graphics/ModalPipeline.hpp"
#include "CelestrialBody.hpp"
#include "JupiterClouds.hpp"

namespace DH
{
	class BindGroup;
	class Buffer;
	class BindGroupLayout;
	class CommandList;
}

namespace SV
{
#pragma region Planets

	// A ring system's extent in the planet's equatorial plane, in equatorial radii (see
	// SV/Universe/Rings.hpp for the maps)
	struct PlanetRings
	{
		// The ring map (macroscopic particles) spans innerRadius to outerRadius
		float innerRadius = 0.0f;
		float outerRadius = 0.0f;
		// The dust map spans the planet's centre to dustOuterRadius; the dust starts at dustInnerRadius
		float dustInnerRadius = 0.0f;
		float dustOuterRadius = 0.0f;
	};

	// A planet's aurorae: an oval around each magnetic pole, in a shell of the upper atmosphere
	// (Shaders/Include/Aurora.glsl). Angles in radians, heights in equatorial radii above the surface.
	struct AuroraParameters
	{
		float strength = 0.0f;        // 0 for none
		float magneticTilt = 0.0f;    // Of the magnetic pole from the rotation axis
		float magneticLongitude = 0.0f; // Of the north magnetic pole, on the surface map (-pi to pi)
		float ovalColatitude = 0.0f;  // Of the ovals, from the magnetic poles
		float ovalWidth = 0.0f;
		float baseHeight = 0.0f;      // Of the curtains' lower edge
		float thickness = 0.0f;       // From their lower edge to their tops
		glm::vec3 lowColour{ 0.0f };  // Emission at the curtains' lower edge and at their tops
		glm::vec3 highColour{ 0.0f };
		// How much the solar wind shapes the ovals (0 to 1): pushes them to the night side, smaller and
		// fainter at noon and widest and brightest at midnight (1 for Earth; a giant planet's main
		// ovals are driven mostly from within)
		float dayNightAsymmetry = 0.0f;
		float fringe = 0.0f;          // Strength of the purple fringe along the curtains' lower edge
	};

	// A planet's size is its scale (world units per equatorial radius, the same on every axis); its
	// shape is fixed by the polar ratio
	class Planet : public CelestrialBody
	{
	public:
		Planet(const double massIn, const sRef<SV::Atmosphere::IAtmosphere>& atmoIn) :
			CelestrialBody(CelestrialBodyType::Planet, massIn), planetAtmo(atmoIn) {}

		// Any map may be nullptr: a planet without a diffuse map is drawn black
		[[nodiscard]] const sRef<AsyncTexture>& GetDiffuseMap() const noexcept { return diffuseMap; }
		[[nodiscard]] const sRef<AsyncTexture>& GetSpecularMap() const noexcept { return specularMap; }
		[[nodiscard]] const sRef<AsyncTexture>& GetCloudsMap() const noexcept { return cloudsMap; }
		[[nodiscard]] const sRef<AsyncTexture>& GetNightMap() const noexcept { return nightMap; }
		// Lit surfaces: the relief, as the surface normal in the local east, north, up frame
		// (Tools/Textures/make_normal_maps.py)
		[[nodiscard]] const sRef<AsyncTexture>& GetNormalMap() const noexcept { return normalMap; }
		// Planets with a ring map or a dust map are drawn with rings (spanning GetRings). Rings in the
		// ring map also shadow the surface.
		[[nodiscard]] const sRef<AsyncTexture>& GetRingMap() const noexcept { return ringMap; }
		[[nodiscard]] const sRef<AsyncTexture>& GetDustMap() const noexcept { return dustMap; }
		[[nodiscard]] const PlanetRings& GetRings() const noexcept { return rings; }

		[[nodiscard]] const sRef<SV::Atmosphere::IAtmosphere>& GetAtmosphere() const noexcept { return planetAtmo; }

		// Polar radius / equatorial radius: 1 for a sphere, less for an oblate spheroid
		[[nodiscard]] float GetPolarRatio() const noexcept { return polarRatio; }
		// Its spin, as the IAU gives it: its north pole, and its prime meridian's angle
		// W = primeMeridian + rate * d (degrees, d in days since J2000.0 TDB; a negative rate is
		// retrograde), measured eastwards around its equator from `node`, where the equator rises
		// through the ICRF's (at the pole's right ascension + 90 degrees). Directions in world axes.
		void SetSpin(const glm::dvec3& pole, const glm::dvec3& node, double primeMeridian, double rate);
		// Its axis' precession: the pole given to SetSpin (its direction at J2000.0) turns about
		// `axis` (world axes) at `rate` (degrees per day), and the node with it, staying where the
		// equator rises through the plane `reference` is the pole of (the ICRF's equator)
		void SetPrecession(const glm::dvec3& axis, const glm::dvec3& reference, double rate);
		// Turns it to where its spin has it at a time (days since J2000.0, TDB): its maps' prime
		// meridian is +Z in its space, east +X. Does nothing for a body without a spin (moons and
		// Pluto are turned by their orbits).
		void Spin(double days);
		// Lit surfaces (every body's) are shaded with the sunlight transmitted by the atmosphere
		[[nodiscard]] bool HasLitSurface() const noexcept { return litSurface; }
		// Lit surfaces: the reflectance of the brightest point of the diffuse map (a display image
		// normalised to its brightest point)
		[[nodiscard]] float GetSurfaceAlbedo() const noexcept { return surfaceAlbedo; }
		// Lit surfaces: whether the cloud tops are banded by zonal winds (Jupiter and Saturn), which
		// adds fine streaks of cloud where the diffuse map is magnified
		[[nodiscard]] bool HasBandedClouds() const noexcept { return bandedClouds; }
		// Whether its clouds can be simulated in place of its diffuse map (Jupiter: see JupiterClouds)
		[[nodiscard]] bool HasProceduralClouds() const noexcept { return proceduralClouds; }
		// Faint bands of cloud (Venus, Uranus and Neptune), and bright, high clouds (Neptune), that their
		// maps don't show: how strong each is (0 for none)
		[[nodiscard]] float GetSoftBands() const noexcept { return softBands; }
		[[nodiscard]] float GetHighClouds() const noexcept { return highClouds; }
		// How much its light is dimmed, as through a filter, for the exposure the planets are seen at (1 not to)
		[[nodiscard]] float GetBrightnessFilter() const noexcept { return brightnessFilter; }
		[[nodiscard]] const AuroraParameters& GetAurora() const noexcept { return aurora; }

	protected:
		sRef<AsyncTexture> diffuseMap;
		sRef<AsyncTexture> specularMap;
		sRef<AsyncTexture> cloudsMap;
		sRef<AsyncTexture> nightMap;
		sRef<AsyncTexture> normalMap;
		sRef<AsyncTexture> ringMap;
		sRef<AsyncTexture> dustMap;
		PlanetRings rings;

		sRef<SV::Atmosphere::IAtmosphere> planetAtmo;

		float polarRatio = 1.0f;
		bool hasSpin = false;
		glm::dvec3 spinPole{ 0.0, 1.0, 0.0 };
		glm::dvec3 spinNode{ 1.0, 0.0, 0.0 };
		double primeMeridian = 0.0; // Degrees at J2000.0
		double spinRate = 0.0;      // Degrees per day
		glm::dvec3 precessionAxis{ 0.0, 1.0, 0.0 };
		glm::dvec3 precessionReference{ 0.0, 1.0, 0.0 };
		double precessionRate = 0.0; // Degrees per day (0 for none)
		bool litSurface = false;
		bool bandedClouds = false;
		bool proceduralClouds = false;
		float softBands = 0.0f;
		float highClouds = 0.0f;
		float brightnessFilter = 1.0f;
		float surfaceAlbedo = 0.5f;
		AuroraParameters aurora;
	};

	class Mercury : public Planet
	{
	public:
		Mercury();
	};

	class Venus : public Planet
	{
	public:
		Venus();
	};

	class Earth : public Planet
	{
	public:
		Earth();
	};

	class Mars : public Planet
	{
	public:
		Mars();
	};

	class Jupiter : public Planet
	{
	public:
		Jupiter();
	};

	class Saturn : public Planet
	{
	public:
		Saturn();
	};

	class Uranus : public Planet
	{
	public:
		Uranus();
	};

	class Neptune : public Planet
	{
	public:
		Neptune();
	};

	// Pluto, the dwarf planet, mapped by New Horizons. It and its largest moon Charon keep the same
	// faces turned to each other, so it is turned to Charon (see FaceMoon) rather than spun.
	class Pluto : public Planet
	{
	public:
		Pluto();

		// Turns the prime meridian (longitude 0, which faces Charon) to Charon at `offset` from
		// Pluto, with the axis along Charon's orbit's pole (its angular momentum: Pluto's north
		// pole, by the right-hand rule the IAU uses for dwarf planets)
		void FaceMoon(const glm::dvec3& offset, const glm::dvec3& orbitPole);
	};

	// What a dwarf planet (other than Pluto) is drawn with
	struct DwarfPlanetData
	{
		double massKg = 0.0;
		glm::vec3 colour{ 1.0f }; // Its surface's colour (the brightest channel 1)
		float albedo = 0.1f;      // Geometric
		float polarRatio = 1.0f;
		// The distance (AU) its lighting is made for (those as far share an atmosphere)
		double lightingDistance = 1.0;
	};

	// A dwarf planet or large asteroid without a map of its own: airless, in its colour
	class DwarfPlanet : public Planet
	{
	public:
		explicit DwarfPlanet(const DwarfPlanetData& data);
	};

#pragma endregion

	// A 1x1 map of a colour (as a display map), shared by the bodies drawn in it
	[[nodiscard]] sRef<AsyncTexture> GetColourTexture(const glm::vec3& colour);

	// A map that need not be there (such as a relief map, made by an optional tool): nullptr,
	// without an error, if it isn't
	[[nodiscard]] sRef<AsyncTexture> LoadOptionalMap(const std::string& relativePath);

	// Draws planets: the surface with its atmosphere in one pass over a spheroid, and rings as two
	// halves (the half behind the planet before it, the half in front after).
	class PlanetRenderer final : public CelestrialRenderer<SV::Planet>
	{
	public:
		explicit PlanetRenderer(const SceneContext& context);
		~PlanetRenderer();

		// Call each frame before the scene render pass: precomputes new atmospheres and picks up
		// textures that have finished loading
		void Prepare(DH::CommandList& cmd);

		// Call each frame after Prepare, before the scene render pass: moves Jupiter's simulated clouds on
		// by `seconds`, where it is large enough in view to see them move, or frees them if not `enabled`
		// (proceduralJupiter, unless a debug hook has its say)
		void UpdateClouds(DH::CommandList& cmd, const FrameUniforms& frame, float pixelAngle, double seconds, bool enabled);

		// Planet maps that have finished loading (or failed to), and how many there are
		struct MapLoadProgress
		{
			size_t loaded = 0;
			size_t total = 0;
		};
		[[nodiscard]] MapLoadProgress GetMapLoadProgress() const;

		// Must be inside the scene render pass with the frame bind group bound at set 0. pixelAngle is
		// the angle a pixel spans (radians). Bodies smaller than a pixel would flicker as they move
		// across the pixel grid, so they are drawn at least MIN_DISC_PIXELS in radius and dimmed by
		// the difference in area; bodies far smaller than that (most moons, most of the time) are
		// skipped.
		void Render(DH::CommandList& cmd, DH::PolygonMode polygonMode, const glm::vec3& cameraPosition, float pixelAngle = 0.0f);

		// Brightness gain of the faint, dusty rings (such as Saturn's E ring and Jupiter's rings), up
		// to an optical depth of about 0.02. At 1 they have their true optical depths (about 1e-5)
		// and are hundreds of times fainter than Saturn's main rings; the default shows them as in
		// long exposures such as Cassini's "The Day the Earth Smiled".
		float diffuseRingGain = 300.0f;

		// Draw Jupiter with simulated clouds, moving, rather than its photographed map, and how fast
		// they move (1 for about 1.6 hours of Jupiter's a second)
		bool proceduralJupiter = false;
		float jupiterCloudSpeed = 1.0f;

	private:
		// GPU state of one planet
		struct PlanetBindings
		{
			sRef<DH::BindGroup> atmosphereGroup; // Set 1 of the surface pipeline
			sRef<DH::BindGroup> mapsGroup;       // Set 2 of the surface pipeline
			sRef<DH::BindGroup> planetGroup;     // Set 3 of the surface pipeline (its PlanetUniforms)
			float meshScale = 1.0f;              // The sky mesh's radius over the atmosphere's top
			sRef<DH::BindGroup> ringGroup;       // Set 1 of the rings pipeline, if the planet has rings
			sRef<DH::BindGroup> ringShadowGroup; // Set 2 of the rings pipeline (the planet's atmosphere)
			sRef<DH::GPUMesh> ringsMesh;         // Half of the planet's rings
			sRef<DH::GPUMesh> skyMesh;           // Spheroid of the planet's shape
			int mapFlags = 0;                    // PLANET_* in Shaders/Include/PlanetPushConstants.glsl
			bool hasRingMap = false;             // Whether the ring and dust maps have loaded
			bool hasDustMap = false;
		};

		void UpdateMapBindings(const Planet& planet, PlanetBindings& bindings);
		// Its PlanetUniforms' bind group (shared with the bodies whose uniforms are the same)
		void CreatePlanetGroup(const Planet& planet, PlanetBindings& bindings);
		const sRef<DH::GPUMesh>& GetSkyMesh(float polarRatio);
		void RenderRings(DH::CommandList& cmd, DH::PolygonMode polygonMode, const glm::vec3& cameraPosition, bool isBack);

		std::vector<sRef<SV::Planet>>& planets = CelestrialRenderer<SV::Planet>::celestrialBodies;

		const SceneContext& context;

		// Sky meshes by polar ratio
		std::unordered_map<float, sRef<DH::GPUMesh>> skyMeshes;

		sRef<DH::BindGroupLayout> atmosphereLayout;
		sRef<DH::BindGroupLayout> mapsLayout;
		sRef<DH::BindGroupLayout> planetLayout;
		sRef<DH::BindGroupLayout> ringLayout;
		sRef<DH::BindGroupLayout> ringShadowLayout;

		ModalPipeline surfacePipeline;
		ModalPipeline ringsPipeline;

		std::unordered_map<const Planet*, PlanetBindings> planetBindings;

		// Jupiter's clouds, while they are on
		uRef<JupiterClouds> jupiterClouds;
		[[nodiscard]] bool HasSimulatedClouds(const Planet& planet) const;

		// Bind groups shared by bodies with the same resources (Vulkan's descriptor pool holds 1024
		// sets, and most moons share an atmosphere and a plain colour map): by atmosphere, and by
		// the textures bound (with the map flags)
		struct AtmosphereGroups
		{
			sRef<DH::BindGroup> atmosphere;
			sRef<DH::BindGroup> ringShadow;
		};
		std::unordered_map<const SV::Atmosphere::AtmospherePrecomputer*, AtmosphereGroups> atmosphereGroups;
		std::map<std::array<const void*, 8>, sRef<DH::BindGroup>> mapsGroups;
		// By the uniforms' contents: most moons share one (no rings, aurorae or spin)
		struct PlanetGroup
		{
			sRef<DH::Buffer> buffer;
			sRef<DH::BindGroup> group;
		};
		std::map<std::vector<float>, PlanetGroup> planetGroups;
		// Precomputers whose temporary resources can be freed once their commands have run, and
		// whether to cache what they precomputed (under `cacheKey`) once it has
		struct FinishedPrecomputer
		{
			sRef<SV::Atmosphere::AtmospherePrecomputer> precomputer;
			bool cache = false;
			uint64_t cacheKey = 0;
		};
		std::vector<FinishedPrecomputer> finishedPrecomputers;
	};
}
