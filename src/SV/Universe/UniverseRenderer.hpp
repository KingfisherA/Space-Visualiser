#pragma once
#include <array>
#include <cstddef>
#include <vector>

#include <glm/glm.hpp>

#include "Dahlia/Utilities/Memory.h"
#include "SV/Graphics/BloomCompositor.hpp"
#include "SV/Graphics/SceneContext.hpp"
#include "SV/Universe/Catalogue.hpp"
#include "SV/Universe/Exoplanets.hpp"

namespace DH
{
	class Buffer;
	class CommandList;
	class Framebuffer;
	class GPUMesh;
	class GraphicsPipeline;
	class Sampler;
	class Texture3D;
}

namespace SV
{
	class CompactObjectRenderer;
	class GalaxyRenderer;
	class NebulaRenderer;
	class StarRenderer;

	// How the universe is viewed this frame. Positions are in parsecs from the Sun along the world's
	// axes (as the catalogue's), in doubles: the camera may be anywhere from inside the solar system
	// to hundreds of megaparsecs away.
	struct UniverseView
	{
		glm::dvec3 camera{ 0.0 };
		// The render origin (the camera's orbit centre), which the Milky Way is drawn relative to,
		// and the camera's position from it (precise however far the origin is from the Sun)
		glm::dvec3 origin{ 0.0 };
		glm::dvec3 offset{ 0.0 };
		glm::mat3 rotation{ 1.0f };  // World to view (the camera's orientation)
		float fieldOfView = 0.785f;  // Vertical (radians)
		float zoom = 1.0f;           // The camera's distance from its centre (pc)
		double time = 0.0;           // Seconds, for the pulsars
		double deltaTime = 0.0;      // Since the last frame (s), for the close-ups' motion
		double days = 0.0;           // The simulation's date (days since J2000.0), for exoplanets' orbits
		// How much of the Sun to draw as a point: 0 while the solar system draws it
		float sunVisibility = 0.0f;
		// For the stars close up: the scene's animation times (FrameUniforms::times) and exposure
		glm::vec4 times{ 0.0f };
		float starExposure = 10.0f;
	};

	// Draws the catalogue's universe into a viewport framebuffer: the Milky Way (the galaxy model,
	// placed and turned to match the real one around Sagittarius A*), the other galaxies, the
	// nebulae, the stars and the neutron stars and black holes, into an HDR target that is bloomed
	// and tone mapped (BloomCompositor).
	//
	// Stars are points of their true brightness (flux preserving Gaussians about a pixel wide),
	// with a gain as the camera zooms out past the nearer stars so they still show. Galaxies and
	// nebulae are sprites of their surface brightness (galaxies' discs in 3D, turned as they are on
	// the sky), turning into points as they shrink below a few pixels. Neutron stars and black holes
	// give out next to no light that could be seen: they are drawn as markers, pulsars pulsing.
	//
	// Close up, each star is drawn as the solar system draws the Sun (StarRenderer), with its radius
	// from its luminosity and temperature. As the camera nears one, its point gives way to a lens
	// flare, and the flare to its surface and corona as its disc grows, at the distances the Sun's
	// do for a star as bright (so a brighter star flares from further away). The few nearest (by
	// their brightness) are shown so at once, so both stars of a close binary flare.
	//
	// Close up, the test scenes' renderers take over, turned to look from the Sun as their presets
	// do (as these objects are usually seen): the galaxies with presets (Andromeda, Triangulum, the
	// Whirlpool, the Pinwheel, the Sombrero, NGC 1300, the Rose Galaxy, the Fireworks, Sunflower,
	// Spindle, Black Eye, Bode's, Needle, Sculptor, Cigar, Cartwheel, Fried Egg and Barnard's
	// galaxies, Fornax A and NGC 4151, and the Magellanic Clouds once the camera is near them) as
	// the galaxy model, the
	// nebulae with presets (the Crab, Orion, Eagle, Bubble, Blue Flash, Box, Veil, North America,
	// Carina, Rim, Rosette, Flaming Star and Lagoon nebulae) as the nebula model, the other nebulae as
	// the nebula model with parameters made from their catalogue entries, and any black hole or
	// neutron star the camera is centred on by the compact object model (CompactObjectRenderer) as
	// its kind of system: a radio pulsar or magnetar alone, a binary pulsar with its white dwarf, or
	// an X-ray binary's black hole or neutron star feeding on its companion star (CompactSystemType),
	// each fading in over its sprite or marker.
	class UniverseRenderer
	{
	public:
		// The most stars shown close up at once (mirrors MAX_STAR_CLOSE_UPS in Shaders/Include/Universe.glsl)
		static constexpr size_t MAX_STAR_CLOSE_UPS = 4;
		// The stars are moved again once the date has changed by this much (Julian years)
		static constexpr double STAR_MOTION_STEP = 0.01;

		UniverseRenderer(const SceneContext& context, const Catalogue& catalogue);
		~UniverseRenderer();

		// Outside a render pass; ends with `target` rendered (overwritten)
		void Render(DH::CommandList& cmd, DH::Framebuffer& target, const UniverseView& view);

		[[nodiscard]] size_t GetStarCount() const { return starCount; }

		// Moves the stars (their close-ups and the systems of planets about them) to where their
		// motions have them at a time (days since J2000.0); Render calls it with the view's
		void MoveStars(double days);

		// How prominent a landmark is in this view, for choosing which to label: negative if it
		// can't be seen (or its layer is hidden), otherwise higher for the brighter, larger and
		// better known. For picking (clicking on the sky), anything that can be seen at all counts.
		[[nodiscard]] float GetProminence(const CatalogueLandmark& landmark, const UniverseView& view, float pixelAngle, bool picking = false) const;

		// The closest the camera may zoom on a centre (pc): outside the horizon of a black hole or
		// the surface of a neutron star there (0 if there is none)
		[[nodiscard]] double GetMinZoom(const glm::dvec3& centre) const;
		// The zoom (pc) to see a landmark at: close up for black holes and neutron stars (0 for the
		// default)
		[[nodiscard]] double GetLandmarkZoom(const CatalogueLandmark& landmark) const;

		// The exposure of the whole image, and the brightness of each layer relative to it
		float exposure = 12.0f;
		float bloom = 0.6f;
		float starBrightness = 1.0f;
		// Raises the light of stars as the camera zooms out past them (0 for their true brightness)
		bool zoomGain = true;
		float milkyWayBrightness = 1.0f;
		// The share of the Milky Way's glow left while the camera is in the solar system (back to 1 as
		// it leaves, with UniverseView::sunVisibility)
		float solarSystemMilkyWay = 0.05f;
		float galaxyBrightness = 1.0f;
		float nebulaBrightness = 1.0f;
		float markerBrightness = 1.0f;
		bool showStars = true;
		bool showMilkyWay = true;
		// Keep the Milky Way's glow in a map of the sky while the camera stays put in the galaxy
		// (GalaxyView::cacheGlow), rather than marching its rays each frame
		bool cacheMilkyWay = true;
		bool showGalaxies = true;
		bool showNebulae = true;
		bool showNeutronStars = true;
		bool showBlackHoles = true;
		bool showCloseUps = true;
		bool showClusters = true;
		float clusterBrightness = 1.0f;
		bool showExoplanets = true;
		// The planetary systems (the one nearest the camera drawn close up)
		[[nodiscard]] const ExoplanetRenderer* GetExoplanets() const { return exoplanets.get(); }
		// Draws the catalogue's stars close up (as the solar system draws the Sun): set to show them
		sRef<StarRenderer> starRenderer;

	private:
		// A camera of its own for a renderer drawing in its own axes and units
		struct LocalFrame
		{
			sRef<DH::Buffer> buffer;
			sRef<DH::BindGroup> group;
			FrameUniforms uniforms; // What it holds
		};
		// An object with a test scene's preset, and the turn from its model's axes to the world's
		struct Feature
		{
			glm::dvec3 position{ 0.0 };
			float radius = 0.0f; // pc
			int preset = 0;
			glm::dmat3 modelToWorld{ 1.0 };
			// Nebulae: the region whose other sprites the close-up hides (pc, across the line of
			// sight from the Sun and along it)
			float hideRadius = 0.0f;
			double hideDepth = 0.0;
			// How near the camera must be for the close-up (pc; 0 for any distance, as large
			// enough on screen): it fades in from here to CLOSE_UP_REACH_FULL of it
			double reach = 0.0;
		};
		// A black hole or neutron star, for close-ups
		struct CompactPoint
		{
			glm::dvec3 position{ 0.0 };
			double schwarzschildRadius = 0.0; // pc
			bool blackHole = false;
			// How it is drawn close up (CompactSystemType: alone, or with its companion stars), and
			// what of it the catalogue knows
			int system = 0;
			float mass = 0.0f;       // Solar masses
			float spinPeriod = 0.0f; // Seconds (0 if unknown)
			// Its close-up fades in as the zoom closes from this to half of it (Schwarzschild radii),
			// and "Go to" ends at the view zoom: wider for systems with companions
			double closeUpZoom = 0.0;
			double viewZoom = 0.0;
		};

		// A star, for close-ups
		struct StarPoint
		{
			glm::dvec3 position{ 0.0 };  // Where it is at the time last drawn
			glm::dvec3 base{ 0.0 };      // At J2000.0 (as its point's instance has it)
			glm::vec3 velocity{ 0.0f };  // pc per Julian year
			float radius = 0.0f; // pc
			float temperature = 5772.0f;
			float luminosity = 1.0f; // Visual, in the Sun's
		};

		// A star shown close up this frame, and how far each of its stages has faded in (0 to 1)
		struct StarCloseUp
		{
			const StarPoint* star = nullptr;
			double distance = 0.0; // From the camera (pc)
			float flare = 0.0f;    // Its flare (with its disc under it), in place of its point
			float disc = 0.0f;     // Its disc, large enough on screen to see
			float hidden = 0.0f;   // How much of its point is hidden
		};

		// What is shown close up this frame, and how far each has faded in (0 to 1)
		struct CloseUps
		{
			const Feature* galaxy = nullptr;
			float galaxyPresence = 0.0f;
			const Feature* nebula = nullptr;
			float nebulaPresence = 0.0f;
			const CompactPoint* compact = nullptr;
			float compactPresence = 0.0f;
		};

		// The universe's HDR scene (with the galaxy close up), outside a render pass
		void RenderScene(DH::CommandList& cmd, DH::Framebuffer& scene, const UniverseView& view, float pixelAngle, float aspect, const CloseUps& closeUps);
		void RenderMilkyWay(DH::CommandList& cmd, const DH::Framebuffer& scene, const UniverseView& view, float pixelAngle);
		[[nodiscard]] LocalFrame CreateLocalFrame() const;
		// Sets a frame's camera for a model centred at `centre` (pc), turned by modelToWorld and in
		// units of `unit` pc, where `extent` (in its units) takes in all of it
		void UpdateLocalFrame(LocalFrame& frame, const UniverseView& view, const glm::dmat3& modelToWorld, const glm::dvec3& centre,
							  double unit, float extent, float aspect, const glm::vec4& times = glm::vec4(0.0f),
							  const glm::vec4& display = glm::vec4(0.0f)) const;
		// Whether a position is within the region a nebula close-up hides the other sprites of
		[[nodiscard]] static bool IsInNebulaRegion(const Feature& nebula, const glm::dvec3& position);
		// How far a close-up has faded in with the camera's distance from it (1 without a reach)
		[[nodiscard]] static float ReachPresence(const Feature& feature, const UniverseView& view);
		// The black hole or neutron star the camera is centred on, if any
		[[nodiscard]] const CompactPoint* FindCompactAt(const glm::dvec3& centre) const;
		// The stars to show close up (into starCloseUps), furthest first
		void FindStarCloseUps(const UniverseView& view, float pixelAngle);
		// The star the camera is centred within, if any
		[[nodiscard]] const StarPoint* FindStarAt(const glm::dvec3& centre) const;
		// Draws a star close up over `target` (its surface, corona and flare), in its own frame
		void RenderStarCloseUp(DH::CommandList& cmd, DH::Framebuffer& target, const UniverseView& view, const StarCloseUp& closeUp,
							   LocalFrame& frame, float aspect);
		// The galaxy or nebula with a close-up that is largest on screen, and its size (pixels)
		[[nodiscard]] static const Feature* FindFeature(const std::vector<Feature>& features, const UniverseView& view, float pixelAngle,
														float& radiusPixels);

		SceneContext context;
		BloomCompositor compositor;

		sRef<DH::GPUMesh> quadMesh;
		sRef<DH::Buffer> pointBuffer;  // Stars, then compact sources, then the Sun
		size_t starCount = 0;
		size_t compactCount = 0;
		sRef<DH::Buffer> galaxyBuffer;
		size_t galaxyCount = 0;
		sRef<DH::Buffer> nebulaBuffer;
		size_t nebulaCount = 0;
		sRef<DH::Buffer> clusterBuffer;
		size_t clusterCount = 0;
		sRef<DH::GraphicsPipeline> clusterPipeline;

		// The globular cluster the camera is nearest (in its radii), drawn close up as stars in 3D
		// (a Plummer sphere, CLUSTER_STARS of them around a unit radius in clusterStarBuffer)
		struct GlobularPoint
		{
			glm::dvec3 position{ 0.0 };
			float radius = 1.0f;     // Half-light (pc)
			float luminosity = 1.0f;
			glm::vec3 colour{ 1.0f };
		};
		std::vector<GlobularPoint> globulars;
		sRef<DH::Buffer> clusterStarBuffer;
		size_t clusterStarCount = 0;
		sRef<DH::GraphicsPipeline> clusterStarPipeline;
		// The globular shown close up this frame, and how far it has faded in
		const GlobularPoint* closeUpGlobular = nullptr;
		float globularPresence = 0.0f;

		uRef<ExoplanetRenderer> exoplanets;
		LocalFrame exoplanetFrame;

		sRef<DH::Buffer> uniformBuffer;
		sRef<DH::Texture3D> noiseTexture;
		sRef<DH::Sampler> noiseSampler;
		sRef<DH::BindGroupLayout> universeLayout;
		sRef<DH::BindGroup> universeGroup;
		sRef<DH::GraphicsPipeline> pointPipeline;
		sRef<DH::GraphicsPipeline> spritePipeline;

		// The Milky Way, with its own frame uniforms (its camera, in its own axes and parsecs)
		uRef<GalaxyRenderer> milkyWay;
		sRef<DH::Buffer> galaxyFrameBuffer;
		sRef<DH::BindGroup> galaxyFrameGroup;
		glm::dmat3 galaxyToWorld{ 1.0 };

		// Close-ups: the objects that have them, and the renderer of each kind shown (created as
		// the camera nears one)
		std::vector<Feature> galaxyFeatures;
		// Disc galaxies without presets, drawn close up by the galaxy model with parameters made
		// from what the catalogue says of them (their features' presets are GENERIC_GALAXY - index)
		std::vector<Feature> genericGalaxyFeatures;
		std::vector<ExtendedObject> genericGalaxies;
		static constexpr int GENERIC_GALAXY = -2;
		std::vector<Feature> nebulaFeatures;
		// Nebulae without presets, drawn close up by the nebula model with parameters made from
		// what the catalogue says of them (their features' presets are GENERIC_NEBULA - index)
		std::vector<Feature> genericNebulaFeatures;
		std::vector<ExtendedObject> genericNebulae;
		static constexpr int GENERIC_NEBULA = -2;
		std::vector<CompactPoint> compactPoints;
		uRef<GalaxyRenderer> featuredGalaxy;
		int featuredGalaxyPreset = -1; // Or GENERIC_GALAXY - index
		LocalFrame featuredGalaxyFrame;
		uRef<NebulaRenderer> featuredNebula;
		int featuredNebulaPreset = -1; // Or GENERIC_NEBULA - index
		LocalFrame featuredNebulaFrame;
		// The nebula shown close up in the last frame, and how far it had faded in (for its labels)
		const Feature* hiddenNebula = nullptr;
		float hiddenNebulaPresence = 0.0f;
		// The catalogue's stars, kept for their close-ups (the catalogue keeps only its landmarks)
		std::vector<StarPoint> starPoints;
		double starYears = 0.0; // When the stars were last moved to (Julian years since J2000.0)
		// The stars shown close up this frame (and in the last, for their labels), and a frame each
		std::vector<StarCloseUp> starCloseUps;
		std::array<LocalFrame, MAX_STAR_CLOSE_UPS> starFrames;
		uRef<CompactObjectRenderer> compactCloseUp;
		// The point it was last set up for
		const CompactPoint* compactCloseUpPoint = nullptr;
		LocalFrame compactFrame;
	};
}
