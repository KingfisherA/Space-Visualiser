#include "SV/UI/Search.hpp"
#include "Test.hpp"

using namespace SV::UI;

namespace
{
	SearchIndex MakeIndex()
	{
		SearchIndex index;
		const char* names[] = { "Mars", "Marsic", "Olympus Mars", "Tamarsk", "Earth", "Moon" };
		for (size_t i = 0; i < std::size(names); i++)
			index.Add({ SearchEntry::Source::Body, i, names[i], i == 5 ? "Moon of Earth" : "Planet", "", 0.0f });
		return index;
	}
}

TEST(SearchRanksBetterMatchesFirst)
{
	SearchIndex index = MakeIndex();
	const auto& results = index.Find("mars", 10);
	CHECK(results.size() == 4);
	if (results.size() != 4)
		return;
	// The name itself, then names starting with it, then with a word starting with it, then with
	// it anywhere
	CHECK(results[0]->name == "Mars");
	CHECK(results[1]->name == "Marsic");
	CHECK(results[2]->name == "Olympus Mars");
	CHECK(results[3]->name == "Tamarsk");
}

TEST(SearchIgnoresCaseAndLimits)
{
	SearchIndex index = MakeIndex();
	CHECK(index.Find("EARTH", 10).size() >= 1);
	CHECK(index.Find("EARTH", 10).front()->name == "Earth");
	CHECK(index.Find("mars", 2).size() == 2);
	CHECK(index.Find("zzz", 10).empty());
	CHECK(ToLower("Sagittarius A*") == "sagittarius a*");
}
