#pragma once
#include <array>
#include <chrono>
#include <filesystem>
#include <functional>
#include <limits>
#include <future>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

#include "Dahlia/Application/GraphicsApp.h"
#include "Dahlia/Graphics/GPUMesh.h"
#include "Dahlia/Graphics/GraphicsTypes.h"
#include "Dahlia/Scene/Camera3D.h"
#include "Dahlia/Utilities/Memory.h"
#include "SV/Application/Settings.hpp"
#include "SV/Graphics/AdaptiveResolution.hpp"
#include "SV/Graphics/BloomCompositor.hpp"
#include "SV/Graphics/Resolutions.hpp"
#include "SV/Graphics/SceneContext.hpp"
#include "SV/Universe/Catalogue.hpp"
#include "SV/Universe/Comet.hpp"
#include "SV/Universe/Events.hpp"
#include "SV/Universe/OrbitLines.hpp"
#include "SV/Universe/SkyLines.hpp"
#include "SV/Universe/SmallBodies.hpp"
#include "SV/Universe/UniverseRenderer.hpp"
#include "SV/Universe/Visibility.hpp"
#include "SV/UI/Search.hpp"
#include "SV/UI/Widgets.hpp"

namespace DH
{
	class Buffer;
	class GraphicsPipeline;
}

namespace SV
{
	class CelestrialBody;
	class CompactObjectRenderer;
	class GalaxyRenderer;
	enum class GalaxyType;
	class NebulaRenderer;
	enum class NebulaType;
	class StarRenderer;
	class PlanetRenderer;
	class SplashScreen;
	class Satellite;
	class Spacecraft;
	class SpacecraftRenderer;
	class StarSystemRenderer;
	enum class StarSystemType;
	enum class CompactSystemType;

	namespace Universe
	{
		class PlanetarySystem;
	}

	// Space Visualiser: renders a planetary system into Dahlia's ImGui viewport, inside the universe
	// of the star, galaxy, nebula and pulsar catalogues (seen as the camera zooms out past the solar
	// system). The scene loads over the first few frames, behind a splash screen. The galaxy test shows a galaxy (the Milky Way,
	// or one of the galaxies with presets in Galaxy.hpp) in place of the solar system, the black hole and pulsar tests a
	// black hole or a neutron star, the nebula test a nebula, and the star test stars of each kind
	// (single, binary and triple).
	class Application final : public DH::GraphicsApp
	{
	public:
		Application();
		~Application() override;

	protected:
		bool OnInit() override;
		void OnDestroy() override;
		void OnRender(DH::CommandList& cmd) override;
		void OnImGuiRender() override;
		void OnViewportResize() override;

		bool OnKeyPressed(DH::KeyPressedEvent& e) override;
		bool OnMouseMove(DH::MouseMoveEvent& e) override;
		bool OnMouseScroll(DH::MouseScrollEvent& e) override;

	private:
		struct NamedBody
		{
			std::string name;
			sRef<CelestrialBody> body;
			std::string parent; // The planet a moon orbits
		};

		// Each slow step of loading is given its own frame, so the splash screen can show progress
		enum class LoadStage
		{
			Start,        // Showing the splash screen
			CreateScene,  // Creating the pipelines and the solar system
			Precompute,   // Precomputing the atmospheres (in PlanetRenderer::Prepare)
			LoadTextures, // Rendering, while the planet maps load
			Loaded        // The splash screen is fading out (or gone)
		};

		// What the viewport shows
		enum class SceneMode
		{
			SolarSystem,
			Galaxy,   // The galaxy test: only a galaxy, in parsecs around its centre
			BlackHole, // The black hole test: only a black hole, in Schwarzschild radii around it
			Pulsar,    // The pulsar test: only a neutron star, in Schwarzschild radii around it
			Nebula,    // The nebula test: only a nebula, in parsecs around its centre
			Stars,     // The star test: a star or star system, in solar radii
			Count
		};

		// Where the camera is and what it is doing, kept for each scene while it isn't shown
		struct CameraState
		{
			DH::Camera3D camera = DH::Camera3D();
			glm::dvec3 origin{ 0.0 };
			sRef<CelestrialBody> followBody;
			bool isTravelling = false;
			sRef<CelestrialBody> travelBody;
			float travelZoom = 0.0f;
		};

		void CreateScene();
		// Starts in the state the debug hooks ask for (DebugHooks.hpp): at a body, date or test scene
		void ApplyStartupHooks();
		// Goes to the landmark SV_LANDMARK names, once the catalogues have loaded
		void ApplyLandmarkHook();
		// Clears the viewport framebuffer, for frames before the scene is rendered
		void ClearViewport(DH::CommandList& cmd);
		void ClearTarget(DH::CommandList& cmd, DH::Framebuffer& target);
		// Draws the frame's scene into GetSceneTarget, in light (HDR); false while still loading
		bool RenderFrame(DH::CommandList& cmd);
		// The scene's target: composited onto the viewport (bloomed and tone mapped) by OnRender
		[[nodiscard]] DH::Framebuffer& GetSceneTarget();
		void DrawSplashScreen();

		void UpdateProjectionMatrix();
		void UpdateCamera(float deltaTime);
		// Travel to the body, then follow it
		void MoveTo(const sRef<CelestrialBody>& body, float zoom);
		// Travel to a point (world coordinates), and stay there
		void MoveTo(const glm::dvec3& point, float zoom);
		void StopFollowing();
		// The closest zoom allowed: outside the body being followed (or the galaxy test's limit)
		[[nodiscard]] float GetMinZoom() const;
		[[nodiscard]] float GetMaxZoom() const;
		// Zoom in (positive) or out by a fraction of the current distance
		void ZoomBy(float amount);
		void RenderGrid(DH::CommandList& cmd);
		// How much of what is drawn only in the solar system (the grid, orbits) is left as the camera
		// leaves it: 1 inside, falling to 0 as the universe takes over
		[[nodiscard]] float GetSolarSystemPresence() const;
		// The orbits drawn this frame (into orbitLines): the planets', and the regular moons' of the
		// planet the camera is at (or going to)
		void UpdateOrbitLines();
		// The solar system's exposure: the slider's, times the auto exposure's adaptation
		[[nodiscard]] float GetSolarSystemExposure() const { return exposure * exposureAdaptation; }
		// Eases the auto exposure towards the body the camera is at: as the planets' lighting falls
		// off as d^-0.7 (see Atmosphere.cpp's DisplaySolarIrradiance), by d^0.7
		void UpdateExposureAdaptation(float deltaTime);
		// Moves the solar system to a date (days since J2000.0, kept to the range its planets'
		// elements are valid for)
		void SetDate(double daysSinceJ2000);

		// Settings kept between runs (in settings.ini, beside imgui.ini): each by its key, read
		// from and written to where it is kept. Those of the renderers made once the catalogues
		// load are only listed once they exist.
		struct Setting
		{
			std::string key;
			std::function<std::string()> get;
			std::function<void(const std::string&)> set;
		};
		[[nodiscard]] std::vector<Setting> GetSettings();
		// Sets each setting listed that the file had (those not listed yet are kept for later)
		void ApplySettings();
		void SaveSettings();

		// A saved view: where the camera is (following a body, or at a point), how it is turned and
		// the date
		struct Bookmark
		{
			std::string name;
			std::string body; // Followed, or empty
			glm::dvec3 origin{ 0.0 };
			float zoom = 1.0f;
			float pitch = 0.0f, yaw = 0.0f;
			double days = 0.0;
		};
		[[nodiscard]] Bookmark MakeBookmark(const std::string& name) const;
		void GoToBookmark(const Bookmark& bookmark);
		// Saves the current view as a bookmark (named after the date if the name is empty)
		void AddBookmark(std::string name);
		// What a named body is ("Planet", "Moon of Jupiter", ...)
		static std::string GetBodyKind(const NamedBody& namedBody);

		// ---- The interface (Application/UI/): a heads-up display over the full-window viewport ----

		// Something the user can do, from a key, the toolbar, the menus or the help: defined once
		// here so they all agree
		struct Action
		{
			const char* id = "";
			const char* label = "";
			const char* icon = nullptr;
			const char* tooltip = nullptr;
			DH::KeyCode key = DH::KeyCode::UNKNOWN;
			// Held with the key: Cmd on macOS, Ctrl elsewhere
			bool command = false;
			const char* keyName = nullptr; // As shown ("Space", "F1", ...); the key's letter if null
			std::function<void()> run;
			std::function<bool()> isOn;      // For toggles
			std::function<bool()> available; // Shown and usable (always if empty)
		};
		void CreateActions();
		[[nodiscard]] const Action* FindAction(const char* id) const;
		[[nodiscard]] static std::string GetShortcutText(const Action& action);
		// The action's toggle as an icon button (with its name and shortcut as its tooltip)
		void ActionButton(const char* id);
		// The action's toggle as a menu item (with its shortcut)
		void ActionMenuItem(const char* id);

		// The viewport: the scene's image over the whole window, with its labels and selection
		void RenderViewportWindow();
		// The heads-up display
		void RenderHud();
		void RenderTopBar();
		void RenderMainMenu();
		void RenderSearch(float width);
		void RenderSearchResults(ImVec2 position, float width);
		void ActivateSearchEntry(const UI::SearchEntry& entry);
		// (Re)builds the search index: the bodies, and the landmarks once the catalogues load
		void BuildSearchIndex();
		// Where the camera is, as a trail of places that can be clicked to go back up
		void RenderBreadcrumb();
		void RenderTimeBar();
		void RenderLayerBar();
		void RenderSkyLayers();
		// What the camera is doing (travelling, following), with a button to stop it
		void RenderStatus();
		void RenderInfoCard();
		void RenderBodyInfo(const NamedBody& namedBody);
		void RenderLandmarkInfo(const CatalogueLandmark& landmark);
		void RenderSpacecraftInfo(const Spacecraft& craft);
		void RenderSatelliteInfo(const Satellite& satellite);
		// A row of the info card's table (only the first few until it is expanded)
		void InfoRow(const char* label, const std::string& value);
		void RenderBrowseWindow();
		void RenderBodyTree();
		void RenderPlaces();
		void RenderBookmarks();
		// The events tab: eclipses, transits, oppositions, conjunctions and comets' perihelia around
		// the simulation's date (Application/UI/Events.cpp)
		void RenderEvents();
		// Goes to where (and when) an event is best seen, paused at its greatest
		void GoToEvent(const Universe::SkyEvent& event);
		// Following a body (by name) from a direction (unit, world axes) at a zoom (of its radii), at a
		// time (or now, if NaN)
		void GoToView(const std::string& body, const glm::dvec3& toCamera, float zoomRadii, double days);
		// The tonight tab: what can be seen from the observer's place on the night of the
		// simulation's date (Application/UI/Tonight.cpp)
		void RenderTonight();
		// The developer window's frame timings (Application/UI/Developer.cpp)
		void RenderPerformance();
		// At the start of each frame: vsync, the frame rate cap and the adaptive quality
		void PaceFrame();
		void RenderTonightPlace();
		// The tours tab, and the tour playing (Application/UI/Tours.cpp)
		void RenderTours();
		void StartTour(size_t index);
		void StopTour();
		// Moves the tour on (each frame), and draws its caption
		void UpdateTour();
		void RenderTourCaption();
		void RenderSettingsDrawer();
		void RenderHelpWindow();
		void RenderAboutWindow();
		void RenderDeveloperWindow();
		void RenderCameraReadout();
		// Selects a body or landmark (showing its info card)
		void SelectBody(size_t index);
		void SelectLandmark(size_t index);
		// Goes to a body or landmark, selecting it
		void GoToBody(size_t index);
		void GoToLandmark(size_t index);
		// The solar system from above the inner planets ("Reset camera")
		void GoToOverview();
		// Resets these settings to how they were before the settings file was read
		void ResetSettings(std::initializer_list<const char*> keys);
		// Notes each setting's value before the settings file is applied, for ResetSettings
		void RecordDefaultSettings();
		void ShowToast(std::string text, UI::Toasts::Kind kind = UI::Toasts::Kind::Info);
		// The heads-up display's distance from the window's edges (points)
		[[nodiscard]] float GetHudMargin() const;

		// Saves the viewport (as last rendered) as a PNG in the screenshot folder
		void SaveScreenshot();
		// Names the bodies over the viewport (inside its ImGui window)
		void DrawLabels();
		// Clicking a body (or its label) in the viewport selects it and opens a menu for it at the
		// cursor (inside the viewport's ImGui window)
		void UpdateBodySelection();
		// The named body (an index into namedBodies) nearest the camera along the ray through a
		// point in the viewport (in [0, 1] from its top left). Small bodies are picked within a few
		// pixels of them.
		[[nodiscard]] std::optional<size_t> PickBody(glm::vec2 point) const;
		// The bodies whose shadows are drawn this frame: those that look largest from the camera's
		// centre (the body in view, its planet and neighbouring moons)
		void SetOccluders(FrameUniforms& frame) const;
		// Marks the camera's orbit centre over the viewport (inside its ImGui window)
		void DrawCrosshair();

		// The universe around the solar system (from the catalogues), drawn behind it. The solar
		// system itself is only drawn while the camera is near enough to see anything of it.
		void RenderUniverse(DH::CommandList& cmd, double deltaTime);
		// The constellations and sky grid (inside a pass into the viewport), fading out as the
		// camera leaves the Sun's neighbourhood
		void RenderSkyLines(DH::CommandList& cmd);
		[[nodiscard]] float GetSkyLinesPresence() const;
		// Names the constellations over the viewport (inside its ImGui window)
		void DrawConstellationLabels();
		// Names the planets of the planetary system shown close up
		void DrawExoplanetLabels();
		// Names the catalogue's landmarks over the viewport (the brightest, largest and best known
		// that fit), inside its ImGui window. Clicking one opens a menu to go to it. Inside the solar
		// system, only a few of the sky's brightest are named, around the bodies' own labels.
		void DrawUniverseLabels();
		// Clicking a landmark's label, or the sky near one that can be seen (where no body of the
		// solar system is), selects it and opens a menu for it. Returns whether a landmark was
		// clicked (so no body is selected by the click).
		bool UpdateLandmarkSelection();
		// The landmark that can be seen nearest a point in the viewport (screen coordinates), within
		// a few pixels of it or inside its disc, favouring the more prominent
		[[nodiscard]] std::optional<size_t> PickLandmark(glm::vec2 point) const;
		// Where a position of the universe (parsecs from the Sun) is on screen, if in front of the
		// camera
		[[nodiscard]] std::optional<glm::vec2> ProjectLandmark(const glm::dvec3& position) const;
		// The discs of the solar system's bodies on screen (centre, radius in pixels) at least a pixel
		// across, which hide the sky behind them
		[[nodiscard]] std::vector<glm::vec3> GetBodyDiscs() const;
		// How far from the Sun the camera is (world units)
		[[nodiscard]] double GetSunDistance() const;
		// The camera's centre in the universe: parsecs from the Sun (see universeAnchor)
		[[nodiscard]] glm::dvec3 GetUniverseCentre() const;
		// Whether the solar system is drawn (the camera is near enough to it)
		[[nodiscard]] bool IsSolarSystemShown() const;
		// Travel to a landmark, at a zoom to suit it
		void GoToLandmark(const CatalogueLandmark& landmark);
		// Moves the landmarks that are stars to where their motions have them at the simulation's date
		void MoveLandmarks();

		// Shows another scene, swapping the camera to where it was in that scene
		void SetSceneMode(SceneMode mode);
		[[nodiscard]] static const char* GetSceneName(SceneMode mode);
		// Shows another galaxy: its parameters and stars, from its first view
		void SetGalaxyType(GalaxyType type);
		// A galaxy's first view (and "Reset camera"): the whole galaxy, as it is usually seen
		[[nodiscard]] static CameraState GetGalaxyOverview(GalaxyType type);
		void RenderGalaxyTest(DH::CommandList& cmd, FrameUniforms& frame);
		void RenderGalaxyControls();
		// Marks the galaxy's centre, companions and (in the Milky Way) the Sun over the viewport
		// during the galaxy test (inside its ImGui window)
		void DrawGalaxyLabels();

		// The black hole's or pulsar's first view (and "Reset camera"): just above the disc (for
		// the black hole, as in Interstellar)
		[[nodiscard]] static CameraState GetCompactObjectOverview(SceneMode mode);
		[[nodiscard]] static CameraState GetCompactObjectOverview(CompactSystemType type);
		// Shows another system in the black hole or pulsar test: from its start, and its first view
		void SetCompactSystemType(CompactSystemType type);
		// The system shown in the black hole or pulsar test (whichever is shown)
		[[nodiscard]] CompactSystemType GetCompactSystemType() const;
		// Names the companion stars over the viewport (inside its ImGui window)
		void DrawCompactObjectLabels();
		// The renderer of the black hole or pulsar test (whichever is shown)
		[[nodiscard]] CompactObjectRenderer& GetCompactObjectRenderer() const;
		void RenderCompactObjectTest(DH::CommandList& cmd, FrameUniforms& frame, double deltaTime);
		void RenderCompactObjectControls();

		// Shows another nebula: its parameters, from its first view
		void SetNebulaType(NebulaType type);
		// A nebula's first view (and "Reset camera"): the whole nebula, as it is usually seen
		[[nodiscard]] static CameraState GetNebulaOverview(NebulaType type);
		void RenderNebulaTest(DH::CommandList& cmd, FrameUniforms& frame, double deltaTime);
		void RenderNebulaControls();
		// Names the nebula's stars over the viewport (inside its ImGui window)
		void DrawNebulaLabels();

		// Shows another star system: from its start, and its first view
		void SetStarSystemType(StarSystemType type);
		[[nodiscard]] static CameraState GetStarSystemOverview(StarSystemType type);
		void RenderStarTest(DH::CommandList& cmd, FrameUniforms& frame);
		void RenderStarControls();
		// Names the star system's bodies over the viewport (inside its ImGui window)
		void DrawStarLabels();

		// The current scene's first view (for "Reset camera" in the test scenes)
		[[nodiscard]] CameraState GetTestOverview() const;
		// The angle a pixel of the viewport's framebuffer subtends (radians) with a field of view
		// (degrees)
		[[nodiscard]] float GetPixelAngle(float fieldOfView) const;
		// The viewport's size in points (the framebuffer's, over the pixel scale): what the
		// interface over it (labels, picking) measures in
		[[nodiscard]] glm::vec2 GetViewportSize() const;
		// The angle a point of the viewport subtends (radians) with a field of view (radians): what
		// the renderers size their points and markers by
		[[nodiscard]] float GetPointAngle(float fieldOfView) const;

		// The camera works in render coordinates: world positions relative to cameraOrigin (kept at
		// the camera's centre each frame), which keeps them small enough for floats
		DH::Camera3D camera;
		glm::dvec3 cameraOrigin{ 0.0 };
		glm::mat4 projectionMatrix{ 1.0f };
		glm::mat4 viewProjection{ 1.0f };

		SceneContext sceneContext;
		sRef<DH::Buffer> frameUniformBuffer;

		sRef<DH::GPUMesh> gridMesh;
		sRef<DH::GraphicsPipeline> gridPipeline;

		sRef<StarRenderer> starRenderer;
		sRef<PlanetRenderer> planetRenderer;
		uRef<Universe::PlanetarySystem> solarSystem;
		std::vector<NamedBody> namedBodies;

		// The body that lights the scene (the Sun)
		sRef<CelestrialBody> lightSource;

		// Scene settings
		float exposure = 10.0f;
		float exposureAdaptation = 1.0f;
		// The aurorae's brightness (0 for none): exaggerated, as true aurorae are too faint to see
		// from space at a planet's exposure
		float auroraBrightness = 1.0f;
		// The glow around the solar system's brightest light, as scattered in a camera's lens (0 for none)
		float sceneBloom = 0.15f;
		uRef<BloomCompositor> finalCompositor;
		DH::PolygonMode polygonMode = DH::PolygonMode::Solid;
		double animationTime = 0.0;
		bool exoplanetHookDone = false; // Whether SV_EXOPLANET has been followed
		bool heldAnimation = false; // Whether the debug hook (SV_TIME) has set the animations' time
		// Simulated days per real second, run forwards (1) or backwards (-1) unless paused
		float daysPerSecond = 1.0f;
		int timeDirection = 1;
		bool paused = false;
		// The date typed to jump to, and whether it couldn't be read
		std::array<char, 32> dateInput{};
		bool dateInputInvalid = false;
		bool showGrid = true;
		bool showLabels = true;
		bool showOrbits = true;
		uRef<OrbitRenderer> orbitRenderer;
		std::vector<OrbitRenderer::Line> orbitLines; // This frame's
		// The asteroids and trans-Neptunian objects (from the catalogues, once loaded)
		uRef<SmallBodyRenderer> smallBodyRenderer;
		bool showSmallBodies = true;
		// The comets' comae and tails
		uRef<CometRenderer> cometRenderer;
		bool showCometTails = true;
		// The spacecraft's paths
		uRef<SpacecraftRenderer> spacecraftRenderer;
		bool showSpacecraft = true;
		bool showSatellites = true;
		// Profiling, time the solar system's pass in parts (see OnRender)
		bool profileSceneParts = true;
		AdaptiveResolution adaptiveResolution;
		uint64_t adaptiveFrame = 0;
		std::chrono::steady_clock::time_point nextFrameStart{};
		// Lines on the sky: the constellations and a coordinate grid, and the constellations' names
		uRef<SkyLinesRenderer> skyLines;
		bool showConstellations = false;
		SkyGrid skyGrid = SkyGrid::None;
		std::vector<std::pair<std::string, glm::dvec3>> constellationLabels;

		// The scene shown, and the camera of each scene (the one shown's is out of date). The test
		// scenes' renderers are created the first time they are shown.
		SceneMode sceneMode = SceneMode::SolarSystem;
		GalaxyType galaxyType{}; // The Milky Way
		uRef<GalaxyRenderer> galaxyRenderer;
		uRef<CompactObjectRenderer> blackHoleRenderer;
		uRef<CompactObjectRenderer> pulsarRenderer;
		// The systems they show (set as they are made)
		CompactSystemType blackHoleSystem{};
		CompactSystemType pulsarSystem{};
		NebulaType nebulaType{}; // The Crab
		uRef<NebulaRenderer> nebulaRenderer;
		StarSystemType starSystemType{}; // A red dwarf
		uRef<StarSystemRenderer> starSystemRenderer;
		// The star system's node (a body, or a pair's centre of mass) the camera follows, if any
		std::optional<size_t> starFocus;
		std::array<CameraState, (size_t)SceneMode::Count> sceneCameras{
			CameraState{}, GetGalaxyOverview(galaxyType), GetCompactObjectOverview(SceneMode::BlackHole),
			GetCompactObjectOverview(SceneMode::Pulsar), GetNebulaOverview(nebulaType), GetStarSystemOverview(starSystemType)
		};

		// The catalogues, parsed on a worker thread from the start, then drawn by universeRenderer
		std::future<Catalogue> pendingCatalogue;
		uRef<Catalogue> catalogue;
		uRef<UniverseRenderer> universeRenderer;
		bool showUniverse = true;
		UniverseView universeView; // This frame's
		double universeTime = 0.0;
		// The search ("Find anything") and the landmark whose menu is open
		std::array<char, 64> landmarkFilter{};
		UI::SearchIndex searchIndex;
		bool searchIndexHasCatalogue = false;
		bool searchOpen = false;    // The results are showing
		bool focusSearch = false;   // Put the cursor in the search field next frame
		int searchSelection = 0;    // The result Enter goes to
		std::vector<std::string> recentSearches; // Names gone to from the search, latest first
		std::optional<size_t> selectedLandmark;
		// The landmark last gone to (for the breadcrumb)
		std::optional<size_t> lastLandmark;
		std::vector<std::pair<glm::vec4, size_t>> landmarkLabelRects;
		double landmarkYears = 0.0; // When the landmarks were last moved to (Julian years since J2000.0)

		// The pixel scale the framebuffer is being resized to (see DisplaySettings::pixelScale)
		float pendingPixelScale = 1.0f;

		// ---- The window (Application/UI/Hud.cpp) ----
		// Puts the window in the display mode, and at the resolution, that the display settings
		// ask for (between the frames' interfaces)
		void UpdateWindowMode();
		// The resolutions to offer: for the window (those that fit on its monitor) or fullscreen
		[[nodiscard]] std::vector<Resolution> GetResolutions(bool windowed) const;
		// The window is to be resized to DisplaySettings::windowedHeight
		bool windowResizeRequested = false;
		bool windowModeStarted = false; // The saved display mode has been applied
		// The display mode last asked of the window, and when, to tell the window changing by itself
		// (macOS's green button) from it still getting there (macOS animates it)
		DH::DisplayMode requestedDisplayMode = DH::DisplayMode::Windowed;
		double displayModeRequestTime = -1.0e9;
		DH::Dimension2D requestedWindowSize{ 0, 0 }; // The back buffer size last asked for
		DH::Dimension2D lastWindowSize{ 0, 0 };      // The back buffer size last frame

		// Whether the cursor is over the viewport window (updated each ImGui frame)
		bool isViewportHovered = false;

		// The labels drawn this frame (min x, min y, max x, max y in screen coordinates), and the
		// named body each is for, so a label can be clicked to select its body
		std::vector<std::pair<glm::vec4, size_t>> labelRects;
		// The body whose menu is open (an index into namedBodies)
		std::optional<size_t> selectedBody;
		// What the info panel describes: the body or landmark last selected or gone to
		std::optional<size_t> infoBody;
		std::optional<size_t> infoLandmark;

		LoadStage loadStage = LoadStage::Start;
		uRef<SplashScreen> splashScreen;
		// When loading started, and the frames until the atmospheres are ready (precomputed in, or
		// loaded from the cache in, the Precompute frame; the next frame's PlanetRenderer::Prepare
		// waits for the GPU to finish a precomputation), when that is logged
		std::chrono::steady_clock::time_point loadStartTime = std::chrono::steady_clock::now();
		int framesUntilAtmospheresReady = 0;
		void LogLoadTime(const char* what) const;

		// ImGui keeps a pointer to the path of its settings file
		std::string imguiIniPath;
		std::filesystem::path settingsPath;
		SettingsEntries savedSettings; // As read at start up
		std::vector<Bookmark> bookmarks;
		std::array<char, 48> bookmarkName{};
		// A screenshot is taken at the start of the next frame (once the last has been drawn)
		bool screenshotRequested = false;
		// Each setting's value before the settings file was applied (see ResetSettings)
		SettingsEntries defaultSettings;

		// The events around the simulation's date (found on a worker thread), the date they were
		// searched around, and the kinds shown
		std::future<std::vector<Universe::SkyEvent>> pendingEvents;
		std::vector<Universe::SkyEvent> events;
		double eventsCentre = std::numeric_limits<double>::quiet_NaN();
		std::array<bool, (size_t)Universe::EventKind::Count> eventKindsShown{ true, true, true, true, true, true };

		// Where the tonight tab is seen from (its name, or "Custom place"), and that night's sky, worked
		// out on a worker thread whenever the night or the place changes
		struct TonightRow
		{
			std::string name;
			size_t body = SIZE_MAX;     // Into namedBodies, or
			size_t landmark = SIZE_MAX; // into the catalogue's landmarks
			double magnitude = 0.0;
			Universe::RiseTransitSet times;
			// When it is highest while the sky is dark (if it is up then), and where
			std::optional<double> best;
			Universe::SkyPlace bestAt;
		};
		struct TonightPass
		{
			std::string name;
			size_t body = SIZE_MAX;
			Universe::SatellitePass pass;
		};
		struct TonightSky
		{
			Universe::Observer observer;
			Universe::Night night;
			std::vector<TonightRow> rows; // Brightest first; those not up in the dark last
			std::vector<TonightPass> passes;
			bool withStars = false; // Worked out once the catalogue had loaded
		};
		Universe::Observer observer;
		std::string observerName = "London";
		std::future<TonightSky> pendingTonight;
		std::optional<TonightSky> tonight;

		// The tour playing (an index into the tours, Application/UI/Tours.cpp), its stop, and when the
		// stop began (s, ImGui time); and whether it was started by the debug hook
		std::optional<size_t> tour;
		size_t tourStop = 0;
		double tourStopTime = 0.0;
		bool tourPaused = false;

		// The interface's state
		std::vector<Action> actions;
		UI::Toasts toasts;
		bool hudHidden = false;        // H hides everything but the scene
		double hudHiddenTime = 0.0;
		bool idleFade = false;         // Fade the display while the mouse is still
		float hudAlpha = 1.0f;
		double lastActivityTime = 0.0;
		bool showSettings = false;
		float settingsSlide = 0.0f;    // The drawer's slide in, 0 to 1
		bool showHelp = false;
		bool showAbout = false;
		sRef<DH::Texture2D> aboutIcon; // Loaded when the About window is first opened
		bool showBrowse = false;
		bool showDeveloper = false;
		bool showImGuiMetrics = false;
		bool infoExpanded = false;     // The info card shows every row
		int infoRows = 0;              // Rows of the info card's table this frame (InfoRow)
		int infoRowsHidden = 0;
		float infoCardAlpha = 0.0f;
		bool firstRun = false;         // There was no settings file
		bool welcomeShown = false;
		bool catalogueToastShown = false;
		int browseTabRequest = -1;     // The browse window's tab to show next frame
		bool searchResultsHovered = false;
		// Sizes of the display's windows last frame, to place the others around them
		float topBarRightWidth = 0.0f;
		float timeBarHeight = 0.0f;
		float timeBarWidth = 0.0f;

		// Smooth camera travel to a body ("Go to"), which the camera then follows, or to a point
		bool isTravelling = false;
		sRef<CelestrialBody> travelBody;
		glm::dvec3 travelPoint{ 0.0 }; // When travelBody is null
		// Where travelBody was when the camera last moved towards it, so the camera moves with it
		glm::dvec3 travelBodyPosition{ 0.0 };
		float travelZoom = 0.0f;
		sRef<CelestrialBody> followBody;

		// The landmark the camera last went to, out in the universe: where it is from the Sun (pc)
		// and the render coordinates it was gone to at. The camera's centre in the universe is
		// measured from it (GetUniverseCentre), as the render coordinates are too coarse so far from
		// the Sun (a quarter of an Earth radius at the nearer pulsars, hundreds of a neutron star's
		// Schwarzschild radii) and are fixed to the solar system's barycentre, which the Sun (and so
		// the universe) wobbles about. Cleared on coming back to the solar system.
		std::optional<glm::dvec3> universeAnchor;
		glm::dvec3 universeAnchorOrigin{ 0.0 };
	};
}
