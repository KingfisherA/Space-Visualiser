#pragma once
// What the catalogue loaders (Catalogue*.cpp) share: units and constants, parsing text and VizieR
// tables, the OpenNGC index, and the loaders themselves (called by LoadCatalogue). Internal to them.
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <numbers>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

#include <glm/glm.hpp>

#include "SV/Universe/Catalogue.hpp"
#include "SV/Universe/Coordinates.hpp"

namespace SV::CatalogueLoading
{
	inline constexpr double NaN = std::numeric_limits<double>::quiet_NaN();
	inline constexpr double ARCSEC = 1.0 / 206264.806247; // Radians
	inline constexpr double ARCMIN = 60.0 * ARCSEC;

	// Absolute magnitudes of the Sun (V and B bands, Willmer 2018) and its luminosity in the 2MASS
	// Ks band (absolute magnitude 3.27)
	inline constexpr double SUN_ABSOLUTE_V = 4.83;
	inline constexpr double SUN_ABSOLUTE_B = 5.44;
	inline constexpr double SUN_ABSOLUTE_K = 3.27;
	// Galaxies' light in B relative to Ks (both in solar units), from their typical B - Ks colours:
	// about 4.1 for ellipticals and 3.4 for spirals
	inline constexpr double ELLIPTICAL_B_PER_K = 0.12;
	inline constexpr double SPIRAL_B_PER_K = 0.22;

	// The Hubble constant (km/s/Mpc), for the distances of the 2MRS galaxies from their redshifts.
	// Its nearer galaxies (whose own motions swamp their redshifts) come from the UNGC instead,
	// which has distances measured for them.
	inline constexpr double HUBBLE_CONSTANT = 70.0;
	inline constexpr double MIN_REDSHIFT_DISTANCE = 11.0e6; // Parsecs: the UNGC's reach
	// The 2MRS sizes are at the 20 mag/arcsec^2 isophote in Ks, inside galaxies' optical (B band
	// 25 mag/arcsec^2) edges by about this factor
	inline constexpr double KS_ISOPHOTE_TO_OPTICAL = 1.6;
	// Two galaxies within this angle (radians) of each other in the UNGC and the 2MRS are taken to
	// be the same one
	inline constexpr double SAME_GALAXY_ANGLE = 1.5 * ARCMIN;

	// The intrinsic thickness (axis ratio seen edge-on) of disc galaxies, for their inclinations
	// from their axis ratios
	inline constexpr double DISC_THICKNESS = 0.2;

	// Nebulae aren't measured in the catalogues' light, so each kind has a typical surface
	// brightness (solar luminosities per square parsec) from which its luminosity follows
	inline constexpr float PLANETARY_NEBULA_BRIGHTNESS = 2000.0f;
	inline constexpr float HII_REGION_BRIGHTNESS = 400.0f;
	inline constexpr float SUPERNOVA_REMNANT_BRIGHTNESS = 12.0f;
	inline constexpr float MIN_NEBULA_RADIUS = 0.02f; // Parsecs

	// The Sun's height above the Milky Way's mid-plane (Bennett & Bovy 2019), and the Milky Way's
	// luminosity in B (solar luminosities)
	inline constexpr double SUN_HEIGHT = 20.8;
	inline constexpr double MILKY_WAY_LUMINOSITY = 2.5e10;

	// ICRS to galactic coordinates (Hipparcos, ESA 1997)
	inline constexpr double ICRS_TO_GALACTIC[3][3] = {
		{ -0.0548755604162154, -0.8734370902348850, -0.4838350155487132 },
		{ 0.4941094278755837, -0.4448296299600112, 0.7469822444972189 },
		{ -0.8676661490190047, -0.1980763734312015, 0.4559837761750669 } };

	inline glm::dvec3 EquatorialToWorld(const glm::dvec3& v)
	{
		return Universe::EclipticToWorld(Universe::EquatorialToEcliptic(v));
	}

	inline glm::dvec3 GalacticDirectionToWorld(const glm::dvec3& galactic)
	{
		glm::dvec3 equatorial(0.0);
		for (int i = 0; i < 3; i++)
			for (int j = 0; j < 3; j++)
				equatorial[i] += ICRS_TO_GALACTIC[j][i] * galactic[j];
		return EquatorialToWorld(equatorial);
	}

	// ---- Text --------------------------------------------------------------------------------

	inline std::string_view Trim(std::string_view text)
	{
		while (!text.empty() && std::isspace((unsigned char)text.front()))
			text.remove_prefix(1);
		while (!text.empty() && std::isspace((unsigned char)text.back()))
			text.remove_suffix(1);
		return text;
	}

	inline double ParseNumber(std::string_view text)
	{
		text = Trim(text);
		if (text.empty())
			return NaN;
		const std::string copy(text);
		char* end = nullptr;
		const double value = std::strtod(copy.c_str(), &end);
		return end == copy.c_str() ? NaN : value;
	}

	inline bool IsNumber(const double value)
	{
		return !std::isnan(value);
	}

	// Sexagesimal ("hh:mm:ss.s" or "dd mm ss"), in hours or degrees
	inline double ParseSexagesimal(std::string_view text)
	{
		text = Trim(text);
		if (text.empty())
			return NaN;
		const bool negative = text.front() == '-';
		if (text.front() == '-' || text.front() == '+')
			text.remove_prefix(1);
		double value = 0.0, scale = 1.0;
		size_t start = 0;
		for (int part = 0; part < 3 && start <= text.size(); part++)
		{
			size_t end = text.find_first_of(": ", start);
			if (end == std::string_view::npos)
				end = text.size();
			const double number = ParseNumber(text.substr(start, end - start));
			if (IsNumber(number))
				value += number * scale;
			scale /= 60.0;
			start = end + 1;
		}
		return negative ? -value : value;
	}

	inline std::vector<std::string_view> Split(std::string_view line, const char separator)
	{
		std::vector<std::string_view> fields;
		size_t start = 0;
		while (true)
		{
			const size_t end = line.find(separator, start);
			fields.push_back(line.substr(start, end == std::string_view::npos ? std::string_view::npos : end - start));
			if (end == std::string_view::npos)
				break;
			start = end + 1;
		}
		return fields;
	}

	// A CSV line with quoted fields (as in the HYG database)
	inline std::vector<std::string> SplitQuoted(std::string_view line)
	{
		std::vector<std::string> fields(1);
		bool quoted = false;
		for (const char c : line)
		{
			if (c == '"')
				quoted = !quoted;
			else if (c == ',' && !quoted)
				fields.emplace_back();
			else if (c != '\r')
				fields.back() += c;
		}
		return fields;
	}

	inline std::optional<std::string> ReadFile(const std::filesystem::path& path)
	{
		std::ifstream file(path, std::ios::binary);
		if (!file)
			return std::nullopt;
		std::ostringstream text;
		text << file.rdbuf();
		return text.str();
	}

	// Calls `line` for each line of the text
	template <typename Function>
	void ForEachLine(const std::string& text, Function line)
	{
		size_t start = 0;
		while (start < text.size())
		{
			size_t end = text.find('\n', start);
			if (end == std::string::npos)
				end = text.size();
			std::string_view view(text.data() + start, end - start);
			if (!view.empty() && view.back() == '\r')
				view.remove_suffix(1);
			line(view);
			start = end + 1;
		}
	}

	// A VizieR tab-separated table: comments (#), the column names, their units, a line of dashes,
	// then the rows
	struct Table
	{
		std::unordered_map<std::string, size_t> columns;
		std::vector<std::vector<std::string_view>> rows;
		std::string text; // The rows view into this

		[[nodiscard]] std::string_view Get(const std::vector<std::string_view>& row, const std::string& column) const
		{
			const auto found = columns.find(column);
			return found != columns.end() && found->second < row.size() ? Trim(row[found->second]) : std::string_view();
		}
		[[nodiscard]] double Number(const std::vector<std::string_view>& row, const std::string& column) const
		{
			return ParseNumber(Get(row, column));
		}
	};

	inline std::optional<Table> ReadTable(const std::filesystem::path& path)
	{
		std::optional<std::string> text = ReadFile(path);
		if (!text)
			return std::nullopt;
		Table table;
		table.text = std::move(*text);
		int stage = 0; // 0: before the names, 1: units, 2: dashes, 3: rows
		ForEachLine(table.text, [&](std::string_view line)
			{
				if (line.empty() || line.front() == '#')
				{
					if (stage == 3 && line.empty())
						stage = 4; // The end of the first table
					return;
				}
				if (stage == 0)
				{
					const std::vector<std::string_view> names = Split(line, '\t');
					for (size_t i = 0; i < names.size(); i++)
						table.columns[std::string(Trim(names[i]))] = i;
					stage = 1;
				}
				else if (stage == 1 || stage == 2)
				{
					stage++;
				}
				else if (stage == 3)
				{
					table.rows.push_back(Split(line, '\t'));
				}
			});
		return table;
	}

	// "NGC 0224", "NGC_0224" and "NGC224" alike: upper case, without spaces, underscores or the
	// leading zeros of the number ("MESSIER031" becomes "M31")
	inline std::string NormaliseId(std::string_view id)
	{
		std::string text;
		for (const char c : Trim(id))
		{
			if (c != ' ' && c != '_')
				text += (char)std::toupper((unsigned char)c);
		}
		if (text.rfind("MESSIER", 0) == 0)
			text = "M" + text.substr(7);
		// Drop leading zeros of the first number after the letters
		size_t letters = 0;
		while (letters < text.size() && std::isalpha((unsigned char)text[letters]))
			letters++;
		size_t zeros = letters;
		while (zeros + 1 < text.size() && text[zeros] == '0' && std::isdigit((unsigned char)text[zeros + 1]))
			zeros++;
		return text.substr(0, letters) + text.substr(zeros);
	}

	// A catalogue designation for display: "NGC 224", "M31", "ESO 349-031"
	inline std::string PrettyId(std::string_view id)
	{
		const std::string text = NormaliseId(id);
		size_t letters = 0;
		while (letters < text.size() && std::isalpha((unsigned char)text[letters]))
			letters++;
		if (letters <= 1 || letters >= text.size() || !std::isdigit((unsigned char)text[letters]))
			return text;
		return text.substr(0, letters) + " " + text.substr(letters);
	}

	inline std::string FormatDistance(const double parsecs)
	{
		char text[64];
		if (parsecs < 1000.0)
			std::snprintf(text, sizeof(text), "%.3g pc (%.3g light years)", parsecs, parsecs * 3.26156);
		else if (parsecs < 1.0e6)
			std::snprintf(text, sizeof(text), "%.3g kpc (%.3g thousand light years)", parsecs / 1e3, parsecs * 3.26156e-3);
		else
			std::snprintf(text, sizeof(text), "%.3g Mpc (%.3g million light years)", parsecs / 1e6, parsecs * 3.26156e-6);
		return text;
	}

	// A stable pseudo-random number in [0, 1) for a name
	inline float Seed(std::string_view text)
	{
		uint32_t hash = 2166136261u;
		for (const char c : text)
			hash = (hash ^ (uint8_t)c) * 16777619u;
		hash ^= hash >> 15;
		hash *= 0x2c1b3c6du;
		hash ^= hash >> 12;
		return (float)(hash & 0xffffff) / 16777216.0f;
	}

	// A star's surface temperature from its B - V colour (Ballesteros 2012)
	inline float TemperatureFromColour(const double bv)
	{
		const double c = std::clamp(bv, -0.4, 2.0);
		return (float)(4600.0 * (1.0 / (0.92 * c + 1.7) + 1.0 / (0.92 * c + 0.62)));
	}

	// Or from its spectral class, without a colour
	inline float TemperatureFromSpectrum(std::string_view spectrum)
	{
		switch (spectrum.empty() ? 'G' : std::toupper((unsigned char)spectrum.front()))
		{
		case 'O': return 35000.0f;
		case 'B': return 18000.0f;
		case 'A': return 9000.0f;
		case 'F': return 6800.0f;
		case 'G': return 5600.0f;
		case 'K': return 4500.0f;
		case 'M': return 3300.0f;
		case 'D': return 15000.0f; // White dwarfs
		default: return 5600.0f;
		}
	}

	// ---- OpenNGC: names and position angles -----------------------------------------------

	struct NgcObject
	{
		std::string displayName; // Its common name, Messier number or NGC/IC designation
		std::string designation; // "M31 / NGC 224"
		std::string type;
		std::string hubble;
		glm::dvec3 direction{ 0.0 }; // World axes
		double majorAxis = 0.0;      // Arcminutes
		double minorAxis = 0.0;
		double positionAngle = NaN;  // Degrees
	};

	inline bool IsNebulaType(const std::string& type)
	{
		return type == "PN" || type == "HII" || type == "EmN" || type == "Neb" || type == "RfN" || type == "SNR" || type == "Cl+N";
	}

	struct NgcIndex
	{
		std::vector<NgcObject> objects;
		std::unordered_map<std::string, size_t> byId; // Normalised designations
		std::vector<size_t> nebulae;
		std::vector<size_t> galaxies;

		[[nodiscard]] const NgcObject* Find(std::string_view id) const
		{
			const auto found = byId.find(NormaliseId(id));
			return found != byId.end() ? &objects[found->second] : nullptr;
		}

		// The nearest of `candidates` to a direction within `radius` (radians), if any
		[[nodiscard]] const NgcObject* Nearest(const std::vector<size_t>& candidates, const glm::dvec3& direction, const double radius) const
		{
			const NgcObject* best = nullptr;
			double bestAngle = std::numeric_limits<double>::max();
			for (const size_t i : candidates)
			{
				const NgcObject& object = objects[i];
				const double limit = radius;
				const double cosine = glm::dot(object.direction, direction);
				if (cosine < std::cos(limit))
					continue;
				const double angle = std::acos(std::min(cosine, 1.0));
				if (angle < bestAngle)
				{
					bestAngle = angle;
					best = &object;
				}
			}
			return best;
		}
	};

	// Common names OpenNGC doesn't give, for galaxies shown close up (by normalised designation)
	inline constexpr std::pair<const char*, const char*> EXTRA_COMMON_NAMES[] = {
		{ "NGC4151", "Eye of Sauron Galaxy" }, { "NGC7742", "Fried Egg Galaxy" } };

	inline std::string_view ExtraCommonName(std::string_view id)
	{
		const std::string normalised = NormaliseId(id);
		for (const auto& [extraId, name] : EXTRA_COMMON_NAMES)
		{
			if (normalised == extraId)
				return name;
		}
		return {};
	}

	inline NgcIndex LoadOpenNgc(const std::filesystem::path& path, std::vector<std::string>& report)
	{
		NgcIndex index;
		const std::optional<std::string> text = ReadFile(path);
		if (!text)
		{
			report.push_back("NGC.csv: not found (no common names)");
			return index;
		}
		std::unordered_map<std::string, size_t> columns;
		bool header = true;
		ForEachLine(*text, [&](std::string_view line)
			{
				const std::vector<std::string_view> fields = Split(line, ';');
				if (header)
				{
					for (size_t i = 0; i < fields.size(); i++)
						columns[std::string(Trim(fields[i]))] = i;
					header = false;
					return;
				}
				auto Get = [&](const char* column) -> std::string_view
				{
					const auto found = columns.find(column);
					return found != columns.end() && found->second < fields.size() ? Trim(fields[found->second]) : std::string_view();
				};
				const std::string type(Get("Type"));
				if (type.empty() || type == "Dup" || type == "NonEx")
					return;
				const double ra = ParseSexagesimal(Get("RA")) * 15.0, dec = ParseSexagesimal(Get("Dec"));
				if (!IsNumber(ra) || !IsNumber(dec))
					return;

				NgcObject object;
				object.type = type;
				object.hubble = std::string(Get("Hubble"));
				object.direction = Universe::EquatorialDirectionToWorld(ra, dec);
				const double major = ParseNumber(Get("MajAx"));
				object.majorAxis = IsNumber(major) ? major : 0.0;
				const double minorSize = ParseNumber(Get("MinAx"));
				object.minorAxis = IsNumber(minorSize) ? minorSize : object.majorAxis;
				object.positionAngle = ParseNumber(Get("PosAng"));
				const std::string name = PrettyId(Get("Name"));
				const std::string_view messier = Get("M");
				const std::string messierName = messier.empty() ? std::string() : "M" + std::to_string((int)ParseNumber(messier));
				object.designation = messierName.empty() ? name : messierName + " / " + name;
				// Its first common name ("Orion Nebula" rather than "Great Orion Nebula")
				const std::vector<std::string_view> commonNames = Split(Get("Common names"), ',');
				std::string_view common = Trim(commonNames.front());
				if (common.rfind("Great ", 0) == 0 && commonNames.size() > 1)
					common = Trim(commonNames[1]);
				if (common.empty())
					common = ExtraCommonName(Get("Name"));
				object.displayName = !common.empty() ? std::string(common) : !messierName.empty() ? messierName : name;

				const size_t i = index.objects.size();
				index.objects.push_back(std::move(object));
				index.byId.emplace(NormaliseId(Get("Name")), i);
				if (!messierName.empty())
					index.byId.emplace(NormaliseId(messierName), i);
				for (const std::string_view id : Split(Get("Identifiers"), ','))
				{
					if (!Trim(id).empty())
						index.byId.emplace(NormaliseId(id), i);
				}
				if (IsNebulaType(type))
					index.nebulae.push_back(i);
				else if (type == "G")
					index.galaxies.push_back(i);
			});
		report.push_back("NGC.csv: " + std::to_string(index.objects.size()) + " NGC and IC objects (for names)");
		return index;
	}

	// An open cluster with a Gaia distance, for the nebulae it lights
	struct Cluster
	{
		glm::dvec3 direction{ 0.0 };
		double radius = 0.0;   // Tidal radius (radians)
		double distance = 0.0; // Parsecs
		std::string name;
	};

	// ---- The loaders (each in the Catalogue*.cpp named for what it loads) ----------------------
	void LoadStars(const std::filesystem::path& path, Catalogue& catalogue);
	void LoadStarClusters(const std::filesystem::path& directory, const NgcIndex& ngc, Catalogue& catalogue);
	void MatchConstellationStars(Catalogue& catalogue);
	void LoadConstellations(const std::filesystem::path& path, Catalogue& catalogue);
	void LoadExoplanets(const std::filesystem::path& path, Catalogue& catalogue);
	void LoadPulsars(const std::filesystem::path& path, Catalogue& catalogue);
	void LoadXrayBinaries(const std::filesystem::path& directory, Catalogue& catalogue);
	std::vector<Cluster> LoadClusters(const std::filesystem::path& path, std::vector<std::string>& report);
	void LoadNebulae(const std::filesystem::path& directory, const NgcIndex& ngc, Catalogue& catalogue);
	// The colour of a galaxy's stars (K) by its type
	float GalaxyTemperature(double typeCode, SpriteShape shape);
	void LoadGalaxies(const std::filesystem::path& directory, const NgcIndex& ngc, Catalogue& catalogue);
	void LoadSmallBodies(const std::filesystem::path& path, Catalogue& catalogue);
}
