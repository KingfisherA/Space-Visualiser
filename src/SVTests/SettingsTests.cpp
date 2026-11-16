#include <filesystem>
#include <fstream>

#include "SV/Application/Settings.hpp"
#include "Test.hpp"

using namespace SV;

TEST(SettingsRoundTrip)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "sv-tests-settings.ini";
	// In order, with a key more than once (as the bookmarks are kept)
	const SettingsEntries entries = { { "exposure", "12.5" }, { "bookmark", "Home|Earth|1 2 3" }, { "bookmark", "Away||4 5 6" },
									  { "toneMap", "3" } };
	CHECK(WriteSettings(path, entries));
	CHECK(ReadSettings(path) == entries);
	std::filesystem::remove(path);
}

TEST(SettingsSkipCommentsAndBlankLines)
{
	const std::filesystem::path path = std::filesystem::temp_directory_path() / "sv-tests-comments.ini";
	{
		std::ofstream file(path);
		file << "# A comment\n\nexposure = 10\n   \n# Another\nshowGrid = 0\n";
	}
	const SettingsEntries expected = { { "exposure", "10" }, { "showGrid", "0" } };
	CHECK(ReadSettings(path) == expected);
	std::filesystem::remove(path);
}

TEST(SettingsOfAMissingFileAreEmpty)
{
	CHECK(ReadSettings(std::filesystem::temp_directory_path() / "sv-tests-no-such-file.ini").empty());
}
