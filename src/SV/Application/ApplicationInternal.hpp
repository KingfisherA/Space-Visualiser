#pragma once
// What the translation units of Application share (Application.cpp, and the interface's in
// Application/UI/): its constants and small helpers

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <optional>
#include <string>

#include <glm/glm.hpp>
#include <imgui.h>

#include "Dahlia/Scene/Camera3D.h"
#include "SV/Universe/CelestrialBody.hpp"
#include "SV/Universe/Coordinates.hpp"
#include "SV/Universe/Planet.hpp"
#include "SV/Universe/SolarSystem.hpp"
#include "SV/Universe/Satellite.hpp"
#include "SV/Universe/Spacecraft.hpp"
#include "SV/Universe/UniverseRenderer.hpp"

namespace SV
{
	// The glow added to the galaxy test (its renderer has none of its own)
	constexpr float GALAXY_TEST_BLOOM = 0.06f;
	constexpr float FOV = 45.0f;
	// The solar system spans millions of units, so the near and far planes are
	// fitted to the scene each frame: the near plane is this fraction of the
	// distance to the nearest surface
	constexpr float NEAR_PLANE_FRACTION = 0.05f;
	constexpr float MIN_NEAR_PLANE = 1e-6f;
	// Extents of a body in its radii: its surface (with the atmosphere), and
	// everything drawn around it (rings and coronae)
	constexpr float BODY_SURFACE_EXTENT = 1.02f;
	constexpr float BODY_BOUNDING_EXTENT = 10.0f;

	// The grid lies in the ecliptic, drawn at two scales a factor of 10 apart
	// (powers of 10 chosen from the zoom; the finer fades out as the camera zooms
	// out). Each scale is a square of GRID_LINES spacings around the camera's
	// centre, fading out GRID_FADE_SPACINGS from it.
	constexpr unsigned int GRID_LINES = 100;
	constexpr float GRID_FADE_SPACINGS = 40.0f;
	// The finer scale's spacing is at most the zoom divided by this
	constexpr float GRID_SPACINGS_PER_ZOOM = 30.0f;
	constexpr float GRID_OPACITY = 0.35f;

	// Orbit lines: their opacity at the body (planets' and moons'), fading in as an
	// orbit grows from ORBIT_MIN_PIXELS to ORBIT_FULL_PIXELS across (its semi-major
	// axis on screen), and out as the camera comes within ORBIT_NEAR_RADII to
	// ORBIT_FAR_RADII of the body's radius (where the line would cross its disc)
	constexpr float ORBIT_OPACITY = 0.45f;
	constexpr float MOON_ORBIT_OPACITY = 0.35f;
	constexpr float ORBIT_MIN_PIXELS = 12.0f;
	constexpr float ORBIT_FULL_PIXELS = 40.0f;
	constexpr float ORBIT_NEAR_RADII = 3.0f;
	constexpr float ORBIT_FAR_RADII = 12.0f;
	const glm::vec3 PLANET_ORBIT_COLOUR(0.45f, 0.62f, 1.0f);
	const glm::vec3 DWARF_PLANET_ORBIT_COLOUR(0.78f, 0.64f, 0.46f);
	const glm::vec3 MOON_ORBIT_COLOUR(0.66f, 0.68f, 0.74f);
	const glm::vec3 COMET_ORBIT_COLOUR(0.45f, 0.85f, 0.8f);
	// Earth satellites' orbits, fainter than moons' (there are many): but for the one
	// followed, drawn as a moon's
	const glm::vec3 SATELLITE_ORBIT_COLOUR(0.59f, 0.94f, 0.75f);
	constexpr float SATELLITE_ORBIT_OPACITY = 0.12f;

	// The constellations and sky grids fade out as the camera goes from this far
	// from the Sun (pc) to the next, where the sky's directions stop matching its
	// stars
	constexpr double SKY_LINES_FADE_START = 0.3;
	constexpr double SKY_LINES_FADE_END = 1.0;

	// The time scale's range (simulated days per second): up to a year a second
	constexpr float MIN_DAYS_PER_SECOND = 1.0f / 86400.0f; // Real time
	constexpr float MAX_DAYS_PER_SECOND = 3650.0f;

	// The bodies of the solar system that are dwarf planets (the rest that orbit
	// the Sun are planets)
	inline bool IsDwarfPlanet(const std::string& name)
	{
		static const char* const DWARF_PLANETS[] = { "Pluto", "Ceres", "Vesta",
													 "Pallas", "Eris", "Haumea",
													 "Makemake", "Sedna" };
		for (const char* dwarf : DWARF_PLANETS)
			if (name == dwarf)
				return true;
		return false;
	}

	// About 300 m: the smallest moons are a kilometre or two across
	constexpr float MIN_ZOOM = 5e-5f;
	// Out past the most distant galaxies of the catalogues (1.5 Gpc)
	constexpr float MAX_ZOOM = (float)(1.5e9 * PARSEC_IN_UNITS);
	// Closest zoom to the body being followed, in its radii
	constexpr float MIN_ZOOM_PER_RADIUS = 1.1f;

	// Camera input
	constexpr float WHEEL_ZOOM_STEP =
		0.1f; // Fraction of the distance per wheel notch
	constexpr float TRACKPAD_ZOOM_STEP = 0.02f; // Per point of two finger scrolling
	constexpr float PINCH_ZOOM_SCALE = 2.0f;    // Per unit of pinch magnification
	constexpr float DRAG_ZOOM_SCALE = 5.0f; // Per window height of Shift + dragging
	constexpr float TRACKPAD_ORBIT_SCALE =
		1.0f; // Relative to dragging the same distance
// Pan speed per unit of zoom distance, so panning moves the view by a similar
// amount at any distance
	constexpr float PAN_ACCELERATION_PER_ZOOM = 6.0f;
	// W/A/S/D move the camera's centre this many zooms (its distance from the
	// centre), or distances to the nearest surface if that is nearer, per second
	constexpr float KEY_MOVE_SPEED = 1.0f;
	// "Go to" zoom distance per unit of the body's radius
	constexpr float GO_TO_ZOOM = 6.0f;
	// Fraction of the remaining distance (and log zoom) covered each 1/60 s when
	// travelling to a body
	constexpr float TRAVEL_RATE = 0.11f;
	// "Reset camera" zoom: the inner solar system, around the Sun
	// Going to a spacecraft shows its path around it (world units: 0.3 AU)
	constexpr double SPACECRAFT_GO_TO_ZOOM = 0.3 * Universe::AU_IN_UNITS;
	// A satellite is gone to from this far (world units: Earth radii), with Earth's
	// limb behind it
	constexpr double SATELLITE_GO_TO_ZOOM = 0.12;
	constexpr double OVERVIEW_ZOOM = 4.0 * Universe::AU_IN_UNITS;
	// Travelling further than this (AU) zooms out on the way, to this fraction of
	// the distance left, so the destination stays in view rather than rushing past
	constexpr double FAR_TRAVEL = 1000.0;
	constexpr double FAR_TRAVEL_ZOOM = 0.6;
	constexpr double FAR_TRAVEL_RATE = 0.045; // As TRAVEL_RATE

// The universe: the solar system is drawn while the camera is within
// SOLAR_SYSTEM_EXTENT of the Sun (AU), and the Sun drawn as a star of the
// universe from SUN_POINT_START (its glare fading out as it does)
	constexpr double SUN_POINT_START = 2000.0;
	constexpr double SOLAR_SYSTEM_EXTENT = 20000.0;
	// Universe landmarks: at most this many labels (see
	// UniverseRenderer::GetProminence for which), or this many inside the solar
	// system (around its own labels)
	constexpr size_t MAX_LANDMARK_LABELS = 60;
	constexpr size_t MAX_SKY_LABELS = 20;
	// Clicking the sky picks a landmark within this many pixels
	constexpr float LANDMARK_PICK_PIXELS = 10.0f;
	// Landmarks near the cursor are picked by their prominence (up to this) less
	// twice their distance from it in LANDMARK_PICK_PIXELS
	constexpr float LANDMARK_PICK_MAX_PROMINENCE = 4.0f;
	constexpr const char* LANDMARK_MENU = "LandmarkMenu";
	// "Go to" a landmark: the zoom (in its radii, or parsecs for points)
	constexpr double LANDMARK_ZOOM_RADII = 3.0;
	constexpr double LANDMARK_POINT_ZOOM = 2.0;
	constexpr size_t MAX_SEARCH_RESULTS = 200;

	// The galaxy test works in parsecs: zoom limits, the near plane as a fraction
	// of the zoom, and how far past the galactic centre anything is drawn (each
	// galaxy's first view is in its GalaxyPreset)
	constexpr float GALAXY_MIN_ZOOM = 20.0f;
	constexpr float GALAXY_MAX_ZOOM = 500000.0f;
	constexpr float GALAXY_NEAR_PLANE_FRACTION = 1e-3f;
	constexpr float GALAXY_EXTENT = 100000.0f; // Past the Small Magellanic Cloud

// The black hole and pulsar tests work in Schwarzschild radii: zoom limits
// (outside the horizon or the star), the field of view (degrees) and the first
// views (just above the disc: for the black hole, as in Interstellar)
	constexpr float BLACK_HOLE_MIN_ZOOM = 2.0f;
	constexpr float PULSAR_MIN_ZOOM = 4.0f;
	constexpr float COMPACT_OBJECT_MAX_ZOOM = 3000.0f; // (Out past the triples' third stars)
	constexpr float COMPACT_OBJECT_FOV = 50.0f;
	constexpr float BLACK_HOLE_OVERVIEW_ZOOM = 22.0f;
	constexpr float BLACK_HOLE_OVERVIEW_PITCH = 3.0f;
	constexpr float PULSAR_OVERVIEW_ZOOM = 45.0f;
	constexpr float PULSAR_OVERVIEW_PITCH = 12.0f;

	// The nebula test works in parsecs (each nebula's first view is in its
	// NebulaPreset)
	constexpr float NEBULA_MIN_ZOOM = 0.2f;
	constexpr float NEBULA_MAX_ZOOM = 300.0f;

	// The star test works in solar radii: zoom limits (outside the body followed,
	// at least STAR_MIN_ZOOM_PER_RADIUS of its radius from its centre), and the
	// field of view (degrees)
	constexpr float STAR_MIN_ZOOM = 0.002f;
	constexpr float STAR_MIN_ZOOM_PER_RADIUS = 1.15f;
	constexpr float STAR_MAX_ZOOM = 2.0e6f;
	constexpr float STAR_FOV = 45.0f;
	constexpr double SOLAR_RADII_PER_AU = 215.032;

	// Camera3D can only be turned by input, which it eases out over the following
	// frames, so turn it with one impulse and run the easing to its end: the angle
	// turned is the impulse's velocity times dt / (1 - decay)
	inline void TurnCamera(DH::Camera3D& camera, const float pitchDegrees,
						   const float yawDegrees)
	{
		constexpr float DT = 1.0f / 60.0f;
		const float scale =
			(1.0f - camera.GetDecayFactor()) / (DT * camera.GetPitchYawAcc());
		camera.UpdateMovement(glm::vec2(yawDegrees * scale, -pitchDegrees * scale),
							  DH::MouseButton::Left);
		for (int i = 0; i < 400; i++)
			camera.UpdateCamera(DT);
	}

	// The camera's pitch and yaw (degrees) that put it in a direction from its
	// centre (a unit vector, world axes), as Camera3D places it:
	// (-cos p sin y, sin p, cos p cos y)
	inline glm::vec2 GetPitchYaw(const glm::dvec3& toCamera)
	{
		const glm::dvec3 d = glm::normalize(toCamera);
		return { (float)glm::degrees(std::asin(std::clamp(d.y, -1.0, 1.0))),
				 (float)glm::degrees(std::atan2(-d.x, d.z)) };
	}

	// The browse window's tabs (Application/UI/Browse.cpp)
	enum BrowseTab
	{
		BROWSE_TAB_BODIES,
		BROWSE_TAB_PLACES,
		BROWSE_TAB_BOOKMARKS,
		BROWSE_TAB_EVENTS,
		BROWSE_TAB_TONIGHT,
		BROWSE_TAB_TOURS,
		BROWSE_TAB_COUNT
	};

	// The crosshair at the camera's orbit centre, in pixels: the length of each
	// arm, the gap between the arms and the centre, and the lines' thickness
	constexpr float CROSSHAIR_ARM = 8.0f;
	constexpr float CROSSHAIR_GAP = 3.0f;
	constexpr float CROSSHAIR_THICKNESS = 1.5f;

	// Body labels: a dot for bodies smaller than this on screen, and no label for
	// bodies larger than this fraction of the viewport's height. Labels that would
	// overlap one already drawn (larger bodies are labelled first) are left out.
	constexpr float LABEL_DOT_RADIUS = 2.5f;
	constexpr float LABEL_MAX_DISC_FRACTION = 0.25f;
	constexpr float LABEL_PADDING = 3.0f;

	// Selecting a body by clicking it: bodies smaller than this on screen (pixels,
	// as a radius) are picked within it, and the selected body is ringed this far
	// outside its disc
	constexpr float PICK_RADIUS_PIXELS = 6.0f;
	constexpr float SELECTION_RING_GAP = 4.0f;
	constexpr const char* BODY_MENU = "BodyMenu";

	// Whether a body is shown: a spacecraft only while its path covers the date, a
	// satellite only near its elements' epoch
	inline bool IsBodyShown(const CelestrialBody& body)
	{
		if (body.GetType() == CelestrialBodyType::Spacecraft)
			return static_cast<const Spacecraft&>(body).IsActive();
		if (body.GetType() == CelestrialBodyType::Satellite)
			return static_cast<const Satellite&>(body).IsActive();
		return true;
	}

	// The radius of everything drawn of a body's sphere: its atmosphere's top for
	// planets and moons
	inline float GetOuterRadius(const CelestrialBody& body)
	{
		const float radius = body.GetScale().x;
		if (body.GetType() == CelestrialBodyType::Planet ||
			body.GetType() == CelestrialBodyType::Moon ||
			body.GetType() == CelestrialBodyType::Comet)
		{
			const auto& atmosphere =
				static_cast<const Planet&>(body).GetAtmosphere()->GetAtmosphericData();
			return radius * atmosphere.topRadius / atmosphere.bottomRadius;
		}
		return radius;
	}

	// Days since J2000.0 (UTC) as a calendar date and time
	inline std::string FormatDate(const double days)
	{
		// From the Julian day (Fliegel and Van Flandern)
		const double julianDay = days + 2451545.0;
		const double shifted = julianDay + 0.5;
		const long z = (long)std::floor(shifted);
		const double fraction = shifted - z;
		long a = z + 32044;
		const long b = (4 * a + 3) / 146097;
		const long c = a - 146097 * b / 4;
		const long d = (4 * c + 3) / 1461;
		const long e = c - 1461 * d / 4;
		const long m = (5 * e + 2) / 153;
		const long day = e - (153 * m + 2) / 5 + 1;
		const long month = m + 3 - 12 * (m / 10);
		const long year = 100 * b + d - 4800 + m / 10;
		const long minutes = (long)std::floor(fraction * 1440.0);
		// Room for five longs at their widest, so GCC's -Wformat-truncation sees it can't be truncated
		char text[128];
		std::snprintf(text, sizeof(text), "%04ld-%02ld-%02ld %02ld:%02ld UTC", year,
					  month, day, minutes / 60, minutes % 60);
		return text;
	}

	// Days since J2000.0 (UTC) of a calendar date and time (Fliegel and Van
	// Flandern; the divisions truncate, as in C)
	inline double DaysFromDate(const long year, const long month, const long day,
							   const long hour, const long minute)
	{
		const long a = (month - 14) / 12;
		const long julianDayNumber = (1461 * (year + 4800 + a)) / 4 +
									 (367 * (month - 2 - 12 * a)) / 12 -
									 (3 * ((year + 4900 + a) / 100)) / 4 + day -
									 32075;
		return (double)julianDayNumber - 0.5 + (hour + minute / 60.0) / 24.0 -
			   2451545.0;
	}

	// Reads "YYYY-MM-DD" or "YYYY-MM-DD HH:MM" (UTC) as days since J2000.0
	inline std::optional<double> ParseDate(const char* text)
	{
		int year = 0, month = 0, day = 0, hour = 0, minute = 0;
		const int read = std::sscanf(text, " %d-%d-%d %d:%d", &year, &month, &day,
									 &hour, &minute);
		if ((read != 3 && read != 5) || month < 1 || month > 12 || day < 1 ||
			day > 31 || hour < 0 || hour > 23 || minute < 0 || minute > 59)
			return std::nullopt;
		return DaysFromDate(year, month, day, hour, minute);
	}

	constexpr double ANIMATION_SPEED = 0.2;
	// Earth's clouds drift once around its surface in this many days (eastwards, as the westerlies
	// blow): slow enough that the map still reads as weather over the continents
	constexpr double CLOUD_DRIFT_DAYS = 45.0;
	constexpr double MAX_FRAME_TIME = 0.1;
	constexpr double SECONDS_PER_DAY = 86400.0;

	// The splash screen shows for at least this long, and stops waiting for
	// textures after the longest time (planets are drawn black until their maps
	// load)
	constexpr double MIN_SPLASH_SECONDS = 1.5;
	constexpr double MAX_SPLASH_SECONDS = 15.0;

	// The top left of the viewport image in screen coordinates, inside the
	// viewport's ImGui window (the image fills the window's content region at the
	// framebuffer's size)
	inline glm::vec2 GetViewportImageOrigin()
	{
		const ImVec2 windowPos = ImGui::GetWindowPos();
		const ImVec2 start = ImGui::GetCursorStartPos();
		return { windowPos.x + start.x - ImGui::GetScrollX(),
				 windowPos.y + start.y - ImGui::GetScrollY() };
	}

	// The settings drawer's width (in font sizes)
	constexpr float SETTINGS_DRAWER_WIDTH = 23.0f;

	// A distance (world units) in the unit that suits it (Application/UI/InfoCard.cpp)
	std::string FormatLength(double units);
	// The icon for a kind of body (Application/UI/InfoCard.cpp)
	const char* GetBodyIcon(CelestrialBodyType type);
} // namespace SV
