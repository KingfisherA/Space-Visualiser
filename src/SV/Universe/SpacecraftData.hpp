#pragma once
#include <cstddef>
#include <vector>

namespace SV::Universe
{
	// A spacecraft's position and velocity at a time: heliocentric, ecliptic J2000 (see
	// Tools/Spacecraft/make_spacecraft_data.py)
	struct SpacecraftSample
	{
		double days;          // Since J2000.0 (UTC)
		double x, y, z;       // AU
		double vx, vy, vz;    // AU per day
	};

	struct SpacecraftData
	{
		const char* name;
		const char* description;
		double massKg;        // At launch
		double sizeMetres;    // Its largest dimension
		const SpacecraftSample* samples; // In time order
		size_t sampleCount;
	};

	// The spacecraft whose paths JPL Horizons has (SpacecraftData.cpp, generated)
	[[nodiscard]] const std::vector<SpacecraftData>& GetSpacecraftData();
}
