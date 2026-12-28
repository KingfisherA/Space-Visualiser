#pragma once
#include <optional>
#include <string>

namespace SV
{
	// Environment variables that start Space Visualiser in a given state, for checking changes
	// without clicking through the interface (each is read once, at start up):
	//
	//   SV_START=<body>          Start at a body of the solar system (Earth by default)
	//   SV_DATE=YYYY-MM-DD[ HH:MM]  Start at a date (UTC)
	//   SV_PAUSE=1               Start with time paused
	//   SV_ZOOM=<distance>       The camera's distance: in the body's radii (SV_START), parsecs
	//                            (SV_LANDMARK, SV_GALAXY) or Schwarzschild radii (SV_COMPACT)
	//   SV_TURN=<pitch>,<yaw>    Turn the camera (degrees)
	//   SV_SPIN=<degrees>        Keep turning the camera, this far a second
	//   SV_LANDMARK=<name>       Go to the first landmark of the catalogues with this in its name
	//   SV_EXOPLANET=<index>     With SV_LANDMARK at a planetary system: go on to this planet of it
	//   SV_GALAXY=<index>        Start in the galaxy test with this preset
	//   SV_COMPACT=<index>       Start in the black hole or pulsar test with this system
	//   SV_NEBULA=<index>        Start in the nebula test with this preset
	//   SV_STARS=<index>         Start in the star test with this system
	//   SV_STAR_VIEW=<index>     Show the stars' surfaces this way (StarSurfaceView)
	//   SV_SKY_GRID=<index>      Show the constellations and this sky grid (SkyGrid)
	//   SV_JUPITER=1             Draw Jupiter with its simulated clouds (0 without), whatever the settings
	//   SV_NO_BC7=1              Decode compressed textures on the CPU, as where the graphics device
	//                            doesn't have them
	//   SV_UI=<list>             Open windows: a comma separated list of settings, help, about,
	//                            browse, developer, events, tonight, hidden, or search=<text>
	//   SV_TOUR=<index>          Start playing this tour
	//   SV_SCREENSHOT=<seconds>  Save a screenshot this long after loading
	//   SV_TIME=<seconds>        Hold what is animated (surfaces, discs, orbits of the test scenes) at
	//                            this long after its start, so that images can be compared
	//   SV_PROFILE=<seconds>     Profile for this long after loading (and a second to settle), then
	//                            print the timings as CSV
	struct DebugHooks
	{
		std::optional<std::string> start;
		std::optional<std::string> date;
		bool pause = false;
		bool noBC7 = false;
		std::optional<double> zoom;
		std::optional<float> turnPitch, turnYaw;
		std::optional<std::string> landmark;
		std::optional<int> galaxy, compact, nebula, exoplanet, stars, starView, skyGrid, tour, jupiter;
		std::optional<std::string> ui;
		std::optional<double> screenshotAfter;
		std::optional<double> spin;
		std::optional<double> time;
		std::optional<double> profileFor;

		// Whether the interface list (SV_UI) has an entry
		[[nodiscard]] bool HasUi(const char* entry) const;
		// The text after "search=" in SV_UI, if any
		[[nodiscard]] std::optional<std::string> GetUiSearch() const;
	};

	// The hooks set in the environment (read on the first call)
	[[nodiscard]] const DebugHooks& GetDebugHooks();
}
