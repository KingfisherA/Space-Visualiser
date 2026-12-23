#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <glm/glm.hpp>

#include "Dahlia/Utilities/Memory.h"
#include "SV/Graphics/BloomCompositor.hpp"
#include "SV/Graphics/SceneContext.hpp"
#include "SV/Graphics/TemporalAccumulator.hpp"
#include "TidalDisruption.hpp"

namespace DH
{
	class Buffer;
	class CommandList;
	class Framebuffer;
	class GraphicsPipeline;
	class Sampler;
	class Texture2D;
}

namespace SV
{
	enum class CompactObjectType
	{
		BlackHole,   // Non-rotating (Schwarzschild)
		NeutronStar, // A pulsar
	};

	enum class DiscModel
	{
		ThinSheet,  // Infinitely thin, shaded where each ray crosses its plane
		Volumetric, // A flared slab of gas, sampled along each ray
	};

	// Up to this many companion stars are drawn (MAX_COMPANIONS in Shaders/CompactObject.frag)
	constexpr size_t MAX_COMPANION_STARS = 3;
	// The points along the stream of gas from a donor star to the disc (of STREAM_POINTS)
	constexpr size_t DONOR_STREAM_POINTS = 24;

	// A star orbiting the black hole or neutron star. The companions form a hierarchy: the first
	// orbits the compact object, and each later one orbits the centre of mass of the compact object
	// and the companions before it (a binary, then a triple with a distant third star, and so on).
	// Lengths are in Schwarzschild radii, as the compact object's, so the system isn't to scale: a
	// real X-ray binary's stars are hundreds of thousands of them apart.
	struct CompanionStar
	{
		std::string name;
		float mass = 1.0f;           // Solar masses (for the orbits and the Roche lobe's shape)
		float radius = 10.0f;        // Of a star that doesn't fill its Roche lobe
		float temperature = 5500.0f; // Of its surface (K)
		float brightness = 1.0f;
		// How much the compact object's X-rays heat the side of it facing them (0 for none)
		float irradiation = 0.0f;
		// Its orbit: the semi-major axis, eccentricity, its plane's tilt from the disc's (degrees),
		// the direction its nearest point is in (degrees around y), and where it starts (radians)
		float separation = 100.0f;
		float eccentricity = 0.0f;
		float inclination = 0.0f;
		float periapsis = 0.0f;
		float phase = 0.0f;
		// The first companion can fill its Roche lobe: its shape is then the teardrop of the
		// gravity and the orbit's turning (pointed at the inner Lagrange point, L1, through which it
		// spills gas onto the disc), and its radius follows from that. Its orbit is circular, in
		// the disc's plane. rocheFill is how far its nose reaches towards L1 (1 to touch it).
		bool fillsRocheLobe = false;
		float rocheFill = 1.0f;
	};

	// The look of a black hole or a neutron star, its accretion disc and its jets or beams. Lengths are
	// in Schwarzschild radii (a black hole's horizon has a radius of 1) and times in the time light
	// takes to cross one. The object is at the origin, with the disc in the XZ plane, turning
	// anticlockwise seen from +y, and the spin axis (and jets) along the y axis.
	struct CompactObjectParameters
	{
		CompactObjectType type = CompactObjectType::BlackHole;
		// Solar masses: only for its companions' orbits and Roche lobes (the Schwarzschild radius is
		// the unit of length whatever it is)
		float mass = 10.0f;

		// The neutron star: its radius (12 km, for 1.4 solar masses) and surface (a million kelvin,
		// which looks the same blue-white as the hottest colour in the blackbody table), and the
		// hot spots at its magnetic poles, where gas falling along the field lines lands
		float starRadius = 2.9f;
		float starTemperature = 40000.0f; // As emitted (K)
		float starBrightness = 2.0f;
		// How much its surface's plasma shows its bright veins and cells (0 for a smooth surface)
		float surfaceDetail = 1.0f;
		// Its glare, as its light scatters in a camera's lens: a white glow at its limb inside a
		// wide blue halo (the size scales both)
		float glareBrightness = 1.5f;
		float glareSize = 1.0f;
		float hotSpotSize = 14.0f; // Angular radius (degrees)
		float hotSpotBrightness = 6.0f;
		// Its spin (real seconds per turn: real pulsars turn in milliseconds to seconds) and its
		// magnetic axis, tilted from the spin axis. Beams of radiation from the magnetic poles sweep
		// round with it like a lighthouse's, and it flashes when one sweeps past the camera.
		float spinPeriod = 2.0f;
		float magneticTilt = 40.0f; // Degrees
		float beamBrightness = 1.0f; // 0 for none
		float beamWidth = 7.0f;      // Half angle (degrees)
		float beamLength = 40.0f;    // The beams fade over this length
		// Glowing plasma along the magnetic field lines around it (0 for none): each line's brightness
		float magnetosphere = 1.0f;

		// The disc: from discInnerRadius (for a black hole, 3: the innermost stable circular orbit,
		// where the gas starts to fall in; for a neutron star, where its magnetic field takes over)
		// out to discOuterRadius. Its temperature follows a thin disc's, peaking just outside the
		// inner edge.
		bool showDisc = true;
		float discInnerRadius = 3.0f;
		float discOuterRadius = 14.0f;
		float discTemperature = 8500.0f; // Peak (K), as emitted
		float discBrightness = 3.0f;
		float discOpacity = 0.85f;
		// How much the gas's clumps and streaks show (0 for a smooth disc)
		float discTurbulence = 0.6f;
		// A thin sheet, or a flared slab of gas sampled along each ray (softer, with a glowing band
		// edge-on, but slower), and the slab's scale height as a fraction of the radius
		DiscModel discModel = DiscModel::ThinSheet;
		float discThickness = 0.03f;
		// How fast its brightness falls outwards: as the temperature to this power (4, its T^4, as it
		// would be seen; less for a broader, more even disc)
		float discFalloff = 4.0f;
		// Its colour: a blackbody's at its temperature (1), whiter (0, as in Interstellar), or more
		// vivid (over 1, as in artists' impressions)
		float discSaturation = 1.0f;
		// Simulated time per real second: how fast the disc turns and the jets flow
		float timeScale = 8.0f;

		// The light from the disc and star seen as it is: Doppler beamed (brighter and bluer where the
		// gas comes towards the camera) and redshifted climbing out of the gravity. Each is from 0
		// (none, as in Interstellar) to 1 (as it would be seen).
		float dopplerBeaming = 1.0f;
		float gravitationalRedshift = 1.0f;

		// Relativistic jets from the poles of the spin axis, glowing in X-rays (in false colour)
		bool showJets = true;
		float jetBrightness = 0.4f;
		float jetSpeed = 0.6f;         // Of the gas in the jets (fraction of c), for their beaming
		float jetOpeningAngle = 2.0f;  // Half angle (degrees)
		float jetLength = 30.0f;       // Each jet fades over this length

		// The stars orbiting it (none for an isolated object; see CompanionStar)
		std::vector<CompanionStar> companions;
		bool showCompanions = true;
		// Their colours, and their stream's: a blackbody's (1), or more vivid (up to 6, as artists'
		// impressions draw them: a cool star's pale orange deepens to a fiery one), or paler (to 0, white)
		float companionSaturation = 1.0f;
		// Simulated time per real second for the orbits (they are far slower than the disc's gas)
		float orbitTimeScale = 300.0f;
		// The stream of gas a Roche lobe filling companion spills from L1 onto the disc (falling on
		// the path the orbit's turning bends it into), and the hot spot where it strikes the disc's
		// edge: its brightness (0 for none), its width where it leaves L1 (it widens as it falls),
		// its temperature (K) and opacity
		float streamBrightness = 1.0f;
		float streamWidth = 1.5f;
		float streamTemperature = 9000.0f;
		float streamOpacity = 0.3f;

		// The feeding's details (each with its own switch; the strengths are 0 to a few, 1 typical)
		// The tide of the donor raises two spiral arms in the disc, fixed to the orbit
		bool showDiscSpirals = false;
		float discSpirals = 1.0f;
		float discSpiralWinding = 2.5f; // How tightly they wind (radians of phase per e-fold of radius)
		// The disc's outer rim, puffed up and glowing (thin sheet discs only): its height (of the radius)
		bool showDiscRim = false;
		float discRimHeight = 0.05f;
		// Where the stream strikes the rim: a bright shock arc swelling it, with spray thrown out of the plane
		bool showStreamShock = false;
		float streamShock = 1.0f;
		// Some of the stream's gas skims over the disc's face, curving inwards
		bool showStreamOverflow = false;
		float streamOverflow = 1.0f;
		// The stream's gas speeds up (and its clumps stretch) as it falls
		bool showStreamAcceleration = false;
		float streamAcceleration = 4.0f;
		// The disc's rim shades a band of the donor from the X-rays
		bool showDiscShadow = false;
		float discShadow = 0.85f;
		// The donor's nose glows where its gas funnels into L1
		bool showNoseGlow = false;
		float noseGlow = 1.0f;
		// A hot star's wind: a faint haze around it, focused towards the compact object
		bool showWind = false;
		float windBrightness = 0.6f;
		float windFocus = 2.0f;
		// A neutron star with a disc: gas lifted from the disc's inner edge along the field lines
		// down onto the magnetic poles
		bool showCurtains = false;
		float curtainBrightness = 1.0f;
		// Hot gas above the disc's middle (a corona), glowing blue-white: its brightness and size (r_s)
		bool showCorona = false;
		float coronaBrightness = 1.0f;
		float coronaSize = 4.0f;
		// A star torn apart by a black hole's tide (TidalDisruption.hpp), told over and over: its debris
		// is drawn with the stream's look, and feeds the disc, jets and corona, which grow and fade
		bool tidalDisruption = false;
		TidalParameters tidal;
		// A lens flare: a streak across the view through the disc's bright middle (0 for none)
		float lensFlare = 0.0f;

		// The sky behind: sharp stars over the Milky Way, its dust and nebulae, and distant galaxies
		float starFieldBrightness = 1.0f;
		float skyBrightness = 1.0f;

		// The glow of the brightest light (as scattered in a camera's lens), and the exposure
		float bloom = 0.5f;
		// How far the glow spreads: 0 tight, 1 a wide halo (over the black hole's shadow too)
		float bloomSpread = 0.0f;
		glm::vec3 bloomTint{ 1.0f };
		float brightness = 1.0f;

		// The fraction of the viewport's resolution the rays are traced at
		float renderScale = 1.0f;
	};

	// A black hole with a thick, white disc in a wide glow, as in Interstellar (but Doppler beamed)
	[[nodiscard]] CompactObjectParameters GetBlackHolePreset();
	// A pulsar feeding from a disc (an X-ray pulsar), with its beams and magnetosphere
	[[nodiscard]] CompactObjectParameters GetPulsarPreset();

	// The black holes and neutron stars of the tests, alone and in binary and triple systems
	enum class CompactSystemType
	{
		// Black holes
		BlackHole,              // Alone, as in Interstellar
		BlackHoleLowMassBinary, // Feeding on a small star filling its Roche lobe (like GRS 1915+105)
		BlackHoleHighMassBinary,// Feeding on a blue supergiant (Cygnus X-1)
		BlackHoleTriple,        // V404 Cygni: feeding on a subgiant, with a third star far out
		// Neutron stars
		XrayPulsar,             // Feeding from a disc, its companion left out
		RadioPulsar,            // Alone, spinning down: beams and a magnetosphere, no disc
		Magnetar,               // Slow, with a fierce magnetic field
		IsolatedNeutronStar,    // Alone, seen only by the heat of its surface
		NeutronStarLowMassBinary,  // Feeding on a small star filling its Roche lobe (like Scorpius X-1)
		NeutronStarHighMassBinary, // Feeding on a blue giant's wind and overflow (like Centaurus X-3)
		BinaryPulsar,           // A millisecond pulsar with the white dwarf that spun it up
		TriplePulsar,           // PSR J0337+1715: a millisecond pulsar with two white dwarfs
		// Black holes again (last, so the others keep their numbers)
		BlackHoleTidalDisruption, // Tearing a star apart
		Count
	};

	struct CompactSystemPreset
	{
		std::string name;
		CompactObjectParameters parameters;
		// The camera's first view: its distance (Schwarzschild radii) and pitch above the disc (degrees)
		float overviewZoom = 22.0f;
		float overviewPitch = 3.0f;
	};

	[[nodiscard]] const CompactSystemPreset& GetCompactSystemPreset(CompactSystemType type);
	[[nodiscard]] inline bool IsBlackHoleSystem(const CompactSystemType type) { return type <= CompactSystemType::BlackHoleTriple || type == CompactSystemType::BlackHoleTidalDisruption; }

	// Where each companion is (Schwarzschild radii, from the compact object) at a time into their
	// orbits (in the time light takes to cross one)
	[[nodiscard]] std::vector<glm::vec3> GetCompanionPositions(const CompactObjectParameters& parameters, double orbitTime);
	// How far out the companions reach (0 for none), at most
	[[nodiscard]] float GetCompanionExtent(const CompactObjectParameters& parameters);

	// The sky behind the objects, baked once into an octahedral map with its mip levels
	// (Shaders/SkyBake.frag; laid out as in Shaders/Include/SkyMap.glsl) and shared by every
	// renderer while any is alive. It is baked a few strips a frame, so it is ready a few frames
	// after it is first needed (the sky is empty until then).
	class SkyMap
	{
	public:
		SkyMap();
		~SkyMap();

		// The map shared by every renderer, made when the first asks for it
		static sRef<SkyMap> Get();

		// Outside a render pass: bakes the next strips, if there are any left
		void Bake(DH::CommandList& cmd);

		[[nodiscard]] bool IsReady() const { return next >= work.size(); }
		// The angle across a texel of its first level (radians)
		[[nodiscard]] float GetTexelAngle() const;
		[[nodiscard]] uint32_t GetLevelCount() const;

		sRef<DH::Texture2D> texture;
		sRef<DH::Sampler> sampler;

	private:
		// The rows of a level baked in one pass
		struct Strip
		{
			uint32_t level;
			uint32_t firstRow;
			uint32_t rows;
		};

		std::vector<sRef<DH::Framebuffer>> levels;
		sRef<DH::GraphicsPipeline> bakePipeline;
		std::vector<Strip> work;
		size_t next = 0;
	};

	// How the object is viewed this frame
	struct CompactObjectView
	{
		// Where the object is in render coordinates (the camera works near the origin)
		glm::vec3 centre{ 0.0f };
		// The angle one pixel of the viewport subtends (radians)
		float pixelAngle = 1e-3f;
		// The frame's uniforms (as bound at set 0), to add up its frames over time (null not to)
		const FrameUniforms* frame = nullptr;
	};

	// Draws a black hole or a neutron star into a viewport framebuffer. A full screen pass follows
	// each pixel's ray of light back through the curved spacetime around it (Shaders/CompactObject.frag),
	// adding the light of what it passes through (the disc, the jets or beams) and what it ends on
	// (the neutron star, or the sky), then the BloomCompositor blooms and tone maps it.
	class CompactObjectRenderer
	{
	public:
		CompactObjectRenderer(const SceneContext& context, const CompactObjectParameters& parameters);
		~CompactObjectRenderer();

		// Advances the disc's turning, the jets' flow, the star's spin and the companions' orbits by
		// deltaTime real seconds
		void Update(double deltaTime);
		// The companions' orbits start again (as they do when a system is shown)
		void ResetOrbits() { orbitTime = 0.0; tidalSeconds = 0.0; }
		// Where each companion is now (Schwarzschild radii, from the compact object)
		[[nodiscard]] std::vector<glm::vec3> GetCompanionPositions() const;

		// Outside a render pass; ends with `target` rendered. Uses the frame uniforms (set 0) for
		// the camera.
		void Render(DH::CommandList& cmd, DH::Framebuffer& target, const CompactObjectView& view);

		// The tidal disruption's story: how far into it (seconds, of TIDAL_STORY_LENGTH), and whether it is held there
		double tidalSeconds = 0.0;
		bool holdTidal = false;

		CompactObjectParameters parameters;
		// How it is composited into the target (over the universe, as a close-up)
		CompositeMode compositeMode = CompositeMode::Replace;
		float opacity = 1.0f;

	private:
		SceneContext context;
		BloomCompositor compositor;
		TemporalAccumulator accumulator;
		sRef<SkyMap> skyMap;
		double time = 0.0;
		double spinAngle = 0.0;
		double orbitTime = 0.0;

		// The donor's Roche geometry and its stream (in its orbit's turning frame), for the
		// parameters they were worked out from
		struct RocheGeometry
		{
			float donorMass = -1.0f, accretorMass = -1.0f, fill = -1.0f, separation = -1.0f, discRadius = -1.0f;
			float accretorShare = 0.0f; // The compact object's share of the pair's mass
			float l1 = 0.0f;            // L1, from the centre of mass (separations, towards the donor)
			float surfacePotential = 0.0f;
			float referenceGravity = 1.0f; // At the donor's back, for its gravity darkening
			float backRadius = 0.0f;    // From the donor's centre to its back (separations)
			// The stream, from L1 (x towards the donor, y along the orbit, from the compact object,
			// in separations)
			std::array<glm::vec2, DONOR_STREAM_POINTS> stream{};
		};
		RocheGeometry roche;
		void UpdateRocheGeometry();

		sRef<DH::Buffer> uniformBuffer;
		sRef<DH::BindGroupLayout> objectLayout;
		sRef<DH::BindGroup> objectGroup;
		sRef<DH::GraphicsPipeline> tracePipeline;
	};
}
