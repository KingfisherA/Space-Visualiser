#pragma once
#include <string>
#include <vector>

#include <glm/glm.hpp>

namespace SV::Universe
{
	// What happens in the sky: found by searching the planets', the Moon's and the comets' orbits
	enum class EventKind
	{
		SolarEclipse,
		LunarEclipse,
		Transit,      // Of Mercury or Venus across the Sun
		Opposition,   // A planet opposite the Sun in Earth's sky
		Conjunction,  // Two planets close together in Earth's sky
		Perihelion,   // A comet nearest the Sun
		Count
	};

	[[nodiscard]] const char* GetEventKindName(EventKind kind);

	struct SkyEvent
	{
		EventKind kind = EventKind::SolarEclipse;
		double days = 0.0;       // When it is greatest (days since J2000.0, UTC)
		std::string title;       // "Total solar eclipse"
		std::string detail;      // "Greatest 1 min 22 s of totality ..."
		// Where to watch it from: following `body`, from `viewDirection` (a unit vector from the body
		// to the camera, world axes) at `zoom` of the body's radii
		std::string body;
		glm::dvec3 viewDirection{ 0.0, 0.0, 1.0 };
		float zoom = 6.0f;
	};

	// The events between two times (days since J2000.0, UTC), in order. Slow for long spans (a few
	// milliseconds a year): run it on a worker thread.
	[[nodiscard]] std::vector<SkyEvent> FindEvents(double fromDays, double toDays);
}
