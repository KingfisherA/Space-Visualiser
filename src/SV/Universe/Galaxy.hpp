#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "Dahlia/Utilities/Memory.h"
#include "SV/Graphics/SceneContext.hpp"
#include "SV/Graphics/TemporalAccumulator.hpp"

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
	// What a companion's light comes from
	enum class GalaxyCompanionKind
	{
		Stars, // A galaxy or a stream of stars, drawn with stars of its own as well as its glow
		Gas,   // Glowing gas, H-alpha red like the nebulae (such as a starburst's wind): only a glow
		Point  // Light too concentrated to resolve (such as an active nucleus): only a glow
	};

	// A smaller galaxy near the main one (such as M32 beside Andromeda), a stream of stars pulled
	// out of it, or gas or a bright nucleus within it: a blend of three Gaussians (its halo, core and
	// nucleus), drawn out along `stretch`
	struct GalaxyCompanion
	{
		std::string name; // Empty for no label
		glm::vec3 position{ 0.0f };
		float radius = 500.0f;        // Standard deviation of its halo (pc)
		glm::vec3 stretch{ 0.0f };    // Its halo is drawn out this far either way (one standard deviation)
		float brightness = 1.0f;      // Its halo's brightness at its centre, like the glow's
		float temperature = 4500.0f;  // The colour of its stars (K; not used for gas)
		float concentration = 1.0f;   // How bright its core and nucleus are (0 for a diffuse galaxy)
		GalaxyCompanionKind kind = GalaxyCompanionKind::Stars;
	};

	// An H II region placed where a real one is (such as the Milky Way's, from the catalogue),
	// rather than at random, with a young cluster lighting it
	struct GalaxyNebulaSeed
	{
		glm::vec3 position{ 0.0f }; // Galactic coordinates
		float radius = 14.0f;       // pc
		float brightness = 1.0f;    // Its surface brightness relative to a typical H II region's
	};

	// The shape and look of a spiral galaxy (by default the Milky Way). Lengths are in parsecs. The
	// galactic centre is at the origin and the disc lies in the XZ plane. Seen from +y (for the
	// Milky Way, the north galactic pole), the galaxy turns clockwise, towards +z at +x (the Sun).
	struct GalaxyParameters
	{
		// The bar: a triaxial ellipsoid of old stars around the centre, plus a rounder central bulge.
		// The bar's angle is measured from +x (in the Milky Way, the Sun-centre line), with its near
		// end towards +z (44 degrees, as measured for the long bar).
		float barAngle = 44.0f; // Degrees
		float barHalfLength = 5000.0f;
		float barWidthRatio = 0.3f;
		float barHeightRatio = 0.3f;
		float bulgeRadius = 400.0f;
		// The bar's share of the central light and stars (the rest are in the round bulge)
		float barShare = 0.8f;
		// How much the bar thickens towards its ends (seen edge-on, a boxy/peanut bulge; 0 for none):
		// its height grows by 1 + peanut (along / half-length)^2
		float peanut = 0.0f;
		// A long, thin bar at the same angle, reaching past the bar above (as in the Milky Way, whose
		// boxy/peanut bulge is the inner part of a longer bar): its share of the bar's light (0 for
		// none), and its shape
		float longBarShare = 0.0f;
		float longBarHalfLength = 5000.0f;
		float longBarWidthRatio = 0.25f;
		float longBarHeightRatio = 0.05f;

		// The spiral arms: trailing logarithmic spirals. The major arms (Scutum-Centaurus and
		// Perseus) leave the ends of the bar at armRadius, and the minor arms (Norma-Outer and
		// Sagittarius-Carina) lie between them. With the bar's angle, armRadius sets where the arms
		// are: as here, the Sun lies 0.8 kpc outside Sagittarius-Carina and 2.3 kpc inside Perseus.
		int armCount = 4;
		float armPitch = 14.0f;    // Degrees
		float armRadius = 4150.0f; // Where the major arms leave the bar
		float armWidth = 400.0f;   // Standard deviation across an arm
		// The minor arms' share of the young stars (and of the old disc's crowding into the arms),
		// relative to the major arms'
		float minorArmStrength = 0.2f;

		// A spur: a short arm segment (as the Milky Way's Local, or Orion, Arm, which the Sun is in),
		// a trailing logarithmic spiral of its own. Its middle is at spurAngle (degrees from +x,
		// towards +z) and spurRadius, and it reaches spurLength / 2 either way along itself. Its
		// strength is relative to the arms' at the same radius (0 for none).
		float spurStrength = 0.0f;
		float spurAngle = 0.0f;
		float spurRadius = 8000.0f;
		float spurPitch = 12.0f; // Degrees
		float spurLength = 5000.0f;
		float spurWidth = 300.0f; // Standard deviation across it

		// A ring of young stars, nebulae and dust (as in Andromeda; a strength of 0 for none)
		float ringRadius = 10000.0f;
		float ringWidth = 1000.0f; // Standard deviation
		float ringStrength = 0.0f; // Relative to the arms

		// The disc: exponential in radius and height, cut off at discRadius
		float discScaleLength = 2600.0f;
		float discScaleHeight = 300.0f;
		float discRadius = 15000.0f;
		float youngScaleHeight = 80.0f; // Young stars, nebulae and their clusters
		float dustScaleHeight = 100.0f;
		// The dust lanes lie along the inner (concave) edges of the arms
		float dustLaneOffset = 200.0f;
		// The outer disc's warp: past warpStart, its mid-plane bends up towards warpAngle (degrees
		// from +x, towards +z) and down opposite, growing as the square of the radius to
		// warpAmplitude at the disc's edge (0 for none)
		float warpAmplitude = 0.0f;
		float warpStart = 9000.0f;
		float warpAngle = 90.0f;
		// And its flare: past warpStart its scale heights (the old and young discs' and the dust's)
		// grow as exp((r - warpStart) / flareLength) (0 for none)
		float flareLength = 0.0f;

		// The glow of the unresolved stars and gas: the brightness of each component seen face-on
		// at its brightest (the centre, or the middle of an arm)
		float bulgeGlow = 5.0f;
		float discGlow = 1.25f;
		float armGlow = 1.0f;
		float nebulaGlow = 0.8f; // Also the brightness of the H II regions drawn with the stars
		float companionGlow = 1.0f;
		// The colours of the bulge, the old disc and the young stars, as blackbodies (K)
		float bulgeTemperature = 4600.0f;
		float discTemperature = 4900.0f;
		float youngTemperature = 20000.0f;
		// Optical depth of the dust seen face-on through the middle of an arm (blue light is
		// absorbed more, so the dust reddens as well as dims)
		float dustDepth = 5.0f;

		// Smaller galaxies nearby (up to MAX_COMPANIONS)
		std::vector<GalaxyCompanion> companions;

		// How many of the stars are young stars and H II regions, relative to a spiral's (0 for a
		// galaxy no longer forming stars, such as a lenticular, whose stars are then all old). Their
		// glow is set by armGlow and nebulaGlow.
		float youngStars = 1.0f;

		// H II regions where real ones are, before the rest are placed at random. They fade with
		// GalaxyView::fixedNebulae (where they are drawn some other way).
		std::vector<GalaxyNebulaSeed> fixedNebulae;

		// Individual stars, as points (with H II regions, as small nebulae, numbering 2% of them)
		int starCount = 250000;
		float starBrightness = 0.05f;

		// Exposure of the final image
		float brightness = 0.9f;

		// Where the noise breaking up the dust, streaks and clumps is sampled from (pc), so galaxies
		// made from the same parameters don't all look alike
		glm::vec3 noiseOffset{ 0.0f };
	};

	constexpr size_t MAX_COMPANIONS = 3;

	enum class GalaxyType
	{
		MilkyWay,
		Whirlpool,
		Andromeda,
		RoseGalaxy,
		Pinwheel,
		Ngc1300,
		Triangulum,
		Sombrero,
		Fireworks,
		Sunflower,
		Spindle,
		BlackEye,
		Bodes,
		Needle,
		Sculptor,
		FornaxA,
		Cigar,
		Cartwheel,
		EyeOfSauron,
		FriedEgg,
		Barnards,
		LargeMagellanicCloud,
		SmallMagellanicCloud,
		Count
	};

	// A labelled point in a galaxy (in galactic coordinates)
	struct GalaxyMarker
	{
		std::string name;
		glm::vec3 position{ 0.0f };
	};

	// A galaxy to show: its parameters, the points labelled in it (as well as its companions) and
	// the camera's first view of it (as it is usually seen)
	struct GalaxyPreset
	{
		std::string name;
		GalaxyParameters parameters;
		std::vector<GalaxyMarker> markers;
		float overviewPitch = 90.0f; // Degrees
		float overviewYaw = 0.0f;    // Degrees
		float overviewZoom = 40000.0f;
		// The camera's field of view (degrees): narrow for galaxies seen from afar, which show
		// little perspective
		float fieldOfView = 45.0f;
	};

	[[nodiscard]] const GalaxyPreset& GetGalaxyPreset(GalaxyType type);

	// How the galaxy is viewed this frame
	struct GalaxyView
	{
		// Where the galactic centre is in render coordinates (the camera works near the origin)
		glm::vec3 centre{ 0.0f };
		// The angle one pixel subtends (radians)
		float pixelAngle = 1e-3f;
		// The stars within holeRadius of holeCentre (galactic coordinates) fade out, where real stars
		// are drawn instead (0 for no hole)
		glm::vec3 holeCentre{ 0.0f };
		float holeRadius = 0.0f;
		// How much of the fixed H II regions' light to show (GalaxyParameters::fixedNebulae)
		float fixedNebulae = 1.0f;
		// Keep the glow in a map of the sky while the camera stays put (`camera`, in the same
		// coordinates as `centre`), and look it up rather than march every pixel's ray each frame:
		// for the Milky Way seen from inside it, where the camera hardly moves through the galaxy
		bool cacheGlow = false;
		glm::vec3 camera{ 0.0f };
		// The frame's uniforms (as bound at set 0), to add up its frames over time (null not to)
		const FrameUniforms* frame = nullptr;
	};

	// Draws the galaxy into a viewport framebuffer in three passes:
	//   1. Glow: a full screen raymarch through analytic density fields (bar, bulge, disc, arms,
	//      ring, nebulae) with dust absorbing the light along the way, and the companions' light
	//      (analytic, dimmed by the disc's dust if they are behind it), at half resolution
	//   2. Stars: instanced camera facing points, each dimmed and reddened by the dust between it
	//      and the camera
	//   3. Composite: adds the two (HDR, RGBA16F) and tone maps them into the target
	class GalaxyRenderer
	{
	public:
		GalaxyRenderer(const SceneContext& context, const GalaxyParameters& parameters);
		~GalaxyRenderer();

		// Rebuilds the stars from the parameters. The glow follows the parameters each frame, but
		// stars are only placed when this is called.
		void Regenerate();

		// Outside a render pass; ends with `target` rendered (cleared first). Uses the frame
		// uniforms (set 0) for the camera.
		void Render(DH::CommandList& cmd, DH::Framebuffer& target, const GalaxyView& view);

		// Or in two steps, to add the galaxy to another scene's HDR target (a BloomCompositor's):
		// renders the glow and stars for a target of this size (outside a render pass), then adds
		// them, times `scale`, inside the pass drawing that target
		void RenderLayers(DH::CommandList& cmd, size_t width, size_t height, const GalaxyView& view);
		void AddTo(DH::CommandList& cmd, float scale);

		[[nodiscard]] size_t GetStarCount() const { return starCount; }

		GalaxyParameters parameters;

	private:
		// (Re)creates the HDR targets and the composite bind group to match the target's size
		void EnsureTargets(size_t width, size_t height, bool adaptive);
		// Draws the next strip of the glow's map of the sky (GalaxyView::cacheGlow) once the camera and
		// the galaxy are as they were last frame (`key`: the uniforms, less where the galaxy is, and the
		// camera relative to it); true once the map is whole
		bool UpdateSkyGlow(DH::CommandList& cmd, std::vector<uint8_t> key, const glm::vec3& camera, uint32_t size);
		// Works out each star's light through the dust to the camera again, unless the camera and
		// the galaxy are as they were (`key` and `camera`, as for UpdateSkyGlow; empty if unknown)
		void UpdateExtinction(DH::CommandList& cmd, const std::vector<uint8_t>& key, const glm::vec3& camera);

		SceneContext context;
		TemporalAccumulator accumulator; // Of the glow

		sRef<DH::GPUMesh> quadMesh;
		sRef<DH::Buffer> starBuffer;
		size_t starCount = 0;
		// The stars' positions as a texture (a texel each), and their light through the dust to the
		// camera (Shaders/GalaxyStarsExtinction.frag), and what that was worked out for
		sRef<DH::Texture2D> starPositions;
		sRef<DH::Framebuffer> extinctionTarget;
		sRef<DH::BindGroupLayout> starDataLayout;
		sRef<DH::BindGroup> positionsGroup;
		sRef<DH::BindGroup> extinctionGroup;
		sRef<DH::Sampler> pointSampler;
		sRef<DH::GraphicsPipeline> extinctionPipeline;
		std::vector<uint8_t> extinctionKey;
		glm::vec3 extinctionCamera{ 0.0f };

		sRef<DH::Buffer> uniformBuffer;
		sRef<DH::Texture3D> noiseTexture;
		sRef<DH::Texture3D> detailTexture;
		sRef<DH::Sampler> noiseSampler;
		sRef<DH::BindGroupLayout> galaxyLayout;
		sRef<DH::BindGroup> galaxyGroup;

		sRef<DH::Framebuffer> glowTarget;
		float targetGlowScale = 0.0f; // The glow target's resolution, of the star target's
		sRef<DH::Framebuffer> starTarget;
		sRef<DH::BindGroupLayout> compositeLayout;
		sRef<DH::BindGroup> compositeGroup;
		// The composite's group for a glow (the glow target, or the accumulator's images of it)
		[[nodiscard]] sRef<DH::BindGroup> CreateCompositeGroup(const sRef<DH::Framebuffer>& glow) const;
		std::array<sRef<DH::Framebuffer>, 2> resolvedImages;
		std::array<sRef<DH::BindGroup>, 2> resolvedGroups;
		sRef<DH::BindGroup> shownGroup;

		sRef<DH::GraphicsPipeline> glowPipeline;
		// The glow's map of the sky, the strips of it drawn, and what it was drawn for
		sRef<DH::Framebuffer> skyTarget;
		sRef<DH::BindGroupLayout> skyLayout;
		sRef<DH::BindGroup> skyGroup;
		sRef<DH::GraphicsPipeline> skyPipeline;
		sRef<DH::GraphicsPipeline> skyLookupPipeline;
		std::vector<uint8_t> skyKey;
		glm::vec3 skyCamera{ 0.0f };
		uint32_t skyRowsDrawn = 0;
		sRef<DH::GraphicsPipeline> starPipeline;
		sRef<DH::GraphicsPipeline> compositePipeline;
		sRef<DH::GraphicsPipeline> addPipeline; // Created by the first AddTo
	};
}
