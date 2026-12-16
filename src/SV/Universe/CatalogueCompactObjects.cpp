// Pulsars, neutron stars and black holes: the ATNF catalogue and the X-ray binaries
#include "SV/Universe/CatalogueLoading.hpp"

namespace SV::CatalogueLoading
{
	// ---- Pulsars, neutron stars and black holes ---------------------------------------------

	void LoadPulsars(const std::filesystem::path& path, Catalogue& catalogue)
	{
		const std::optional<std::string> text = ReadFile(path);
		if (!text)
		{
			catalogue.report.push_back("psrcat.db: not found");
			return;
		}
		std::unordered_map<std::string, std::string> fields;
		size_t count = 0;
		// Each pulsar's lines, up to a line of "@"
		auto Flush = [&]()
		{
			if (fields.empty())
				return;
			auto Get = [&](const char* key) -> std::string
			{
				const auto found = fields.find(key);
				return found != fields.end() ? found->second : std::string();
			};
			double distance = ParseNumber(Get("DIST_A"));
			const bool measured = IsNumber(distance) && distance > 0.0;
			if (!measured)
				distance = ParseNumber(Get("DIST_DM"));
			glm::dvec3 direction(0.0);
			const double ra = ParseSexagesimal(Get("RAJ")), dec = ParseSexagesimal(Get("DECJ"));
			if (IsNumber(ra) && IsNumber(dec))
			{
				direction = Universe::EquatorialDirectionToWorld(ra * 15.0, dec);
			}
			else
			{
				const double longitude = ParseNumber(Get("ELONG")) * Universe::DEGREES, latitude = ParseNumber(Get("ELAT")) * Universe::DEGREES;
				if (IsNumber(longitude) && IsNumber(latitude))
					direction = Universe::EclipticToWorld({ std::cos(latitude) * std::cos(longitude), std::cos(latitude) * std::sin(longitude), std::sin(latitude) });
			}
			const std::string type = Get("TYPE");
			const std::string association = Get("ASSOC");
			const std::string jName = Get("PSRJ"), bName = Get("PSRB");
			double period = ParseNumber(Get("P0"));
			const double frequency = ParseNumber(Get("F0"));
			if (!IsNumber(period) && IsNumber(frequency) && frequency > 0.0)
				period = 1.0 / frequency;
			const bool binary = !Get("BINARY").empty() || !Get("PB").empty();
			// (The one known pulsar in a stellar triple: with two white dwarfs, Ransom et al. 2014)
			const bool triple = jName == "J0337+1715";
			fields.clear();
			if (!IsNumber(distance) || distance <= 0.0 || glm::length(direction) < 0.5)
				return;

			CompactSource source;
			source.position = direction * distance * 1000.0;
			source.period = IsNumber(period) ? (float)period : 0.0f;
			if (type.find("AXP") != std::string::npos)
				source.kind = CatalogueKind::Magnetar;
			else if (type.find("XINS") != std::string::npos)
				source.kind = CatalogueKind::NeutronStar;
			else if (IsNumber(period) && period < 0.03)
				source.kind = CatalogueKind::MillisecondPulsar;
			else
				source.kind = CatalogueKind::Pulsar;
			source.name = "PSR " + (bName.empty() ? jName : bName);

			// Its associations: "SNR:Crab[ref],GC:47Tuc[ref]"
			std::string where;
			std::string remnant;
			for (std::string_view entry : Split(association, ','))
			{
				entry = Trim(entry.substr(0, entry.find('[')));
				const size_t colon = entry.find(':');
				if (colon == std::string_view::npos)
					continue;
				const std::string_view kind = entry.substr(0, colon), name = entry.substr(colon + 1);
				if (kind == "SNR" && where.empty())
				{
					where = "\nIn the supernova remnant " + std::string(name);
					if (!name.empty() && std::isalpha((unsigned char)name.front()))
						remnant = std::string(name);
				}
				else if (kind == "GC" && where.empty())
				{
					where = "\nIn the globular cluster " + std::string(name);
				}
				else if (kind == "LMC" || kind == "SMC")
				{
					where = kind == "LMC" ? "\nIn the Large Magellanic Cloud" : "\nIn the Small Magellanic Cloud";
				}
			}
			char description[256];
			std::snprintf(description, sizeof(description), "%s%s, %s%s%s", GetCatalogueKindName(source.kind), triple ? " (in a triple)" : binary ? " (in a binary)" : "",
						  FormatDistance(distance * 1000.0).c_str(),
						  source.period > 0.0f ? ("\nSpins every " + std::string(source.period < 1.0f ? std::to_string((int)std::round(source.period * 1000.0f)) + " ms" : std::to_string(source.period).substr(0, 5) + " s")).c_str() : "",
						  where.c_str());
			source.description = description;
			source.inRemnant = where.find("supernova") != std::string::npos;
			source.measuredDistance = measured;
			source.companions = triple ? 2 : binary ? 1 : 0;
			if (!remnant.empty())
				source.name += " (" + remnant + ")";
			catalogue.landmarks.push_back({ source.name, source.description, source.kind, source.position, 0.0f, 0.0f,
											!bName.empty() || !remnant.empty() ? -1.0f : -3.0f });
			catalogue.compactSources.push_back(std::move(source));
			count++;
		};

		ForEachLine(*text, [&](std::string_view line)
			{
				if (line.empty() || line.front() == '#')
					return;
				if (line.front() == '@')
				{
					Flush();
					return;
				}
				const size_t keyEnd = line.find_first_of(" \t");
				if (keyEnd == std::string_view::npos)
					return;
				const std::string key(line.substr(0, keyEnd));
				std::string_view rest = Trim(line.substr(keyEnd));
				const size_t valueEnd = rest.find_first_of(" \t");
				// The first value of each key (later ones are other measurements)
				fields.emplace(key, std::string(rest.substr(0, valueEnd)));
			});
		Flush();
		catalogue.report.push_back("psrcat.db: " + std::to_string(count) + " pulsars, magnetars and neutron stars (ATNF)");
	}

	void LoadXrayBinaries(const std::filesystem::path& directory, Catalogue& catalogue)
	{
		size_t count = 0, blackHoles = 0;
		auto Add = [&](const glm::dvec3& direction, const double distance, std::string name, const bool blackHole, const double period,
					   const std::string& type, const bool highMass, const double mass)
		{
			if (!IsNumber(distance) || distance <= 0.0 || name.empty())
				return;
			CompactSource source;
			source.position = direction * distance;
			source.kind = blackHole ? CatalogueKind::BlackHole : CatalogueKind::XrayBinary;
			source.period = IsNumber(period) ? (float)period : 0.0f;
			source.companions = 1;
			source.massiveCompanion = highMass;
			source.mass = IsNumber(mass) && mass > 0.0 ? (float)mass : 0.0f;
			source.name = std::move(name);
			source.description = std::string(blackHole ? "Stellar black hole feeding on a companion star (" : "Neutron star feeding on a companion star (") +
								 type + "), " + FormatDistance(distance);
			catalogue.landmarks.push_back({ source.name, source.description, source.kind, source.position, 0.0f, 0.0f, blackHole ? -1.5f : -2.5f });
			catalogue.compactSources.push_back(std::move(source));
			count++;
			blackHoles += blackHole ? 1 : 0;
		};

		if (const std::optional<Table> table = ReadTable(directory / "hmxb.tsv"))
		{
			for (const auto& row : table->rows)
			{
				const double mass = table->Number(row, "Mx");
				const std::string type = "high-mass X-ray binary";
				Add(Universe::EquatorialDirectionToWorld(table->Number(row, "_RAJ2000"), table->Number(row, "_DEJ2000")), table->Number(row, "Dist"),
					std::string(table->Get(row, "ID")), IsNumber(mass) && mass > 3.0, table->Number(row, "PerSpin"), type, true, mass);
			}
		}
		else
		{
			catalogue.report.push_back("hmxb.tsv: not found");
		}
		if (const std::optional<Table> table = ReadTable(directory / "lmxb.tsv"))
		{
			for (const auto& row : table->rows)
			{
				const std::string_view types = table->Get(row, "XrayType");
				const bool blackHole = types.find("BH") != std::string_view::npos;
				Add(Universe::EquatorialDirectionToWorld(table->Number(row, "_RAJ2000"), table->Number(row, "_DEJ2000")), table->Number(row, "MeanDist"),
					std::string(table->Get(row, "Name")), blackHole, table->Number(row, "Ppulse"), "low-mass X-ray binary", false,
					std::numeric_limits<double>::quiet_NaN());
			}
		}
		else
		{
			catalogue.report.push_back("lmxb.tsv: not found");
		}
		catalogue.report.push_back("hmxb.tsv, lmxb.tsv: " + std::to_string(count) + " X-ray binaries (" + std::to_string(blackHoles) + " with black holes)");
	}
}
