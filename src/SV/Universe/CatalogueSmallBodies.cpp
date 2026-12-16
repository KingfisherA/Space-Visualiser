// The asteroids and trans-Neptunian objects of the JPL Small-Body Database
#include "SV/Universe/CatalogueLoading.hpp"

namespace SV::CatalogueLoading
{
	SmallBodyKind SmallBodyKindOfClass(const std::string_view orbitClass)
	{
		if (orbitClass == "MBA" || orbitClass == "IMB" || orbitClass == "OMB" || orbitClass == "MCA")
			return SmallBodyKind::MainBelt;
		if (orbitClass == "APO" || orbitClass == "ATE" || orbitClass == "AMO" || orbitClass == "IEO")
			return SmallBodyKind::NearEarth;
		if (orbitClass == "TJN")
			return SmallBodyKind::Trojan;
		if (orbitClass == "CEN")
			return SmallBodyKind::Centaur;
		if (orbitClass == "TNO")
			return SmallBodyKind::TransNeptunian;
		return SmallBodyKind::Other;
	}

	// The fields of a line of CSV (quoted fields may hold commas)
	std::vector<std::string_view> SplitCsv(const std::string_view line)
	{
		std::vector<std::string_view> fields;
		size_t start = 0;
		while (start <= line.size())
		{
			if (start < line.size() && line[start] == '"')
			{
				const size_t close = line.find('"', start + 1);
				const size_t end = close == std::string_view::npos ? line.size() : close;
				fields.push_back(line.substr(start + 1, end - start - 1));
				const size_t comma = line.find(',', end);
				if (comma == std::string_view::npos)
					break;
				start = comma + 1;
				continue;
			}
			const size_t comma = line.find(',', start);
			const size_t end = comma == std::string_view::npos ? line.size() : comma;
			fields.push_back(line.substr(start, end - start));
			if (comma == std::string_view::npos)
				break;
			start = comma + 1;
		}
		return fields;
	}

	// smallbodies.csv (see Tools/Catalogues/download_catalogues.py)
	void LoadSmallBodies(const std::filesystem::path& path, Catalogue& catalogue)
	{
		const std::optional<std::string> text = ReadFile(path);
		if (!text)
		{
			catalogue.report.push_back("smallbodies.csv: not found");
			return;
		}
		// Drawn by the solar system itself
		static const char* const SOLAR_SYSTEM_BODIES[] = { "Ceres", "Pallas", "Vesta", "Pluto", "Eris", "Haumea", "Makemake", "Sedna" };
		constexpr double JULIAN_DATE_J2000 = 2451545.0;

		std::unordered_map<std::string, size_t> columns;
		ForEachLine(*text, [&](const std::string_view line)
			{
				if (line.empty())
					return;
				const std::vector<std::string_view> fields = SplitCsv(line);
				if (columns.empty())
				{
					for (size_t i = 0; i < fields.size(); i++)
						columns[std::string(Trim(fields[i]))] = i;
					return;
				}
				auto Get = [&](const char* column) -> std::string_view
				{
					const auto found = columns.find(column);
					return found != columns.end() && found->second < fields.size() ? Trim(fields[found->second]) : std::string_view();
				};
				auto Number = [&](const char* column) { return ParseNumber(Get(column)); };

				SmallBody body;
				body.semiMajorAxis = Number("a");
				body.eccentricity = Number("e");
				body.inclination = Number("i");
				body.ascendingNode = Number("om");
				body.argumentOfPeriapsis = Number("w");
				body.meanAnomaly = Number("ma");
				body.epoch = Number("epoch") - JULIAN_DATE_J2000;
				const double h = Number("H");
				for (const double value : { body.semiMajorAxis, body.eccentricity, body.inclination, body.ascendingNode,
											body.argumentOfPeriapsis, body.meanAnomaly, body.epoch, h })
				{
					if (!IsNumber(value))
						return;
				}
				// Bound orbits only
				if (body.semiMajorAxis <= 0.0 || body.eccentricity >= 1.0)
					return;
				body.absoluteMagnitude = (float)h;
				body.kind = SmallBodyKindOfClass(Get("class"));
				body.name = std::string(Get("full_name"));
				for (const char* drawn : SOLAR_SYSTEM_BODIES)
				{
					const size_t at = body.name.find(drawn);
					// "1 Ceres (A801 AA)": the name after the number
					if (at != std::string::npos && at > 0 && body.name[at - 1] == ' ' &&
						(at + std::strlen(drawn) == body.name.size() || body.name[at + std::strlen(drawn)] == ' '))
						return;
				}
				catalogue.smallBodies.push_back(std::move(body));
			});
		std::stable_sort(catalogue.smallBodies.begin(), catalogue.smallBodies.end(),
						 [](const SmallBody& a, const SmallBody& b) { return a.absoluteMagnitude < b.absoluteMagnitude; });
		catalogue.report.push_back("smallbodies.csv: " + std::to_string(catalogue.smallBodies.size()) +
								   " asteroids and trans-Neptunian objects (JPL Small-Body Database)");
	}
}
