#include "SV/Application/ApplicationInternal.hpp"
#include "Test.hpp"

using namespace SV;

TEST(DateEpochIsJ2000)
{
	CHECK_NEAR(DaysFromDate(2000, 1, 1, 12, 0), 0.0, 1e-9);
	CHECK(FormatDate(0.0) == "2000-01-01 12:00 UTC");
}

TEST(DateRoundTrips)
{
	// Through leap years, century years and years before 1 AD (a year 0, the Gregorian calendar
	// carried back)
	const long dates[][5] = { { 2024, 2, 29, 23, 59 }, { 1900, 3, 1, 0, 0 }, { 2100, 2, 28, 6, 30 }, { 1066, 10, 14, 9, 0 },
							  { 1, 1, 1, 0, 0 }, { 0, 12, 31, 12, 0 }, { -43, 3, 15, 12, 0 }, { -2999, 1, 1, 0, 0 }, { 3000, 1, 1, 0, 0 } };
	for (const auto& date : dates)
	{
		const double days = DaysFromDate(date[0], date[1], date[2], date[3], date[4]);
		char expected[64];
		std::snprintf(expected, sizeof(expected), "%04ld-%02ld-%02ld %02ld:%02ld UTC", date[0], date[1], date[2], date[3], date[4]);
		// (Half a minute on, so rounding down to the minute can't land on the one before)
		CHECK(FormatDate(days + 0.5 / 1440.0) == expected);
	}
}

TEST(DateParses)
{
	CHECK(ParseDate("2026-03-20").has_value());
	CHECK_NEAR(*ParseDate("2026-03-20 12:00"), DaysFromDate(2026, 3, 20, 12, 0), 1e-9);
	CHECK_NEAR(*ParseDate("-0043-03-15 12:00"), DaysFromDate(-43, 3, 15, 12, 0), 1e-9);
	CHECK(!ParseDate("tomorrow").has_value());
	CHECK(!ParseDate("2026-13-01").has_value());
	CHECK(!ParseDate("2026-03-20 25:00").has_value());
}

TEST(DateRangeIsStandishs)
{
	CHECK_NEAR(Universe::FIRST_VALID_DAY, DaysFromDate(-2999, 1, 1, 0, 0), 1e-9);
	CHECK_NEAR(Universe::LAST_VALID_DAY, DaysFromDate(3000, 1, 1, 0, 0), 1e-9);
	CHECK_NEAR(Universe::FIRST_PRECISE_DAY, DaysFromDate(1800, 1, 1, 0, 0), 1e-9);
	CHECK_NEAR(Universe::LAST_PRECISE_DAY, DaysFromDate(2050, 1, 1, 0, 0), 1e-9);
}
