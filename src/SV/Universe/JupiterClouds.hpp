#pragma once
#include <array>
#include <cstdint>
#include <random>
#include <vector>

#include <glm/glm.hpp>

#include "Dahlia/Utilities/Memory.h"
#include "SV/Graphics/SceneContext.hpp"

namespace DH
{
	class BindGroup;
	class BindGroupLayout;
	class Buffer;
	class CommandList;
	class Framebuffer;
	class GraphicsPipeline;
	class Sampler;
	class Texture2D;
}

namespace SV
{
	// Jupiter's zonal winds. Latitudes in radians, speeds in radians (of the planet's radius) an hour,
	// eastwards, against its magnetic field's rotation (System III).
	[[nodiscard]] double GetJupiterWind(double latitude);

	enum class JupiterVortexKind
	{
		GreatRedSpot,
		WhiteOval,    // Anticyclones (Oval BA, the "string of pearls")
		BrownBarge,   // Cyclones of the North Equatorial Belt, holes in the clouds above dark ones
		PolarCyclone, // Juno's, in rings around the poles
		Small,        // The rest: these come and go
	};

	struct JupiterVortex
	{
		JupiterVortexKind kind = JupiterVortexKind::Small;
		double longitude = 0.0; // -pi to pi, east positive
		double latitude = 0.0;
		// Of the ellipse its winds are fastest on
		float radiusEast = 0.0f;
		float radiusNorth = 0.0f;
		float speed = 0.0f; // Of those winds: positive anticlockwise, seen from above
		float tint = 0.0f;  // Of its clouds: 1 red to -1 white
		float depth = 0.0f; // 1 blue to -1 brown
		float strength = 1.0f; // 0 to 1, as it forms and fades

		// Where it wanders about, and how
		double homeLatitude = 0.0;
		double drift = 0.0; // Radians of longitude an hour
		float wander = 0.0f;
		float wanderPhase = 0.0f;
		float restingArea = 0.0f; // What it shrinks back to after absorbing another
		double age = 0.0;
		double lifetime = 0.0; // Hours (0 for those that last)

		[[nodiscard]] float GetArea() const { return radiusEast * radiusNorth; }
	};

	// Jupiter's vortices, as they drift with the winds, wander, form, fade and merge. The same seed
	// and steps give the same vortices.
	class JupiterVortices
	{
	public:
		// (MAX_VORTICES in Shaders/Include/JupiterClouds.glsl)
		static constexpr size_t MAX_VORTICES = 64;

		explicit JupiterVortices(uint32_t seed = 5);

		void Advance(double hours);
		// Adds one, unless there are MAX_VORTICES
		void Add(const JupiterVortex& vortex);

		[[nodiscard]] const std::vector<JupiterVortex>& Get() const { return vortices; }

	private:
		void Form(bool grown);
		void Merge();
		[[nodiscard]] double Random(double low, double high);

		std::minstd_rand random;
		std::vector<JupiterVortex> vortices;
	};

	// Jupiter's cloud tops, simulated on the GPU: tracers of the clouds (Shaders/Include/
	// JupiterClouds.glsl) are carried over a map of the planet by its jets, eddies and vortices, and
	// coloured into a map that takes the place of its photographed one.
	class JupiterClouds
	{
	public:
		// The map is `width` by half that
		explicit JupiterClouds(uint32_t width);
		~JupiterClouds();

		// The map's width for the volumetric quality
		[[nodiscard]] static uint32_t ChooseWidth();

		// Outside a render pass: moves the clouds on by this many seconds at `speed`. Until it is
		// ready, winds the clouds up from their first pattern instead, a few steps a call.
		void Update(DH::CommandList& cmd, double seconds, float speed);

		// Whether the clouds are wound up (the maps have no use before)
		[[nodiscard]] bool IsReady() const { return warmUpSteps <= 0; }
		[[nodiscard]] uint32_t GetWidth() const { return width; }
		// The clouds' display colours (as a photographed map), and their height in alpha
		[[nodiscard]] const sRef<DH::Texture2D>& GetColourMap() const { return colourMap; }
		// xyz = the wind (planet space, radians an hour), w = how turbulent it is
		[[nodiscard]] sRef<DH::Texture2D> GetWindMap() const;
		// x = the time (hours, wrapped at CLOCK_PERIOD), y = how long since the map's clouds were
		// last moved, for the planet's shader to carry them on by
		[[nodiscard]] glm::vec2 GetClock() const;

		static constexpr double CLOCK_PERIOD = 24.0 * 512.0;

	private:
		void DrawWind(DH::CommandList& cmd);
		void DrawStep(DH::CommandList& cmd, double hours, bool first);
		void DrawColours(DH::CommandList& cmd);

		uint32_t width, height;
		JupiterVortices vortices;
		double time = 0.0;    // Hours
		double pending = 0.0; // Hours not yet simulated
		double hoursSinceWind = 0.0;
		int warmUpSteps;
		bool started = false;

		sRef<DH::Sampler> sampler; // Bilinear, wrapping in longitude
		sRef<DH::Buffer> tables;
		sRef<DH::Buffer> vortexBuffer;
		sRef<DH::BindGroupLayout> tablesLayout, vortexLayout, stepLayout, imageLayout;
		sRef<DH::BindGroup> tablesGroup, vortexGroup;
		sRef<DH::GraphicsPipeline> windPipeline, stepPipeline, colourPipeline, levelPipeline;

		sRef<DH::Framebuffer> wind;                  // The wind, the clouds that form in it, and the vortices' share of them
		std::array<sRef<DH::Framebuffer>, 2> clouds; // The tracers now and a step before, swapped
		std::array<sRef<DH::BindGroup>, 2> stepGroups, cloudGroups; // Reading clouds[i]
		size_t latest = 0;

		sRef<DH::Texture2D> colourMap;
		sRef<DH::Framebuffer> colourTarget;
		// Its mip levels, each averaged into a texture of its own (a level can't be read while
		// another is drawn), then copied in
		struct Level
		{
			sRef<DH::Framebuffer> average;
			sRef<DH::BindGroup> source;
			sRef<DH::Framebuffer> target;
			sRef<DH::BindGroup> copy;
		};
		std::vector<Level> levels;
	};
}
