#include "Settings.hpp"

#include <fstream>

namespace SV
{
	namespace
	{
		std::string Trim(const std::string& text)
		{
			const size_t start = text.find_first_not_of(" \t\r");
			if (start == std::string::npos)
				return {};
			const size_t end = text.find_last_not_of(" \t\r");
			return text.substr(start, end - start + 1);
		}
	}

	SettingsEntries ReadSettings(const std::filesystem::path& path)
	{
		SettingsEntries entries;
		std::ifstream file(path);
		std::string line;
		while (std::getline(file, line))
		{
			const std::string trimmed = Trim(line);
			if (trimmed.empty() || trimmed.front() == '#')
				continue;
			const size_t equals = trimmed.find('=');
			if (equals == std::string::npos)
				continue;
			entries.emplace_back(Trim(trimmed.substr(0, equals)), Trim(trimmed.substr(equals + 1)));
		}
		return entries;
	}

	bool WriteSettings(const std::filesystem::path& path, const SettingsEntries& entries)
	{
		// Written beside it first, so a failed write doesn't lose the old settings
		const std::filesystem::path temporary = path.string() + ".new";
		{
			std::ofstream file(temporary, std::ios::trunc);
			if (!file)
				return false;
			file << "# Space Visualiser settings (written on exit)\n";
			for (const auto& [key, value] : entries)
				file << key << " = " << value << '\n';
			if (!file)
				return false;
		}
		std::error_code error;
		std::filesystem::rename(temporary, path, error);
		return !error;
	}
}
