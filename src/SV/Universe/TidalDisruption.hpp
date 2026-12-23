#pragma once
#include <array>
#include <cstddef>

#include <glm/glm.hpp>

namespace SV
{
	// The points along the stream of gas drawn, of a disrupted star or from a donor (STREAM_POINTS in
	// Shaders/CompactObject.frag), and the sections of them that are each given a bounding sphere
	constexpr size_t STREAM_POINTS = 64;
	constexpr size_t STREAM_SECTION = 8;
	constexpr size_t STREAM_SECTIONS = STREAM_POINTS / STREAM_SECTION;

	// A star torn apart by a black hole's tide (a tidal disruption event). Lengths are in
	// Schwarzschild radii and times in the time light takes to cross one, so G M = 1/2.
	//
	// The star falls in on a parabola. Where the tide across it overcomes its own gravity (the tidal
	// radius), it is drawn out, and from its nearest point its gas follows orbits of its own (Kepler's,
	// with their spread of energies fixed there: Rees 1988). The half nearer the black hole is bound,
	// and falls back, its most tightly bound first; the other half escapes. Each orbit's far point
	// turns a little each time round (as general relativity has it), so the returning stream strikes
	// itself, and settles into a disc that flares and then fades as t^(-5/3), as the rest falls back.
	//
	// It is told in TIDAL_STORY_LENGTH real seconds, whatever the times really are (days to months), and the star
	// and its orbits' spread of energies are larger than a real star's, so that it all fits in one view.
	struct TidalParameters
	{
		float starRadius = 3.4f;
		float starTemperature = 5600.0f; // K
		float pericentre = 13.0f;        // The orbit's nearest point
		float tidalRadius = 32.0f;       // Where the star starts to be torn apart
		float boundOrbit = 38.0f;        // The semi-major axis of the most tightly bound gas
		float orbitAngle = 50.0f;        // Which way its nearest point is (degrees about y)
	};

	// How long the story takes (real seconds), and how much of its end is spent fading out
	constexpr double TIDAL_STORY_LENGTH = 64.0;
	constexpr double TIDAL_FADE = 3.0;

	// The names of the story's parts, for the interface, by when each starts (seconds)
	struct TidalChapter
	{
		double start;
		const char* name;
	};
	constexpr std::array<TidalChapter, 6> TIDAL_CHAPTERS = { {
		{ 0.0, "Approach" },
		{ 6.0, "Torn apart" },
		{ 12.0, "The debris streams out" },
		{ 24.0, "It falls back" },
		{ 32.0, "The stream strikes itself: the flare" },
		{ 50.0, "Fading" },
	} };

	// What is seen at a moment
	struct TidalState
	{
		// The star, while it is whole (radius 0 once it isn't): where it is, and its stretch along an axis
		glm::vec3 star{ 0.0f };
		float starRadius = 0.0f;
		glm::vec3 starAxis{ 1.0f, 0.0f, 0.0f };
		float starStretch = 1.0f;
		// The stream of its gas: xyz = points along it, w = its width; and its gas's density and
		// temperature there (of the stream's), and where it was in the star (in lengths of the star's
		// radius: its texture goes with it)
		std::array<glm::vec4, STREAM_POINTS> stream{};
		std::array<glm::vec4, STREAM_POINTS> gas{};
		float streamDensity = 0.0f; // 0 for none
		// The last of its points that has been back past the black hole: those up to it cross the rest
		size_t returned = 0;
		// The disc's share of its full size and brightness, and the flare's (0 to 1)
		float disc = 0.0f;
		float flare = 0.0f;
		float fade = 1.0f; // Of everything, at the story's ends
	};

	// The black hole's time (0 at the star's nearest) at a moment of the story (seconds)
	[[nodiscard]] double TidalTime(const TidalParameters& parameters, double seconds);
	// Where gas of a binding energy (`share`: 1 for the most tightly bound, 0 for a parabola, -1 for the
	// fastest escaping) is at a time, and how many times it has been round
	struct TidalOrbitPoint
	{
		glm::dvec2 position{ 0.0 }; // In the orbit's plane: x, z
		double turns = 0.0;         // 0 until it first comes back past its nearest point
	};
	[[nodiscard]] TidalOrbitPoint TidalOrbit(const TidalParameters& parameters, double share, double time);
	[[nodiscard]] TidalState GetTidalState(const TidalParameters& parameters, double seconds);
}
