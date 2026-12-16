// The stars of the catalogues: the HYG stars, star clusters, constellations and exoplanets
#include "SV/Universe/CatalogueLoading.hpp"

namespace SV::CatalogueLoading
{
	// ---- Stars ------------------------------------------------------------------------------

	// Stars named as landmarks beyond those with proper names: every star with a Bayer or
	// Flamsteed designation, every star to this magnitude (a little past what the eye can see,
	// about the faintest drawn from the solar system at the default exposure, so any star seen
	// there can be clicked on) and the nearby stars of the Gliese catalogue (within this many
	// parsecs)
	constexpr double LANDMARK_MAGNITUDE = 7.5;
	constexpr double NEARBY_STAR_DISTANCE = 20.0;

	// A Bayer letter as HYG abbreviates it ("Alp", "Pi-1") spelled out ("Alpha", "Pi1")
	std::string BayerLetter(const std::string_view abbreviation)
	{
		static constexpr std::pair<std::string_view, std::string_view> LETTERS[] = {
			{ "Alp", "Alpha" }, { "Bet", "Beta" }, { "Gam", "Gamma" }, { "Del", "Delta" }, { "Eps", "Epsilon" }, { "Zet", "Zeta" },
			{ "Eta", "Eta" }, { "The", "Theta" }, { "Iot", "Iota" }, { "Kap", "Kappa" }, { "Lam", "Lambda" }, { "Mu", "Mu" },
			{ "Nu", "Nu" }, { "Xi", "Xi" }, { "Omi", "Omicron" }, { "Pi", "Pi" }, { "Rho", "Rho" }, { "Sig", "Sigma" },
			{ "Tau", "Tau" }, { "Ups", "Upsilon" }, { "Phi", "Phi" }, { "Chi", "Chi" }, { "Psi", "Psi" }, { "Ome", "Omega" } };
		const size_t dash = abbreviation.find('-');
		const std::string_view letter = abbreviation.substr(0, dash);
		std::string name(letter);
		for (const auto& [abbreviated, full] : LETTERS)
		{
			if (abbreviated == letter)
				name = full;
		}
		if (dash != std::string_view::npos)
			name += abbreviation.substr(dash + 1);
		return name;
	}

	// The genitive of a constellation's IAU abbreviation ("Ori" -> "Orionis"), as in a star's
	// Bayer or Flamsteed designation
	std::string_view ConstellationGenitive(const std::string_view abbreviation)
	{
		static constexpr std::pair<std::string_view, std::string_view> GENITIVES[] = {
			{ "And", "Andromedae" }, { "Ant", "Antliae" }, { "Aps", "Apodis" }, { "Aqr", "Aquarii" }, { "Aql", "Aquilae" },
			{ "Ara", "Arae" }, { "Ari", "Arietis" }, { "Aur", "Aurigae" }, { "Boo", "Bootis" }, { "Cae", "Caeli" },
			{ "Cam", "Camelopardalis" }, { "Cnc", "Cancri" }, { "CVn", "Canum Venaticorum" }, { "CMa", "Canis Majoris" },
			{ "CMi", "Canis Minoris" }, { "Cap", "Capricorni" }, { "Car", "Carinae" }, { "Cas", "Cassiopeiae" },
			{ "Cen", "Centauri" }, { "Cep", "Cephei" }, { "Cet", "Ceti" }, { "Cha", "Chamaeleontis" }, { "Cir", "Circini" },
			{ "Col", "Columbae" }, { "Com", "Comae Berenices" }, { "CrA", "Coronae Australis" }, { "CrB", "Coronae Borealis" },
			{ "Crv", "Corvi" }, { "Crt", "Crateris" }, { "Cru", "Crucis" }, { "Cyg", "Cygni" }, { "Del", "Delphini" },
			{ "Dor", "Doradus" }, { "Dra", "Draconis" }, { "Equ", "Equulei" }, { "Eri", "Eridani" }, { "For", "Fornacis" },
			{ "Gem", "Geminorum" }, { "Gru", "Gruis" }, { "Her", "Herculis" }, { "Hor", "Horologii" }, { "Hya", "Hydrae" },
			{ "Hyi", "Hydri" }, { "Ind", "Indi" }, { "Lac", "Lacertae" }, { "Leo", "Leonis" }, { "LMi", "Leonis Minoris" },
			{ "Lep", "Leporis" }, { "Lib", "Librae" }, { "Lup", "Lupi" }, { "Lyn", "Lyncis" }, { "Lyr", "Lyrae" },
			{ "Men", "Mensae" }, { "Mic", "Microscopii" }, { "Mon", "Monocerotis" }, { "Mus", "Muscae" }, { "Nor", "Normae" },
			{ "Oct", "Octantis" }, { "Oph", "Ophiuchi" }, { "Ori", "Orionis" }, { "Pav", "Pavonis" }, { "Peg", "Pegasi" },
			{ "Per", "Persei" }, { "Phe", "Phoenicis" }, { "Pic", "Pictoris" }, { "Psc", "Piscium" }, { "PsA", "Piscis Austrini" },
			{ "Pup", "Puppis" }, { "Pyx", "Pyxidis" }, { "Ret", "Reticuli" }, { "Sge", "Sagittae" }, { "Sgr", "Sagittarii" },
			{ "Sco", "Scorpii" }, { "Scl", "Sculptoris" }, { "Sct", "Scuti" }, { "Ser", "Serpentis" }, { "Sex", "Sextantis" },
			{ "Tau", "Tauri" }, { "Tel", "Telescopii" }, { "Tri", "Trianguli" }, { "TrA", "Trianguli Australis" },
			{ "Tuc", "Tucanae" }, { "UMa", "Ursae Majoris" }, { "UMi", "Ursae Minoris" }, { "Vel", "Velorum" },
			{ "Vir", "Virginis" }, { "Vol", "Volantis" }, { "Vul", "Vulpeculae" } };
		for (const auto& [abbreviated, genitive] : GENITIVES)
		{
			if (abbreviated == abbreviation)
				return genitive;
		}
		return abbreviation;
	}

	// A star's catalogue designations, best known first: its Bayer designation ("Alpha
	// Orionis"), Flamsteed's ("58 Orionis"), Gliese's ("GJ 551"), then its Henry Draper and
	// Hipparcos numbers
	std::vector<std::string> StarDesignations(const std::string_view bayer, const std::string_view flamsteed, const std::string_view constellation,
											  const std::string_view gliese, const std::string_view hd, const std::string_view hip)
	{
		std::vector<std::string> names;
		const std::string genitive(ConstellationGenitive(constellation));
		if (!bayer.empty() && !constellation.empty())
			names.push_back(BayerLetter(bayer) + " " + genitive);
		if (!flamsteed.empty() && !constellation.empty())
			names.push_back(std::string(flamsteed) + " " + genitive);
		if (!gliese.empty())
			names.emplace_back(gliese);
		if (!hd.empty())
			names.push_back("HD " + std::string(hd));
		if (!hip.empty())
			names.push_back("HIP " + std::string(hip));
		return names;
	}

	void LoadStars(const std::filesystem::path& path, Catalogue& catalogue)
	{
		const std::optional<std::string> text = ReadFile(path);
		if (!text)
		{
			catalogue.report.push_back("hygdata_v41.csv: not found");
			return;
		}
		std::unordered_map<std::string, size_t> columns;
		bool header = true;
		ForEachLine(*text, [&](std::string_view line)
			{
				if (line.empty())
					return;
				const std::vector<std::string> fields = SplitQuoted(line);
				if (header)
				{
					for (size_t i = 0; i < fields.size(); i++)
						columns[fields[i]] = i;
					header = false;
					return;
				}
				auto Get = [&](const char* column) -> std::string_view
				{
					const auto found = columns.find(column);
					return found != columns.end() && found->second < fields.size() ? std::string_view(fields[found->second]) : std::string_view();
				};
				// Without the Sun (drawn by the solar system), or stars of unknown distance
				const double distance = ParseNumber(Get("dist"));
				if (!IsNumber(distance) || distance <= 0.0 || distance >= 100000.0)
					return;
				const double absoluteMagnitude = ParseNumber(Get("absmag"));
				if (!IsNumber(absoluteMagnitude))
					return;

				CatalogueStar star;
				star.position = EquatorialToWorld({ ParseNumber(Get("x")), ParseNumber(Get("y")), ParseNumber(Get("z")) });
				star.luminosity = (float)std::pow(10.0, -0.4 * (absoluteMagnitude - SUN_ABSOLUTE_V));
				const double colour = ParseNumber(Get("ci"));
				const std::string_view spectrum = Trim(Get("spect"));
				star.temperature = IsNumber(colour) ? TemperatureFromColour(colour) : TemperatureFromSpectrum(spectrum);
				// Its space velocity (pc/yr, equatorial; from its proper motion and radial velocity)
				const double vx = ParseNumber(Get("vx")), vy = ParseNumber(Get("vy")), vz = ParseNumber(Get("vz"));
				if (IsNumber(vx) && IsNumber(vy) && IsNumber(vz))
					star.velocity = glm::vec3(EquatorialToWorld({ vx, vy, vz }));
				const double hip = ParseNumber(Trim(Get("hip"))), hd = ParseNumber(Trim(Get("hd")));
				if (IsNumber(hip) && hip > 0.0)
					catalogue.starsByHip.emplace((long)hip, catalogue.stars.size());
				if (IsNumber(hd) && hd > 0.0)
					catalogue.starsByHd.emplace((long)hd, catalogue.stars.size());
				catalogue.stars.push_back(star);

				// Landmarks: the stars with proper names, then those with designations people know them by
				const std::string_view proper = Trim(Get("proper"));
				const std::string_view bayer = Trim(Get("bayer")), flamsteed = Trim(Get("flam"));
				const std::string_view gliese = Trim(Get("gl"));
				const double magnitude = ParseNumber(Get("mag"));
				const bool visible = IsNumber(magnitude) && magnitude < LANDMARK_MAGNITUDE;
				const bool nearby = !gliese.empty() && distance < NEARBY_STAR_DISTANCE;
				if (!proper.empty() || !bayer.empty() || !flamsteed.empty() || visible || nearby)
				{
					std::vector<std::string> designations = StarDesignations(bayer, flamsteed, Trim(Get("con")), gliese, Trim(Get("hd")), Trim(Get("hip")));
					if (designations.empty())
						return;
					const std::string name = !proper.empty() ? std::string(proper) : designations.front();
					std::string also;
					for (const std::string& designation : designations)
					{
						if (designation != name)
							also += (also.empty() ? "" : ", ") + designation;
					}
					char description[320];
					std::snprintf(description, sizeof(description), "Star%s%s, %s\nApparent magnitude %.2f, %.3g times the Sun's luminosity%s%s",
								  spectrum.empty() ? "" : " (", spectrum.empty() ? "" : (std::string(spectrum) + ")").c_str(),
								  FormatDistance(distance).c_str(), magnitude, star.luminosity, also.empty() ? "" : "\nAlso ", also.c_str());
					// Those with proper names are labelled first
					const float priority = (float)std::log10(std::max(star.luminosity, 1e-4f)) - (proper.empty() ? 2.0f : 0.0f);
					catalogue.landmarks.push_back({ name, description, CatalogueKind::Star, star.position, 0.0f, star.luminosity, priority,
													star.temperature, star.velocity });
				}
			});
		catalogue.report.push_back("hygdata_v41.csv: " + std::to_string(catalogue.stars.size()) + " stars (HYG 4.1)");
	}


	// Open clusters nearer than this (pc) are drawn only as their stars (the catalogue's: its
	// stars reach about magnitude 9, the brightest of such clusters' members)
	constexpr double RESOLVED_CLUSTER_DISTANCE = 300.0;

	// Common names of open clusters the OpenNGC catalogue doesn't name (by Hunt & Reffert's names)
	const char* ClusterCommonName(const std::string_view name)
	{
		static const std::pair<const char*, const char*> NAMES[] = {
			{ "Melotte_22", "Pleiades" }, { "Melotte_25", "Hyades" }, { "Melotte_111", "Coma Star Cluster" },
			{ "Melotte_20", "Alpha Persei Cluster" }, { "IC_2602", "Southern Pleiades" }, { "IC_2391", "Omicron Velorum Cluster" },
			{ "NGC_4755", "Jewel Box" }, { "NGC_869", "h Persei" }, { "NGC_884", "Chi Persei" }, { "NGC_2632", "Beehive Cluster" },
			{ "NGC_3532", "Wishing Well Cluster" }, { "NGC_6705", "Wild Duck Cluster" }, { "NGC_6405", "Butterfly Cluster" },
			{ "NGC_6475", "Ptolemy Cluster" }, { "NGC_2516", "Southern Beehive" }, { "IC_4665", "Summer Beehive" },
		};
		for (const auto& [id, common] : NAMES)
		{
			if (name == id)
				return common;
		}
		return nullptr;
	}

	void LoadStarClusters(const std::filesystem::path& directory, const NgcIndex& ngc, Catalogue& catalogue)
	{
		// Open clusters
		if (const std::optional<Table> table = ReadTable(directory / "clusters.tsv"))
		{
			const bool hasMembers = table->columns.count("N") > 0;
			size_t count = 0;
			for (const auto& row : table->rows)
			{
				const double distance = table->Number(row, "dist50");
				if (table->Get(row, "Type") != "o" || !IsNumber(distance))
					continue;
				StarCluster cluster;
				const glm::dvec3 direction = Universe::EquatorialDirectionToWorld(table->Number(row, "_RAJ2000"), table->Number(row, "_DEJ2000"));
				cluster.position = direction * distance;
				const double r50 = table->Number(row, "r50pc");
				const double rt = table->Number(row, "rt");
				cluster.radius = (float)(IsNumber(r50) ? r50 : 2.0);
				cluster.tidalRadius = (float)(IsNumber(rt) ? std::max(rt * Universe::DEGREES * distance, (double)cluster.radius) : 4.0 * cluster.radius);
				// Its light from its members (those Gaia sees), each brighter in a younger cluster
				// (with its massive stars still alive), dimmed by the dust in front of it
				const double members = hasMembers && IsNumber(table->Number(row, "N")) ? table->Number(row, "N") : 50.0;
				const double logAge = IsNumber(table->Number(row, "logAge50")) ? table->Number(row, "logAge50") : 8.5;
				const double extinction = IsNumber(table->Number(row, "AV50")) ? table->Number(row, "AV50") : 0.0;
				const double perMember = std::clamp(2.0 * std::pow(10.0, 0.5 * (8.5 - logAge)), 0.5, 40.0);
				cluster.luminosity = (float)(members * perMember * std::pow(10.0, -0.4 * extinction));
				cluster.temperature = (float)std::lerp(14000.0, 5200.0, std::clamp((logAge - 6.5) / 3.0, 0.0, 1.0)) -
									  (float)std::min(extinction * 600.0, 2500.0);
				const std::string_view id = table->Get(row, "Name");
				cluster.seed = Seed(id);
				cluster.resolvedByStars = distance < RESOLVED_CLUSTER_DISTANCE;

				// Landmarks: those with common names, Messier numbers or NGC and IC designations
				std::string designation(id);
				std::replace(designation.begin(), designation.end(), '_', ' ');
				const NgcObject* object = (designation.rfind("NGC ", 0) == 0 || designation.rfind("IC ", 0) == 0) ? ngc.Find(designation) : nullptr;
				const char* common = ClusterCommonName(id);
				if (common != nullptr || object != nullptr)
				{
					const std::string name = common != nullptr ? common : object->displayName;
					const bool known = common != nullptr || name != designation;
					std::string description = "Open cluster of " + std::to_string((int)members) + " stars, " + FormatDistance(distance) +
											  "\nAbout " + std::to_string((int)std::lround(std::pow(10.0, logAge - 6.0))) + " million years old";
					if (name != designation)
						description += "\n" + (object != nullptr ? object->designation : designation);
					catalogue.landmarks.push_back({ name, description, CatalogueKind::OpenCluster, cluster.position, cluster.radius,
													cluster.luminosity, known ? 2.5f : 0.5f });
				}
				catalogue.clusters.push_back(cluster);
				count++;
			}
			catalogue.report.push_back("clusters.tsv: " + std::to_string(count) + " open clusters drawn" +
									   (hasMembers ? "" : " (without member counts: run download_catalogues.py again)"));
		}

		// Globular clusters
		const std::optional<Table> table = ReadTable(directory / "globulars.tsv");
		if (!table)
		{
			catalogue.report.push_back("globulars.tsv: not found");
			return;
		}
		size_t count = 0;
		for (const auto& row : table->rows)
		{
			const double distance = table->Number(row, "Rsun") * 1000.0;
			const double magnitude = table->Number(row, "MVt");
			const double halfLight = table->Number(row, "Rh"); // Arcminutes
			if (!IsNumber(distance) || distance <= 0.0)
				continue;
			const double arcminute = distance * Universe::DEGREES / 60.0; // pc
			StarCluster cluster;
			cluster.globular = true;
			cluster.position = Universe::EquatorialDirectionToWorld(table->Number(row, "_RAJ2000"), table->Number(row, "_DEJ2000")) * distance;
			cluster.radius = (float)((IsNumber(halfLight) ? halfLight : 1.0) * arcminute);
			const double core = table->Number(row, "Rc");
			cluster.coreRadius = (float)(IsNumber(core) ? core * arcminute : 0.3 * cluster.radius);
			const double concentration = table->Number(row, "c");
			cluster.tidalRadius = (float)std::max(cluster.coreRadius * std::pow(10.0, IsNumber(concentration) ? concentration : 1.5),
												  3.0 * (double)cluster.radius);
			cluster.luminosity = (float)std::pow(10.0, -0.4 * ((IsNumber(magnitude) ? magnitude : -7.0) - 4.83));
			// Old, metal-poor stars: yellow-white, the poorest a little bluer
			const double metallicity = table->Number(row, "[Fe/H]");
			cluster.temperature = (float)(5600.0 - 300.0 * std::clamp(IsNumber(metallicity) ? metallicity + 1.5 : 0.0, -1.0, 1.5));
			const std::string id(table->Get(row, "ID"));
			const std::string shortName(table->Get(row, "Name"));
			cluster.seed = Seed(id);
			catalogue.clusters.push_back(cluster);
			count++;

			const NgcObject* object = ngc.Find(id);
			const std::string name = object != nullptr && object->displayName != PrettyId(id) ? object->displayName
									 : !shortName.empty()											? shortName
																									: id;
			char brightness[96];
			std::snprintf(brightness, sizeof(brightness), "\nAbsolute magnitude %.1f (as bright as %.3g thousand Suns)",
						  IsNumber(magnitude) ? magnitude : -7.0, cluster.luminosity / 1000.0);
			std::string description = "Globular cluster, " + FormatDistance(distance) + brightness;
			description += "\n" + (object != nullptr ? object->designation : id);
			const bool known = name != id;
			catalogue.landmarks.push_back({ name, description, CatalogueKind::GlobularCluster, cluster.position, cluster.radius,
											cluster.luminosity, (known ? 2.0f : 0.5f) + (float)std::max(-(magnitude + 6.0), 0.0) * 0.3f });
		}
		catalogue.report.push_back("globulars.tsv: " + std::to_string(count) + " globular clusters (Harris 2010)");
	}

	// constellations.tsv (see Tools/Catalogues/download_catalogues.py)
	// Each constellation figure's point moves with the naked-eye star nearest it (within a fifth of a
	// degree), across the sky by its proper motion
	void MatchConstellationStars(Catalogue& catalogue)
	{
		constexpr double MAX_MAGNITUDE = 6.5;
		const double maxSeparation = std::cos(0.2 * Universe::DEGREES);
		struct Bright
		{
			glm::dvec3 direction;
			glm::dvec3 motion; // Of its direction, per year
		};
		std::vector<Bright> bright;
		for (const CatalogueStar& star : catalogue.stars)
		{
			const double distance = glm::length(star.position);
			if (distance <= 0.0)
				continue;
			// Apparent magnitude, from its luminosity (in the Sun's) and distance
			const double magnitude = SUN_ABSOLUTE_V - 2.5 * std::log10(std::max((double)star.luminosity, 1e-12)) + 5.0 * std::log10(distance / 10.0);
			if (magnitude > MAX_MAGNITUDE)
				continue;
			const glm::dvec3 direction = star.position / distance;
			const glm::dvec3 velocity(star.velocity);
			bright.push_back({ direction, (velocity - direction * glm::dot(velocity, direction)) / distance });
		}
		for (Constellation& constellation : catalogue.constellations)
		{
			constellation.motions.clear();
			for (const std::vector<glm::dvec3>& figure : constellation.figures)
			{
				std::vector<glm::dvec3>& motions = constellation.motions.emplace_back(figure.size(), glm::dvec3(0.0));
				for (size_t i = 0; i < figure.size(); i++)
				{
					double best = maxSeparation;
					for (const Bright& star : bright)
					{
						const double separation = glm::dot(star.direction, figure[i]);
						if (separation > best)
						{
							best = separation;
							motions[i] = star.motion;
						}
					}
				}
			}
		}
	}

	void LoadConstellations(const std::filesystem::path& path, Catalogue& catalogue)
	{
		const std::optional<std::string> text = ReadFile(path);
		if (!text)
		{
			catalogue.report.push_back("constellations.tsv: not found");
			return;
		}
		std::unordered_map<std::string, size_t> byAbbreviation;
		auto Get = [&](const std::string_view abbreviation) -> Constellation&
		{
			const std::string key(abbreviation);
			const auto [found, added] = byAbbreviation.emplace(key, catalogue.constellations.size());
			if (added)
				catalogue.constellations.push_back({ key, key, glm::dvec3(0.0), {}, {} });
			return catalogue.constellations[found->second];
		};
		ForEachLine(*text, [&](const std::string_view line)
			{
				if (line.empty() || line.front() == '#')
					return;
				const std::vector<std::string_view> fields = Split(line, '\t');
				if (fields.size() >= 3 && fields[0] == "F")
				{
					std::vector<glm::dvec3> figure;
					for (const std::string_view point : Split(fields[2], ';'))
					{
						const std::vector<std::string_view> coordinates = Split(Trim(point), ' ');
						if (coordinates.size() == 2)
							figure.push_back(Universe::EquatorialDirectionToWorld(ParseNumber(coordinates[0]), ParseNumber(coordinates[1])));
					}
					if (figure.size() >= 2)
						Get(fields[1]).figures.push_back(std::move(figure));
				}
				else if (fields.size() >= 5 && fields[0] == "N")
				{
					Constellation& constellation = Get(fields[1]);
					constellation.name = std::string(fields[2]);
					constellation.labelDirection = Universe::EquatorialDirectionToWorld(ParseNumber(fields[3]), ParseNumber(fields[4]));
				}
			});
		catalogue.report.push_back("constellations.tsv: " + std::to_string(catalogue.constellations.size()) + " constellations (d3-celestial)");
	}

	std::vector<std::string_view> SplitCsv(std::string_view line);

	// exoplanets.csv (see Tools/Catalogues/download_catalogues.py): the planetary systems, their
	// stars matched to the catalogue's by Hipparcos or Henry Draper number (and added if they
	// aren't among them, as most of the Kepler and TESS stars aren't)
	void LoadExoplanets(const std::filesystem::path& path, Catalogue& catalogue)
	{
		const std::optional<std::string> text = ReadFile(path);
		if (!text)
		{
			catalogue.report.push_back("exoplanets.csv: not found");
			return;
		}
		constexpr double JULIAN_DATE_J2000 = 2451545.0;
		constexpr double AU_PER_PC = 206264.806;
		std::unordered_map<std::string, size_t> systemsByHost;
		std::vector<bool> hostInCatalogue;
		std::unordered_map<std::string, size_t> columns;
		size_t planets = 0;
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

				// Its system, found or added
				const std::string host(Get("hostname"));
				auto [found, added] = systemsByHost.emplace(host, catalogue.planetarySystems.size());
				if (added)
				{
					PlanetarySystemEntry system;
					system.host = host;
					const double teff = Number("st_teff"), radius = Number("st_rad"), mass = Number("st_mass"), logLuminosity = Number("st_lum");
					system.starTemperature = (float)(IsNumber(teff) ? teff : 5000.0);
					system.starRadius = (float)(IsNumber(radius) ? radius : 1.0);
					system.starMass = (float)(IsNumber(mass) && mass > 0.0 ? mass : 1.0);
					system.starLuminosity = (float)(IsNumber(logLuminosity) ? std::pow(10.0, logLuminosity)
																		  : system.starRadius * system.starRadius * std::pow(system.starTemperature / 5772.0, 4.0));
					// The catalogue's star, by its Hipparcos or HD number
					auto Find = [](const std::unordered_map<long, size_t>& index, const std::string_view designation, const char* prefix) -> const size_t*
					{
						if (designation.rfind(prefix, 0) != 0)
							return nullptr;
						const double number = ParseNumber(designation.substr(std::strlen(prefix)));
						if (!IsNumber(number))
							return nullptr;
						const auto it = index.find((long)number);
						return it != index.end() ? &it->second : nullptr;
					};
					const size_t* star = Find(catalogue.starsByHip, Get("hip_name"), "HIP ");
					if (star == nullptr)
						star = Find(catalogue.starsByHd, Get("hd_name"), "HD ");
					if (star != nullptr)
					{
						system.position = catalogue.stars[*star].position;
						system.velocity = catalogue.stars[*star].velocity;
					}
					else
					{
						const double distance = Number("sy_dist");
						if (!IsNumber(distance) || distance <= 0.0)
						{
							systemsByHost.erase(found);
							return;
						}
						system.position = Universe::EquatorialDirectionToWorld(Number("ra"), Number("dec")) * distance;
						CatalogueStar hostStar;
						hostStar.position = system.position;
						hostStar.luminosity = system.starLuminosity;
						hostStar.temperature = system.starTemperature;
						catalogue.stars.push_back(hostStar);
					}
					hostInCatalogue.push_back(star != nullptr);
					catalogue.planetarySystems.push_back(std::move(system));
				}
				PlanetarySystemEntry& system = catalogue.planetarySystems[found->second];

				Exoplanet planet;
				planet.name = std::string(Get("pl_name"));
				const float seed = Seed(planet.name);
				double a = Number("pl_orbsmax"), period = Number("pl_orbper");
				const double starMass = system.starMass;
				if (!IsNumber(a) && IsNumber(period))
				{
					a = std::cbrt(starMass * std::pow(period / 365.25, 2.0));
					planet.assumedOrbit = true;
				}
				if (!IsNumber(period) && IsNumber(a))
				{
					period = 365.25 * std::sqrt(a * a * a / starMass);
					planet.assumedOrbit = true;
				}
				if (!IsNumber(a) || !IsNumber(period) || a <= 0.0 || period <= 0.0)
					return;
				planet.semiMajorAxis = a;
				planet.period = period;
				const double e = Number("pl_orbeccen");
				planet.eccentricity = IsNumber(e) ? std::clamp(e, 0.0, 0.97) : 0.0;
				planet.assumedEccentricity = !IsNumber(e);
				const double inclination = Number("pl_orbincl");
				// (Unknown: as a random orientation's)
				planet.inclination = IsNumber(inclination) ? inclination : std::acos(2.0 * std::fmod(seed * 7.31, 1.0) - 1.0) / Universe::DEGREES;
				planet.assumedInclination = !IsNumber(inclination);
				const double periastron = Number("pl_orblper");
				planet.argumentOfPeriastron = IsNumber(periastron) ? periastron : 360.0 * std::fmod(seed * 3.17, 1.0);
				const double transit = Number("pl_tranmid");
				planet.transits = IsNumber(transit);
				planet.transitTime = planet.transits ? transit - JULIAN_DATE_J2000 : 0.0;
				const double mass = Number("pl_bmasse");
				planet.mass = IsNumber(mass) ? (float)mass : 0.0f;
				const double radius = Number("pl_rade");
				if (IsNumber(radius))
					planet.radius = (float)radius;
				else
				{
					// From its mass (rocky, then gaseous, then degenerate), or as the Earth
					planet.radius = !IsNumber(mass) ? 1.0f
									: mass < 2.0	? (float)std::pow(mass, 0.28)
									: mass < 130.0	? (float)std::min(0.8 * std::pow(mass, 0.59), 14.0)
													: 12.0f;
					planet.assumedRadius = true;
				}
				const double temperature = Number("pl_eqt");
				planet.temperature = IsNumber(temperature) ? (float)temperature
															: (float)(278.0 * std::pow(system.starLuminosity, 0.25) / std::sqrt(a));
				planet.assumedTemperature = !IsNumber(temperature);
				const double year = Number("disc_year");
				planet.discoveryYear = IsNumber(year) ? (int)year : 0;
				planet.discoveryMethod = std::string(Get("discoverymethod"));
				system.planets.push_back(std::move(planet));
				planets++;
			});

		// Each system a landmark, as large as its widest orbit (so going to it shows the system)
		for (size_t i = 0; i < catalogue.planetarySystems.size(); i++)
		{
			PlanetarySystemEntry& system = catalogue.planetarySystems[i];
			if (system.planets.empty())
				continue;
			std::sort(system.planets.begin(), system.planets.end(),
					  [](const Exoplanet& a, const Exoplanet& b) { return a.semiMajorAxis < b.semiMajorAxis; });
			double widest = 0.0;
			std::string names;
			for (const Exoplanet& planet : system.planets)
			{
				widest = std::max(widest, planet.semiMajorAxis * (1.0 + planet.eccentricity));
				std::string shortName = planet.name;
				if (shortName.rfind(system.host + " ", 0) == 0)
					shortName = shortName.substr(system.host.size() + 1);
				names += (names.empty() ? "" : ", ") + shortName;
			}
			const size_t count = system.planets.size();
			std::string description = "Star with " + std::to_string(count) + (count == 1 ? " known planet, " : " known planets, ") +
									  FormatDistance(glm::length(system.position)) + "\nPlanets: " + names;
			catalogue.landmarks.push_back({ system.host, description, CatalogueKind::PlanetarySystem, system.position,
											(float)(widest / AU_PER_PC), system.starLuminosity,
											1.0f + 0.25f * (float)count + (hostInCatalogue[i] ? 0.5f : 0.0f), system.starTemperature, system.velocity });
		}
		catalogue.report.push_back("exoplanets.csv: " + std::to_string(planets) + " planets of " +
								   std::to_string(catalogue.planetarySystems.size()) + " stars (NASA Exoplanet Archive)");
	}
}
