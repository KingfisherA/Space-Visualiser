#pragma once
#include <filesystem>
#include <string>
#include <utility>
#include <vector>

namespace SV
{
	// A settings file: lines of "key = value" (in order, a key may appear more than once), with
	// blank lines and lines starting with # ignored
	using SettingsEntries = std::vector<std::pair<std::string, std::string>>;

	// The file's entries (none if it can't be read)
	[[nodiscard]] SettingsEntries ReadSettings(const std::filesystem::path& path);
	// Writes the entries (replacing the file); false if it couldn't be written
	bool WriteSettings(const std::filesystem::path& path, const SettingsEntries& entries);
}
