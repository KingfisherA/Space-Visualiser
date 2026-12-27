#include "JupiterClouds.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>

#include <glm/gtc/constants.hpp>

#include "Dahlia/Graphics/BindGroup.h"
#include "Dahlia/Graphics/Buffer.h"
#include "Dahlia/Graphics/CommandList.h"
#include "Dahlia/Graphics/Framebuffer.h"
#include "Dahlia/Graphics/GraphicsPipeline.h"
#include "Dahlia/Graphics/Texture.h"
#include "Dahlia/Platform/GPUContext.h"
#include "SV/Graphics/DisplaySettings.hpp"
#include "SV/Graphics/ShaderSources.hpp"

namespace SV
{
	namespace
	{
		constexpr double PI = glm::pi<double>();
		constexpr double DEGREES = PI / 180.0;
		constexpr double RADIUS_KM = 71492.0;
		// Metres a second to radians an hour
		constexpr double METRES_PER_SECOND = 3.6 / RADIUS_KM;

		// The tables' latitudes: a degree apart, from the north pole
		constexpr int LATITUDES = 181;

		// The winds' peaks (degrees, m/s), after the profile measured by Cassini (Porco et al. 2003)
		constexpr double JETS[][2] = {
			{ 90.0, 0.0 }, { 80.0, 4.0 }, { 74.0, -3.0 }, { 69.0, 16.0 }, { 65.0, -4.0 }, { 61.0, 16.0 }, { 57.5, 0.0 },
			{ 54.5, 20.0 }, { 51.0, -4.0 }, { 47.5, 28.0 }, { 44.5, -10.0 }, { 41.5, 22.0 }, { 38.5, -18.0 }, { 34.5, 32.0 },
			{ 31.0, -34.0 }, { 27.5, 25.0 }, { 23.7, 145.0 }, { 20.5, 15.0 }, { 17.3, -26.0 }, { 13.5, 5.0 }, { 10.0, 65.0 },
			{ 6.8, 106.0 }, { 3.0, 84.0 }, { 0.0, 78.0 }, { -4.0, 100.0 }, { -7.2, 138.0 }, { -11.0, 50.0 }, { -15.0, -10.0 },
			{ -19.3, -62.0 }, { -23.0, 0.0 }, { -26.6, 52.0 }, { -29.5, 5.0 }, { -32.3, -24.0 }, { -36.2, 36.0 }, { -39.0, -8.0 },
			{ -43.2, 38.0 }, { -47.5, -4.0 }, { -52.5, 40.0 }, { -56.5, 2.0 }, { -60.5, 32.0 }, { -64.5, 4.0 }, { -68.0, 20.0 },
			{ -73.0, -3.0 }, { -80.0, 5.0 }, { -90.0, 0.0 } };

		// How strongly eddies stir the clouds at a latitude (degrees, about 0 to 1)
		constexpr double EDDIES[][2] = {
			{ 90.0, 0.8 }, { 70.0, 0.9 }, { 62.0, 0.6 }, { 50.0, 0.6 }, { 41.0, 0.7 }, { 35.0, 0.6 }, { 31.0, 0.2 }, { 27.0, 0.2 },
			{ 22.0, 0.15 }, { 18.0, 0.4 }, { 14.0, 1.2 }, { 9.0, 1.1 }, { 5.0, 0.35 }, { 0.0, 0.12 }, { -6.0, 0.25 }, { -9.0, 0.45 },
			{ -14.0, 1.1 }, { -18.0, 0.6 }, { -22.0, 0.15 }, { -27.0, 0.15 }, { -31.0, 0.4 }, { -39.0, 0.6 }, { -50.0, 0.4 },
			{ -60.0, 0.6 }, { -70.0, 0.9 }, { -90.0, 0.8 } };

		// Eased between a table's entries, so its peaks are its entries (latitude in degrees)
		template<size_t N>
		double Interpolate(const double (&table)[N][2], const double latitude)
		{
			if (latitude >= table[0][0])
				return table[0][1];
			for (size_t i = 1; i < N; i++)
			{
				if (latitude < table[i][0])
					continue;
				const double t = (latitude - table[i][0]) / (table[i - 1][0] - table[i][0]);
				return table[i][1] + (table[i - 1][1] - table[i][1]) * t * t * (3.0 - 2.0 * t);
			}
			return table[N - 1][1];
		}

		// The colours of the darker and the brighter clouds at each latitude (display colours, of the
		// brightest cloud 1): the averages of the darker and brighter thirds of Cassini's map there
		constexpr uint32_t DARK_CLOUDS[LATITUDES] = {
			0x879895, 0x879895, 0x849694, 0x778D8D, 0x748D90, 0x6E8A91, 0x6F8B93, 0x6E898E, 0x6B8488, 0x6C8487,
			0x6D8485, 0x6E8383, 0x6D8281, 0x6E8280, 0x6E827F, 0x728580, 0x788982, 0x7B8B84, 0x7E8D85, 0x829087,
			0x829188, 0x819086, 0x879389, 0x90988B, 0x989B8B, 0x9B9C8B, 0x9A9B8A, 0x9B9A89, 0x999887, 0x9B9887,
			0x9E9A87, 0xA09B87, 0xA39C87, 0xA29A86, 0xA19985, 0xA29A85, 0xA39B85, 0xA59D86, 0xA99F88, 0xABA189,
			0xABA18A, 0xACA18A, 0xABA089, 0xADA18A, 0xB0A38D, 0xB4A68F, 0xB8A88F, 0xB8A890, 0xB7A890, 0xB9A88F,
			0xBAA98E, 0xBCAA8E, 0xBCA98C, 0xBBA98E, 0xBFAE93, 0xC4B39A, 0xC6B9A5, 0xD4CDC0, 0xDAD2C7, 0xDAD2C5,
			0xDCD6C8, 0xD6CBB7, 0xCBB99D, 0xC4AE8D, 0xC5AF8E, 0xCCB593, 0xD4B794, 0xD7C6B0, 0xDFD2C0, 0xDDC9AD,
			0xD3BD99, 0xCFB487, 0xC49E6C, 0xBF9560, 0xBA925D, 0xB9925E, 0xB9925E, 0xB89460, 0xB7915E, 0xBA935F,
			0xB99360, 0xB3966C, 0xB5A07E, 0xB3AB97, 0xC2BDAD, 0xD6CFBF, 0xDDD8CB, 0xDEDBD0, 0xDFDCD2, 0xE1DED4,
			0xE8E4D9, 0xE8E3D9, 0xE8E4DA, 0xECEAE2, 0xECEDE9, 0xE8E9E6, 0xDEE0DD, 0xD4CDBF, 0xD8C5A8, 0xCFB996,
			0xC7AD85, 0xC2A67C, 0xBFA075, 0xC7A679, 0xD0B184, 0xCAA879, 0xC6A577, 0xBA9B71, 0xC1A57B, 0xC1A57D,
			0xCCA87D, 0xD8B891, 0xE3CBAB, 0xEEE4D2, 0xEFE7DB, 0xEEE8DD, 0xEBE4D9, 0xE1D7C7, 0xDED0BB, 0xD7C8B3,
			0xD4C5B0, 0xD5C7B2, 0xD7C9B5, 0xD4C4AE, 0xCFC0AA, 0xCABAA4, 0xC8B8A0, 0xC3B39C, 0xC3B59E, 0xC5B7A1,
			0xC0B099, 0xC1B097, 0xBAA990, 0xB3A288, 0xB19F84, 0xB09F86, 0xB4A38A, 0xB8A890, 0xBBAD96, 0xBAAC96,
			0xB9AB96, 0xB8AB96, 0xB6A992, 0xB2A38B, 0xAE9F86, 0xA99B84, 0xA69982, 0xA39882, 0xA39781, 0x9F967F,
			0x9F9780, 0x99947E, 0x8D8B77, 0x848474, 0x7C7F71, 0x7B7E72, 0x777E72, 0x778076, 0x7A837A, 0x7C867C,
			0x7B857C, 0x7C867D, 0x78847B, 0x74837B, 0x70827B, 0x6F827B, 0x6F827B, 0x6D817B, 0x6F837C, 0x6F837D,
			0x6E837E, 0x6F847D, 0x70847E, 0x70837F, 0x6E8280, 0x6E827F, 0x6D827F, 0x687F80, 0x677F81, 0x677F82,
			0x677F82
		};
		constexpr uint32_t BRIGHT_CLOUDS[LATITUDES] = {
			0x9CAAA5, 0x9CAAA5, 0x9AA9A5, 0x8FA3A2, 0x8BA1A2, 0x8BA1A2, 0x92A3A2, 0x8D9F9D, 0x819899, 0x869998,
			0x929E98, 0x8E9B95, 0x879792, 0x869690, 0x899790, 0x8B9890, 0x8E9A91, 0x959E92, 0x9BA295, 0xA2A799,
			0xA2A798, 0x9BA396, 0x9DA394, 0xA2A594, 0xA4A593, 0xA7A693, 0xACA996, 0xADAA97, 0xACA895, 0xADA895,
			0xB0A995, 0xB3AB96, 0xB6AD96, 0xB3AA94, 0xB2A991, 0xB3A990, 0xB3A990, 0xB6AB91, 0xBBAF94, 0xBEB196,
			0xC3B498, 0xC6B79B, 0xC8B99D, 0xCABAA0, 0xCDBDA3, 0xCEBFA5, 0xCFBFA4, 0xCFBFA4, 0xD1C1A6, 0xD1BFA3,
			0xCFBDA0, 0xD0BC9E, 0xD0BC9D, 0xD6C2A3, 0xDFCCAE, 0xE4D4B9, 0xEADFCC, 0xF1EEE4, 0xF0EBE0, 0xF0ECE1,
			0xEBE6D8, 0xE5DAC6, 0xD8C8AD, 0xCFBD9C, 0xD4C1A0, 0xE2D0B1, 0xE9E0CA, 0xF3F3EA, 0xFCF4E4, 0xF4E8D0,
			0xE3D0AD, 0xE0C89B, 0xD8BC8A, 0xD9BD8B, 0xDABE8B, 0xD7B885, 0xD4B481, 0xD9B781, 0xD8B985, 0xD6BB8C,
			0xD4BA8C, 0xD8BB8E, 0xDEC39A, 0xEFD7B0, 0xF8E9C9, 0xFAEFD6, 0xFAF1DD, 0xFCF4E2, 0xFBF4E4, 0xFDF8E8,
			0xFEFAEA, 0xFEF9EA, 0xFDF8EB, 0xFEFCF3, 0xFDFEFA, 0xFEFEFC, 0xFEFEFA, 0xF8F3E5, 0xEDDEC4, 0xE6D1AC,
			0xE4CBA0, 0xEBD4A9, 0xEDE1BB, 0xE9DBB7, 0xE6D4AE, 0xE3CEA5, 0xE5D0A6, 0xE5CC9E, 0xE7CD9F, 0xE1CAA0,
			0xE4D8B6, 0xE5DCC0, 0xEDE7D3, 0xF8F5E9, 0xF9F6EC, 0xFAF6EC, 0xFCFAF2, 0xFBF7EA, 0xFAF2DF, 0xF9F2E1,
			0xF8F4E5, 0xF7F1E0, 0xF3ECDB, 0xF4EDDD, 0xF3ECDA, 0xF0E7D3, 0xEDE2CB, 0xEBE0C9, 0xE4D5BD, 0xD9CAB2,
			0xD7C8B0, 0xD3C5AE, 0xCCBDA3, 0xCBBA9F, 0xCEBEA2, 0xD2C2A9, 0xD1C3AB, 0xCEC2AD, 0xC9BDA8, 0xC4B6A1,
			0xC4B7A2, 0xC4B6A0, 0xC1B39C, 0xBCAC93, 0xB9A98F, 0xB6A78E, 0xB4A58D, 0xB0A38B, 0xAFA38B, 0xAEA28A,
			0xADA38A, 0xA8A289, 0xA09B84, 0x9E9A84, 0x9B9984, 0x979783, 0x939585, 0x939989, 0x979D8E, 0x9A9F91,
			0x9BA091, 0x9BA192, 0x9CA394, 0x98A091, 0x8F9A8E, 0x87968C, 0x87968B, 0x8C998C, 0x919C8E, 0x8F9B8D,
			0x8C9C8E, 0x8B9C8E, 0x85978C, 0x81948B, 0x82958D, 0x839790, 0x869A91, 0x82988E, 0x7E938A, 0x7F938A,
			0x7F938A
		};

		// Mirrors JupiterTables in Shaders/Include/JupiterClouds.glsl (std140)
		struct JupiterTables
		{
			glm::vec4 dark[LATITUDES];   // rgb = the darker clouds' colour, a = the wind (radians an hour)
			glm::vec4 bright[LATITUDES]; // rgb = the brighter clouds', a = the wind's stream function
			glm::vec4 eddies[LATITUDES]; // x = how strong they are
		};

		// Mirrors JupiterVortices in Shaders/Include/JupiterClouds.glsl (std140)
		struct VortexUniforms
		{
			glm::vec4 count; // x = how many there are
			struct
			{
				glm::vec4 centre; // xyz = its direction from the planet's centre, w = its latitude
				glm::vec4 shape;  // xy = its radii (east, north), z = its winds' speed, w = its strength
				glm::vec4 cloud;  // x = tint, y = depth, z = the wind it drifts with, w = kind
			} vortices[JupiterVortices::MAX_VORTICES];
		};

		// Mirrors JupiterStep in Shaders/Include/JupiterClouds.glsl
		struct JupiterStep
		{
			// The eddies and the clouds' detail are carried along by the jets in two layers that
			// take turns to start again (or the winds' shear would draw them out for ever): each
			// layer's age (hours, from its middle), and its seed
			glm::vec4 layers;  // xy = the first's age and seed, zw = the second's
			glm::vec4 weights; // xy = the layers' weights, z = the step (hours), w = 1 to start from the source
			glm::vec4 size;    // xy = 1 / the target's size, z = the festoons' turn (radians), w = the winds' time (hours)
		};

		// Mirrors JupiterLevel in Shaders/JupiterDownsample.frag
		struct JupiterLevel
		{
			glm::vec4 params; // xy = the target's size, z = 1 to average, 0 to copy
		};

		constexpr double HOURS_PER_SECOND = 1.6; // At a speed of 1
		constexpr double STEPS_PER_SECOND = 15.0;
		constexpr double MAX_STEPS_PER_SECOND = 60.0;
		// (As many as the longest frame, Application's MAX_FRAME_TIME, needs at the fastest)
		constexpr int MAX_STEPS_PER_UPDATE = 6;
		constexpr int WARM_UP_STEPS = 400;
		constexpr double WARM_UP_STEP = 0.3; // Hours
		constexpr double WIND_INTERVAL = 0.3; // Hours
		constexpr double LAYER_PERIOD = 90.0; // Hours
		constexpr uint32_t WIND_WIDTH = 2048;
		constexpr double GREAT_RED_SPOT_LATITUDE = -22.0;

		double Wrapped(const double angle)
		{
			return angle - 2.0 * PI * std::round(angle / (2.0 * PI));
		}

		void DrawFullScreen(DH::CommandList& cmd, DH::Framebuffer& target, const DH::GraphicsPipeline& pipeline,
							const std::initializer_list<const DH::BindGroup*> groups, const auto& constants)
		{
			DH::RenderPassDesc pass;
			pass.target = &target;
			pass.colourLoadOp = DH::LoadOp::DontCare;
			pass.depthLoadOp = DH::LoadOp::DontCare;
			cmd.BeginRenderPass(pass);
			cmd.BindPipeline(pipeline);
			uint32_t set = 0;
			for (const DH::BindGroup* group : groups)
				cmd.BindGroup(set++, *group);
			cmd.PushConstants(constants);
			cmd.Draw(3);
			cmd.EndRenderPass();
		}

		JupiterStep MakeStep(const double time, const double hours, const DH::Framebuffer& target)
		{
			JupiterStep step{};
			for (int i = 0; i < 2; i++)
			{
				const double turn = time / LAYER_PERIOD + 0.5 * i;
				const double fraction = turn - std::floor(turn);
				step.layers[2 * i] = (float)((fraction - 0.5) * LAYER_PERIOD);
				step.layers[2 * i + 1] = (float)(std::fmod(std::floor(turn), 1000.0) * 2.0 + i);
				step.weights[i] = (float)std::sin(PI * fraction); // (Their squares add up to 1)
			}
			step.weights.z = (float)hours;
			step.size = glm::vec4(1.0f / (float)target.GetWidth(), 1.0f / (float)target.GetHeight(),
								  (float)Wrapped(GetJupiterWind(7.0 * DEGREES) * time), (float)std::fmod(time, JupiterClouds::CLOCK_PERIOD));
			return step;
		}
	}

	double GetJupiterWind(const double latitude)
	{
		return Interpolate(JETS, latitude / DEGREES) * METRES_PER_SECOND;
	}

#pragma region Vortices

	JupiterVortices::JupiterVortices(const uint32_t seed) : random(seed)
	{
		// (Radii in degrees, speeds in m/s)
		auto Named = [this](const JupiterVortexKind kind, const double longitude, const double latitude, const double east, const double north,
							const double speed, const float tint, const float depth, const double wander)
		{
			JupiterVortex vortex;
			vortex.kind = kind;
			vortex.longitude = Wrapped(longitude * DEGREES);
			vortex.latitude = vortex.homeLatitude = latitude * DEGREES;
			vortex.radiusEast = (float)(east * DEGREES);
			vortex.radiusNorth = (float)(north * DEGREES);
			vortex.speed = (float)(speed * METRES_PER_SECOND);
			vortex.tint = tint;
			vortex.depth = depth;
			vortex.wander = (float)(wander * DEGREES);
			vortex.wanderPhase = (float)Random(0.0, 2.0 * PI);
			vortex.restingArea = vortex.GetArea();
			Add(vortex);
			return &vortices.back();
		};
		using Kind = JupiterVortexKind;
		// Those on the same latitude drift together
		Named(Kind::GreatRedSpot, 130.0, GREAT_RED_SPOT_LATITUDE, 9.4, 5.9, 115.0, 1.0f, 0.0f, 0.15)->drift = -3.0 * METRES_PER_SECOND;
		Named(Kind::WhiteOval, -60.0, -33.0, 3.6, 2.7, 95.0, -0.45f, 0.0f, 0.2)->drift = 5.0 * METRES_PER_SECOND;
		for (const double longitude : { -172.0, -157.0, -20.0, 54.0, 72.0, 86.0, 112.0, 168.0 })
			Named(Kind::WhiteOval, longitude, -40.6, Random(1.2, 1.7), Random(1.1, 1.4), 60.0, -1.0f, 0.0f, 0.15)->drift = 9.0 * METRES_PER_SECOND;
		for (const double longitude : { -165.0, -78.0, -10.0, 62.0, 141.0 })
			Named(Kind::BrownBarge, longitude, 15.2, Random(2.2, 3.4), Random(0.9, 1.2), 28.0, 0.35f, -1.0f, 0.15)->drift = -6.0 * METRES_PER_SECOND;
		// Juno's: eight cyclones around one in the north, five around one in the south
		for (const double pole : { 1.0, -1.0 })
		{
			const int count = pole > 0.0 ? 8 : 5;
			const double size = pole > 0.0 ? 1.7 : 2.2;
			Named(Kind::PolarCyclone, 0.0, pole * 89.6, size, size, pole * 70.0, -0.12f, 0.2f, 0.05);
			for (int i = 0; i < count; i++)
				Named(Kind::PolarCyclone, 360.0 * i / count, pole * (pole > 0.0 ? 83.2 : 83.8), size, size, pole * 70.0, -0.12f, 0.2f, 0.15);
		}
		while (vortices.size() < MAX_VORTICES - 6)
			Form(true);
	}

	double JupiterVortices::Random(const double low, const double high)
	{
		// (Not a standard distribution, whose values differ between libraries)
		return low + (high - low) * (double)(random() - random.min()) / (double)(random.max() - random.min());
	}

	void JupiterVortices::Add(const JupiterVortex& vortex)
	{
		if (vortices.size() < MAX_VORTICES)
			vortices.push_back(vortex);
	}

	void JupiterVortices::Form(const bool grown)
	{
		// Where the winds have a sense of turning, away from the equator's jets
		const double hemisphere = Random(0.0, 1.0) < 0.5 ? 1.0 : -1.0;
		JupiterVortex vortex;
		vortex.latitude = vortex.homeLatitude = hemisphere * Random(29.0, 74.0) * DEGREES;
		vortex.longitude = Random(-PI, PI);
		// Turning as the winds either side would roll it
		const double step = 1.0 * DEGREES;
		const double shear = GetJupiterWind(vortex.latitude + step) - GetJupiterWind(vortex.latitude - step);
		const double sense = shear < 0.0 ? 1.0 : -1.0;
		const bool anticyclone = sense * hemisphere < 0.0;
		const double radius = Random(0.55, 1.35) * DEGREES;
		vortex.radiusEast = (float)(radius * Random(1.05, 1.5));
		vortex.radiusNorth = (float)radius;
		vortex.speed = (float)(sense * Random(25.0, 50.0) * METRES_PER_SECOND);
		vortex.tint = anticyclone ? (float)Random(-0.9, -0.3) : (float)Random(-0.1, 0.25);
		vortex.depth = anticyclone ? 0.0f : (float)Random(-0.8, -0.2);
		vortex.wander = (float)(Random(0.1, 0.5) * DEGREES);
		vortex.wanderPhase = (float)Random(0.0, 2.0 * PI);
		vortex.restingArea = vortex.GetArea();
		vortex.lifetime = Random(500.0, 2000.0);
		vortex.age = grown ? Random(0.1, 0.8) * vortex.lifetime : 0.0;
		vortex.drift = GetJupiterWind(vortex.latitude);
		Add(vortex);
	}

	void JupiterVortices::Advance(const double hours)
	{
		constexpr double FORMING = 40.0; // Hours it takes one to form or fade
		constexpr double WANDER_PERIOD = 700.0;
		constexpr double SETTLING = 300.0;
		for (JupiterVortex& vortex : vortices)
		{
			vortex.age += hours;
			vortex.latitude = vortex.homeLatitude + vortex.wander * std::sin(2.0 * PI * vortex.age / WANDER_PERIOD + vortex.wanderPhase);
			vortex.latitude = std::clamp(vortex.latitude, -0.5 * PI, 0.5 * PI);
			if (vortex.lifetime > 0.0)
			{
				vortex.drift = GetJupiterWind(vortex.latitude);
				vortex.strength = (float)std::clamp(std::min(vortex.age, vortex.lifetime - vortex.age) / FORMING, 0.0, 1.0);
			}
			const double metre = std::max(std::cos(vortex.latitude), 0.05);
			vortex.longitude = Wrapped(vortex.longitude + vortex.drift / metre * hours);
			// One that has absorbed another settles back
			const float scale = (float)std::sqrt(1.0 + (vortex.restingArea / vortex.GetArea() - 1.0) * (1.0 - std::exp(-hours / SETTLING)));
			vortex.radiusEast *= scale;
			vortex.radiusNorth *= scale;
		}
		std::erase_if(vortices, [](const JupiterVortex& vortex) { return vortex.lifetime > 0.0 && vortex.age >= vortex.lifetime; });
		Merge();
		// New ones, about one every 30 hours while there is room
		if (vortices.size() < MAX_VORTICES && Random(0.0, 1.0) < 1.0 - std::exp(-hours / 30.0))
			Form(false);
	}

	void JupiterVortices::Merge()
	{
		for (size_t i = 0; i < vortices.size(); i++)
		{
			for (size_t j = 0; j < vortices.size(); j++)
			{
				JupiterVortex& large = vortices[i];
				const JupiterVortex& small = vortices[j];
				// Only those that come and go are absorbed, by one larger turning the same way
				if (i == j || small.lifetime <= 0.0 || small.GetArea() > large.GetArea() || small.speed * large.speed <= 0.0f)
					continue;
				const double x = Wrapped(small.longitude - large.longitude) * std::cos(large.latitude) / large.radiusEast;
				const double y = (small.latitude - large.latitude) / large.radiusNorth;
				if (x * x + y * y > 1.0)
					continue;
				const float scale = std::sqrt((large.GetArea() + small.GetArea()) / large.GetArea());
				large.radiusEast *= scale;
				large.radiusNorth *= scale;
				vortices.erase(vortices.begin() + (std::ptrdiff_t)j);
				if (j < i)
					i--;
				j--;
			}
		}
	}

#pragma endregion

#pragma region Clouds

	uint32_t JupiterClouds::ChooseWidth()
	{
		DH::GPUContext* gpu = DH::GPUContext::Get();
		if (gpu != nullptr && gpu->IsSoftwareRenderer())
			return 1024;
		return GetVolumetricQuality() >= VolumetricQuality::High ? 4096 : 2048;
	}

	JupiterClouds::JupiterClouds(const uint32_t widthIn) : width(widthIn), height(widthIn / 2), warmUpSteps(WARM_UP_STEPS)
	{
		DH::SamplerDesc samplerDesc;
		samplerDesc.addressU = DH::AddressMode::Repeat;
		sampler = DH::Sampler::Create(samplerDesc);

		JupiterTables contents{};
		double stream = 0.0;
		for (int i = 0; i < LATITUDES; i++)
		{
			const double latitude = 90.0 - i;
			const double wind = Interpolate(JETS, latitude) * METRES_PER_SECOND;
			// (The wind is minus its slope northwards; summed southwards from the pole)
			if (i > 0)
				stream += 0.5 * (wind + contents.dark[i - 1].a) * DEGREES;
			auto Colour = [](const uint32_t hex) { return glm::vec3(hex >> 16, (hex >> 8) & 255u, hex & 255u) / 255.0f; };
			contents.dark[i] = glm::vec4(Colour(DARK_CLOUDS[i]), (float)wind);
			contents.bright[i] = glm::vec4(Colour(BRIGHT_CLOUDS[i]), (float)stream);
			contents.eddies[i] = glm::vec4((float)Interpolate(EDDIES, latitude), 0.0f, 0.0f, 0.0f);
		}
		tables = DH::Buffer::Create({ sizeof(contents), DH::BufferUsage::Uniform, DH::BufferMemory::Static }, &contents);
		const VortexUniforms none{};
		vortexBuffer = DH::Buffer::Create({ sizeof(none), DH::BufferUsage::Uniform, DH::BufferMemory::Dynamic }, &none);

		using Type = DH::ShaderResourceType;
		using Entry = DH::BindGroupEntry;
		constexpr DH::ShaderStage FRAGMENT = DH::ShaderStage::Fragment;
		tablesLayout = DH::BindGroupLayout::Create({ { 0, Type::UniformBuffer, FRAGMENT } });
		vortexLayout = DH::BindGroupLayout::Create({ { 0, Type::UniformBuffer, FRAGMENT } });
		stepLayout = DH::BindGroupLayout::Create({ { 0, Type::CombinedTextureSampler, FRAGMENT },
												   { 1, Type::CombinedTextureSampler, FRAGMENT },
												   { 2, Type::CombinedTextureSampler, FRAGMENT },
												   { 3, Type::CombinedTextureSampler, FRAGMENT } });
		imageLayout = DH::BindGroupLayout::Create({ { 0, Type::CombinedTextureSampler, FRAGMENT } });
		tablesGroup = DH::BindGroup::Create(tablesLayout, { Entry::UniformBuffer(0, tables) });
		vortexGroup = DH::BindGroup::Create(vortexLayout, { Entry::UniformBuffer(0, vortexBuffer) });

		// The winds are smooth: a coarser map does
		const size_t windWidth = std::min(width, WIND_WIDTH);
		const DH::FramebufferAttachment half(DH::Format::RGBA16F);
		wind = DH::Framebuffer::Create(DH::FramebufferSpecification{ windWidth, windWidth / 2, 1, { half, half, DH::FramebufferAttachment(DH::Format::RGBA8) } });
		for (sRef<DH::Framebuffer>& image : clouds)
			image = DH::Framebuffer::Create(DH::FramebufferSpecification{ width, height, 1, { half } });
		for (size_t i = 0; i < clouds.size(); i++)
		{
			stepGroups[i] = DH::BindGroup::Create(stepLayout, {
				Entry::TextureSampler(0, clouds[i]->GetAttachmentTexture(0), sampler),
				Entry::TextureSampler(1, wind->GetAttachmentTexture(0), sampler),
				Entry::TextureSampler(2, wind->GetAttachmentTexture(1), sampler),
				Entry::TextureSampler(3, wind->GetAttachmentTexture(2), sampler) });
			cloudGroups[i] = DH::BindGroup::Create(imageLayout, { Entry::TextureSampler(0, clouds[i]->GetAttachmentTexture(0), sampler) });
		}

		colourMap = DH::Texture2D::Create({ width, height }, nullptr, DH::Format::RGBA8, DH::TextureUsage::SampledRenderTarget);
		auto LevelTarget = [this](const uint32_t level)
		{
			DH::FramebufferSpecification spec;
			spec.attachments = { DH::FramebufferAttachment(colourMap, level) };
			return DH::Framebuffer::Create(spec);
		};
		colourTarget = LevelTarget(0);
		for (uint32_t i = 1; i < colourMap->GetMipLevelCount(); i++)
		{
			Level level;
			level.average = DH::Framebuffer::Create(DH::FramebufferSpecification{
				std::max(width >> i, 1u), std::max(height >> i, 1u), 1, { DH::FramebufferAttachment(DH::Format::RGBA8) } });
			const sRef<DH::Texture2D> finer = i == 1 ? colourMap : levels.back().average->GetAttachmentTexture(0);
			level.source = DH::BindGroup::Create(imageLayout, { Entry::TextureSampler(0, finer, sampler) });
			level.target = LevelTarget(i);
			level.copy = DH::BindGroup::Create(imageLayout, { Entry::TextureSampler(0, level.average->GetAttachmentTexture(0), sampler) });
			levels.push_back(level);
		}

		auto Pipeline = [](const char* fragmentShader, const DH::Framebuffer& target, const std::vector<sRef<DH::BindGroupLayout>>& layouts,
						   const uint32_t constants)
		{
			DH::GraphicsPipelineDesc desc;
			desc.vertexShader = Shaders::Create("GalaxyGlow.vert"); // A full screen triangle
			desc.fragmentShader = Shaders::Create(fragmentShader);
			desc.depth = { false, false, DH::CompareOp::Always };
			desc.blend = DH::BlendPreset::None;
			desc.targetLayout = target.GetLayout();
			desc.bindGroupLayouts = layouts;
			desc.pushConstantSize = constants;
			return DH::GraphicsPipeline::Create(desc);
		};
		windPipeline = Pipeline("JupiterWind.frag", *wind, { tablesLayout, vortexLayout }, sizeof(JupiterStep));
		stepPipeline = Pipeline("JupiterStep.frag", *clouds[0], { tablesLayout, stepLayout }, sizeof(JupiterStep));
		colourPipeline = Pipeline("JupiterColour.frag", *colourTarget, { tablesLayout, imageLayout }, sizeof(JupiterStep));
		levelPipeline = Pipeline("JupiterDownsample.frag", *colourTarget, { imageLayout }, sizeof(JupiterLevel));
	}

	JupiterClouds::~JupiterClouds() = default;

	sRef<DH::Texture2D> JupiterClouds::GetWindMap() const
	{
		return wind->GetAttachmentTexture(0);
	}

	glm::vec2 JupiterClouds::GetClock() const
	{
		return { (float)std::fmod(time + pending, CLOCK_PERIOD), (float)std::min(pending, WARM_UP_STEP) };
	}

	void JupiterClouds::Update(DH::CommandList& cmd, const double seconds, const float speed)
	{
		int steps;
		double hours;
		pending += seconds * speed * HOURS_PER_SECOND;
		if (!IsReady())
		{
			steps = std::min(MAX_STEPS_PER_UPDATE, warmUpSteps);
			hours = WARM_UP_STEP;
			warmUpSteps -= steps;
		}
		else
		{
			// Faster, there are more steps, then longer ones
			hours = HOURS_PER_SECOND * std::max(speed, 1.0f) /
					std::min(STEPS_PER_SECOND * std::max(speed, 1.0f), MAX_STEPS_PER_SECOND);
			steps = std::min((int)std::floor(pending / hours + 1e-6), MAX_STEPS_PER_UPDATE);
			pending = std::max(pending - steps * hours, 0.0);
		}
		if (steps == 0)
			return;

		// The winds change little over a few steps
		vortices.Advance(steps * hours);
		hoursSinceWind += steps * hours;
		if (!started || hoursSinceWind >= WIND_INTERVAL)
		{
			DrawWind(cmd);
			hoursSinceWind = 0.0;
		}
		if (!started)
		{
			// Both images start as the pattern the clouds are drawn from
			DrawStep(cmd, 0.0, true);
			started = true;
		}
		for (int i = 0; i < steps; i++)
		{
			time += hours;
			DrawStep(cmd, hours, false);
		}
		if (IsReady())
			DrawColours(cmd);
	}

	void JupiterClouds::DrawWind(DH::CommandList& cmd)
	{
		VortexUniforms uniforms{};
		const std::vector<JupiterVortex>& list = vortices.Get();
		uniforms.count.x = (float)list.size();
		for (size_t i = 0; i < list.size(); i++)
		{
			const JupiterVortex& vortex = list[i];
			const double metre = std::cos(vortex.latitude);
			uniforms.vortices[i].centre = glm::vec4(metre * std::sin(vortex.longitude), std::sin(vortex.latitude),
													metre * std::cos(vortex.longitude), vortex.latitude);
			uniforms.vortices[i].shape = glm::vec4(vortex.radiusEast, vortex.radiusNorth, vortex.speed, vortex.strength);
			uniforms.vortices[i].cloud = glm::vec4(vortex.tint, vortex.depth, (float)vortex.drift, (float)vortex.kind);
		}
		vortexBuffer->Update(&uniforms, sizeof(uniforms));
		DrawFullScreen(cmd, *wind, *windPipeline, { tablesGroup.get(), vortexGroup.get() }, MakeStep(time, 0.0, *wind));
	}

	void JupiterClouds::DrawStep(DH::CommandList& cmd, const double hours, const bool first)
	{
		const size_t next = 1 - latest;
		JupiterStep step = MakeStep(time, hours, *clouds[next]);
		step.weights.w = first ? 1.0f : 0.0f;
		DrawFullScreen(cmd, *clouds[next], *stepPipeline, { tablesGroup.get(), stepGroups[latest].get() }, step);
		latest = next;
	}

	void JupiterClouds::DrawColours(DH::CommandList& cmd)
	{
		DrawFullScreen(cmd, *colourTarget, *colourPipeline, { tablesGroup.get(), cloudGroups[latest].get() }, MakeStep(time, 0.0, *colourTarget));
		for (const Level& level : levels)
		{
			const glm::vec2 size(level.average->GetWidth(), level.average->GetHeight());
			DrawFullScreen(cmd, *level.average, *levelPipeline, { level.source.get() }, JupiterLevel{ glm::vec4(size, 1.0f, 0.0f) });
			DrawFullScreen(cmd, *level.target, *levelPipeline, { level.copy.get() }, JupiterLevel{ glm::vec4(size, 0.0f, 0.0f) });
		}
	}

#pragma endregion
}
