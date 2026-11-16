#include <cmath>
#include <string>

#include "SV/Application/ApplicationInternal.hpp"
#include "SV/Universe/Events.hpp"
#include "Test.hpp"

using namespace SV;
using namespace SV::Universe;

namespace
{
	// The event of this kind with this in its title nearest a time (within a few days), if any
	const SkyEvent* Find(const std::vector<SkyEvent>& events, const EventKind kind, const std::string& title, const double days)
	{
		const SkyEvent* best = nullptr;
		for (const SkyEvent& event : events)
		{
			if (event.kind == kind && event.title.find(title) != std::string::npos && std::abs(event.days - days) < 5.0 &&
				(best == nullptr || std::abs(event.days - days) < std::abs(best->days - days)))
				best = &event;
		}
		return best;
	}

	// Within this many hours of when it happened (or nothing found)
	void CheckEvent(const EventKind kind, const char* title, const long year, const long month, const long day, const long hour,
					const long minute, const double hours)
	{
		const double days = DaysFromDate(year, month, day, hour, minute);
		const std::vector<SkyEvent> events = FindEvents(days - 20.0, days + 20.0);
		const SkyEvent* event = Find(events, kind, title, days);
		CHECK(event != nullptr);
		if (event == nullptr)
		{
			std::printf("    (no \"%s\" near %04ld-%02ld-%02ld)\n", title, year, month, day);
			return;
		}
		CHECK_NEAR((event->days - days) * 24.0, 0.0, hours);
	}
}

TEST(SolarEclipses)
{
	// Greatest eclipse (NASA's Five Millennium Canon), to within an hour
	CheckEvent(EventKind::SolarEclipse, "Total solar eclipse", 2024, 4, 8, 18, 17, 1.0);
	CheckEvent(EventKind::SolarEclipse, "Annular solar eclipse", 2023, 10, 14, 17, 59, 1.0);
	CheckEvent(EventKind::SolarEclipse, "Total solar eclipse", 2026, 8, 12, 17, 46, 1.0);
	CheckEvent(EventKind::SolarEclipse, "Partial solar eclipse", 2025, 3, 29, 10, 47, 1.0);
}

TEST(LunarEclipses)
{
	CheckEvent(EventKind::LunarEclipse, "Total lunar eclipse", 2025, 3, 14, 6, 58, 1.0);
	CheckEvent(EventKind::LunarEclipse, "Total lunar eclipse", 2025, 9, 7, 18, 11, 1.0);
	CheckEvent(EventKind::LunarEclipse, "Partial lunar eclipse", 2023, 10, 28, 20, 14, 1.0);
}

TEST(NoEclipseAtAnOrdinaryNewMoon)
{
	// The new moon of 2024-05-08 is far from a node
	const double days = DaysFromDate(2024, 5, 8, 3, 0);
	CHECK(Find(FindEvents(days - 3.0, days + 3.0), EventKind::SolarEclipse, "", days) == nullptr);
}

TEST(Transits)
{
	// Mid-transit, to within a few hours (the planets' elements are good to arcminutes)
	CheckEvent(EventKind::Transit, "Transit of Venus", 2012, 6, 6, 1, 29, 3.0);
	CheckEvent(EventKind::Transit, "Transit of Mercury", 2019, 11, 11, 15, 20, 3.0);
	// None of Venus in 2020 (its inferior conjunction of 2020-06-03 is well off the Sun)
	const double days = DaysFromDate(2020, 6, 3, 18, 0);
	CHECK(Find(FindEvents(days - 10.0, days + 10.0), EventKind::Transit, "Venus", days) == nullptr);
}

TEST(OppositionsAndConjunctions)
{
	CheckEvent(EventKind::Opposition, "Mars", 2025, 1, 16, 2, 0, 24.0);
	CheckEvent(EventKind::Opposition, "Jupiter", 2024, 12, 7, 21, 0, 24.0);
	// The great conjunction of 2020: Jupiter and Saturn 0.1 degrees apart
	CheckEvent(EventKind::Conjunction, "Jupiter and Saturn", 2020, 12, 21, 18, 0, 24.0);
}

TEST(CometPerihelia)
{
	// Halley's last (1986-02-09), to the day, and its next (2061-07-28) to within half a year: the
	// comets follow fixed ellipses (as they are drawn), which leave out the planets' pull that
	// shortens this orbit by five months
	CheckEvent(EventKind::Perihelion, "Halley", 1986, 2, 9, 0, 0, 24.0);
	const double next = DaysFromDate(2061, 7, 28, 0, 0);
	const std::vector<SkyEvent> events = FindEvents(next - 200.0, next + 200.0);
	bool found = false;
	for (const SkyEvent& event : events)
		found |= event.kind == EventKind::Perihelion && event.title.find("Halley") != std::string::npos && std::abs(event.days - next) < 200.0;
	CHECK(found);
}
