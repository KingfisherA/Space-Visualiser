// Nebulae: planetary nebulae, H II regions and supernova remnants, at their measured distances
#include "SV/Universe/CatalogueLoading.hpp"

namespace SV::CatalogueLoading
{
	// ---- Nebulae ----------------------------------------------------------------------------

	// A nebula as it is parsed, before it is named
	struct NebulaEntry
	{
		ExtendedObject nebula;
		std::string designation; // In its catalogue
		std::string region;      // H II regions: the region its source is part of
		const NgcObject* known = nullptr; // The OpenNGC object it was matched to
		double matchScore = 0.0;
	};

	std::optional<ExtendedObject> MakeNebula(const glm::dvec3& direction, const double distance, double radius, const CatalogueKind kind,
											 const SpriteShape shape, const std::string& designation, const double axisRatio)
	{
		if (!IsNumber(distance) || distance <= 0.0 || !IsNumber(radius))
			return std::nullopt;
		radius = std::max(radius, (double)MIN_NEBULA_RADIUS);
		ExtendedObject nebula;
		nebula.position = direction * distance;
		nebula.kind = kind;
		nebula.shape = shape;
		nebula.radius = (float)radius;
		nebula.axisRatio = (float)std::clamp(IsNumber(axisRatio) ? axisRatio : 1.0, 0.3, 1.0);
		nebula.seed = Seed(designation);
		// Turned about the line of sight at random
		const glm::dvec3 north = Universe::EquatorialDirectionToWorld(0.0, 90.0);
		const glm::dvec3 up = glm::normalize(north - glm::dot(north, direction) * direction);
		const glm::dvec3 east = glm::cross(up, direction);
		const double angle = nebula.seed * 2.0 * std::numbers::pi;
		nebula.majorAxis = glm::vec3(std::cos(angle) * up + std::sin(angle) * east);
		nebula.normal = glm::vec3(-direction);
		nebula.distance = (float)distance;
		nebula.name = designation;
		return nebula;
	}

	float NebulaSurfaceBrightness(const CatalogueKind kind)
	{
		return kind == CatalogueKind::PlanetaryNebula ? PLANETARY_NEBULA_BRIGHTNESS
			   : kind == CatalogueKind::HIIRegion	 ? HII_REGION_BRIGHTNESS
													 : SUPERNOVA_REMNANT_BRIGHTNESS;
	}

	// Whether an OpenNGC object's type can be a nebula of this kind
	bool IsCompatible(const std::string& type, const CatalogueKind kind)
	{
		switch (kind)
		{
		case CatalogueKind::PlanetaryNebula: return type == "PN";
		case CatalogueKind::SupernovaRemnant: return type == "SNR";
		default: return type == "HII" || type == "EmN" || type == "Neb" || type == "Cl+N" || type == "RfN";
		}
	}

	CatalogueKind KindOfNgcType(const std::string& type)
	{
		return type == "PN" ? CatalogueKind::PlanetaryNebula : type == "SNR" ? CatalogueKind::SupernovaRemnant : CatalogueKind::HIIRegion;
	}

	std::vector<Cluster> LoadClusters(const std::filesystem::path& path, std::vector<std::string>& report)
	{
		std::vector<Cluster> clusters;
		const std::optional<Table> table = ReadTable(path);
		if (!table)
		{
			report.push_back("clusters.tsv: not found");
			return clusters;
		}
		for (const auto& row : table->rows)
		{
			const double distance = table->Number(row, "dist50");
			if (table->Get(row, "Type") != "o" || !IsNumber(distance))
				continue;
			Cluster cluster;
			cluster.direction = Universe::EquatorialDirectionToWorld(table->Number(row, "_RAJ2000"), table->Number(row, "_DEJ2000"));
			const double radius = table->Number(row, "rt");
			cluster.radius = (IsNumber(radius) ? radius : 0.1) * Universe::DEGREES;
			cluster.distance = distance;
			std::string name(table->Get(row, "Name"));
			std::replace(name.begin(), name.end(), '_', ' ');
			cluster.name = name;
			clusters.push_back(std::move(cluster));
		}
		report.push_back("clusters.tsv: " + std::to_string(clusters.size()) + " open clusters (Hunt & Reffert 2023, for nebulae's distances)");
		return clusters;
	}

	void LoadNebulae(const std::filesystem::path& directory, const NgcIndex& ngc, Catalogue& catalogue)
	{
		std::vector<NebulaEntry> entries;
		auto Add = [&](std::optional<ExtendedObject> nebula, const std::string& designation, std::string region = {})
		{
			if (nebula)
				entries.push_back({ std::move(*nebula), designation, std::move(region) });
		};

		// Planetary nebulae, at their central stars' Gaia distances
		size_t planetaryCount = 0;
		if (const std::optional<Table> table = ReadTable(directory / "pne.tsv"))
		{
			for (const auto& row : table->rows)
			{
				const std::string_view status = table->Get(row, "pnStat");
				const double reliability = table->Number(row, "Rel");
				if ((status != "T" && status != "L") || !(reliability >= 0.5))
					continue;
				const double distance = table->Number(row, "rcomb");
				const std::string name(table->Get(row, "Name"));
				Add(MakeNebula(Universe::EquatorialDirectionToWorld(table->Number(row, "pnRAdeg"), table->Number(row, "pnDEdeg")), distance,
							   table->Number(row, "pnRad") * ARCSEC * distance, CatalogueKind::PlanetaryNebula, SpriteShape::PlanetaryNebula,
							   name, 0.6 + 0.4 * Seed(name + "q")), name);
			}
			planetaryCount = entries.size();
			catalogue.report.push_back("pne.tsv: " + std::to_string(planetaryCount) + " planetary nebulae (Chornay & Walton 2021)");
		}
		else
		{
			catalogue.report.push_back("pne.tsv: not found");
		}

		// H II regions with distances: a region (such as Orion A) can be several WISE sources
		if (const std::optional<Table> table = ReadTable(directory / "hii.tsv"))
		{
			const size_t before = entries.size();
			for (const auto& row : table->rows)
			{
				const double distance = table->Number(row, "Dist") * 1000.0;
				const std::string region(table->Get(row, "HIIName"));
				const size_t semicolon = region.find(';');
				const std::string wise = "WISE " + std::string(table->Get(row, "WISE"));
				const std::string name = semicolon != std::string::npos ? std::string(Trim(std::string_view(region).substr(semicolon + 1))) : wise;
				std::optional<ExtendedObject> nebula = MakeNebula(
					Universe::EquatorialDirectionToWorld(table->Number(row, "_RAJ2000"), table->Number(row, "_DEJ2000")), distance,
					table->Number(row, "Rad") * ARCSEC * distance, CatalogueKind::HIIRegion, SpriteShape::HIIRegion, wise, 0.7 + 0.3 * Seed(wise + "q"));
				if (nebula)
					nebula->name = name;
				Add(std::move(nebula), wise, region.empty() ? wise : region);
			}
			catalogue.report.push_back("hii.tsv: " + std::to_string(entries.size() - before) + " H II regions with distances (WISE, Anderson et al. 2014)");
		}
		else
		{
			catalogue.report.push_back("hii.tsv: not found");
		}

		// Supernova remnants with distances
		if (const std::optional<Table> table = ReadTable(directory / "snr.tsv"))
		{
			const size_t before = entries.size();
			for (const auto& row : table->rows)
			{
				const double distance = table->Number(row, "X") * 1000.0;
				const double major = table->Number(row, "Size1"), minorSize = table->Number(row, "Size2");
				const double size = IsNumber(minorSize) ? std::sqrt(major * minorSize) : major;
				const std::string designation = "SNR " + std::string(table->Get(row, "SNR"));
				Add(MakeNebula(Universe::EquatorialDirectionToWorld(table->Number(row, "_RAJ2000"), table->Number(row, "_DEJ2000")), distance,
							   0.5 * size * ARCMIN * distance, CatalogueKind::SupernovaRemnant,
							   table->Get(row, "Type") == "F" ? SpriteShape::FilledRemnant : SpriteShape::ShellRemnant, designation,
							   major > 0.0 ? minorSize / major : 1.0), designation);
			}
			catalogue.report.push_back("snr.tsv: " + std::to_string(entries.size() - before) + " supernova remnants (Ranasinghe & Leahy 2023)");
		}
		else
		{
			catalogue.report.push_back("snr.tsv: not found");
		}

		// Each well known nebula of OpenNGC (with a common name or a Messier number) names the
		// catalogue nebula that best matches it: of a compatible kind, over it and of a similar
		// size. Those not in the catalogues (without distances there) are added at the distance
		// of the open cluster lighting them, if there is one.
		// The largest first, and each name once (IC 4703 is the Eagle Nebula's core, NGC 6611 all of it)
		const std::vector<Cluster> clusters = LoadClusters(directory / "clusters.tsv", catalogue.report);
		std::vector<size_t> order = ngc.nebulae;
		std::stable_sort(order.begin(), order.end(), [&](const size_t a, const size_t b) { return ngc.objects[a].majorAxis > ngc.objects[b].majorAxis; });
		std::unordered_map<std::string, bool> usedNames;
		size_t clusterCount = 0;
		for (const size_t n : order)
		{
			const NgcObject& known = ngc.objects[n];
			if (known.displayName == known.designation && known.designation.rfind('M', 0) != 0)
				continue; // Only an NGC or IC number
			if (!usedNames.emplace(known.displayName, true).second)
				continue;
			const double knownRadius = 0.5 * std::sqrt(known.majorAxis * known.minorAxis) * ARCMIN;
			NebulaEntry* best = nullptr;
			double bestScore = 1.5;
			for (NebulaEntry& entry : entries)
			{
				if (!IsCompatible(known.type, entry.nebula.kind))
					continue;
				const double distance = entry.nebula.distance;
				const glm::dvec3 direction = entry.nebula.position / (double)distance;
				const double angularRadius = entry.nebula.radius / distance;
				const double reach = knownRadius + angularRadius + 2.0 * ARCMIN;
				const double cosine = glm::dot(direction, known.direction);
				if (cosine < std::cos(reach))
					continue;
				const double angle = std::acos(std::min(cosine, 1.0));
				const double score = angle / reach + 0.5 * std::abs(std::log(std::max(angularRadius, 0.5 * ARCMIN) / std::max(knownRadius, 0.5 * ARCMIN)));
				if (score < bestScore && (entry.known == nullptr || score < entry.matchScore))
				{
					bestScore = score;
					best = &entry;
				}
			}
			if (best != nullptr)
			{
				best->known = &known;
				best->matchScore = bestScore;
				continue;
			}

			const Cluster* lighting = nullptr;
			// (Within the nebula)
			double nearest = std::max(knownRadius, 5.0 * ARCMIN);
			for (const Cluster& cluster : clusters)
			{
				const double angle = std::acos(std::min(glm::dot(cluster.direction, known.direction), 1.0));
				if (angle < nearest)
				{
					nearest = angle;
					lighting = &cluster;
				}
			}
			if (lighting == nullptr || knownRadius <= 0.0)
				continue;
			const CatalogueKind kind = KindOfNgcType(known.type);
			std::optional<ExtendedObject> nebula = MakeNebula(known.direction, lighting->distance, knownRadius * lighting->distance, kind,
															  kind == CatalogueKind::PlanetaryNebula ? SpriteShape::PlanetaryNebula : SpriteShape::HIIRegion,
															  known.designation, 0.8);
			if (!nebula)
				continue;
			entries.push_back({ std::move(*nebula), "lit by the cluster " + lighting->name, {}, &known, 0.0 });
			clusterCount++;
		}
		if (clusterCount > 0)
			catalogue.report.push_back("NGC.csv: " + std::to_string(clusterCount) + " more nebulae at their clusters' distances");

		// Supernova remnants with a pulsar in them whose distance is measured better (by parallax
		// or otherwise, as the Crab's) are moved to it, keeping their size on the sky
		for (NebulaEntry& entry : entries)
		{
			ExtendedObject& nebula = entry.nebula;
			if (nebula.kind != CatalogueKind::SupernovaRemnant)
				continue;
			const glm::dvec3 direction = nebula.position / (double)nebula.distance;
			const double angularRadius = nebula.radius / nebula.distance;
			for (const CompactSource& pulsar : catalogue.compactSources)
			{
				if (!pulsar.inRemnant || !pulsar.measuredDistance)
					continue;
				const double distance = glm::length(pulsar.position);
				if (glm::dot(pulsar.position / distance, direction) < std::cos(std::max(angularRadius, 3.0 * ARCMIN)))
					continue;
				nebula.position = direction * distance;
				nebula.radius = (float)(angularRadius * distance);
				nebula.distance = (float)distance;
				entry.designation += ", at the distance of PSR " + pulsar.name.substr(4);
				break;
			}
		}

		// Finished: named, sized to at least their optical extent, described and labelled (each
		// named nebula, every planetary nebula and remnant, and each H II region once)
		std::unordered_map<std::string, std::pair<double, size_t>> regions; // Region: radius, nebula
		for (NebulaEntry& entry : entries)
		{
			ExtendedObject& nebula = entry.nebula;
			std::string designations = entry.designation;
			if (entry.known != nullptr)
			{
				nebula.name = entry.known->displayName;
				nebula.radius = std::max(nebula.radius, (float)(0.5 * std::sqrt(entry.known->majorAxis * entry.known->minorAxis) * ARCMIN * nebula.distance));
				const bool repeated = entry.known->designation.find(entry.designation) != std::string::npos;
				designations = entry.known->designation + (repeated ? "" : ", " + entry.designation);
			}
			nebula.luminosity = NebulaSurfaceBrightness(nebula.kind) * (float)std::numbers::pi * nebula.radius * nebula.radius;
			char description[320];
			std::snprintf(description, sizeof(description), "%s, %s\n%.3g pc across\n%s", GetCatalogueKindName(nebula.kind),
						  FormatDistance(nebula.distance).c_str(), 2.0 * nebula.radius, designations.c_str());
			nebula.description = description;
			nebula.designation = designations;

			const size_t index = catalogue.nebulae.size();
			if (entry.known != nullptr || nebula.kind != CatalogueKind::HIIRegion)
			{
				const float priority = (entry.known != nullptr ? 3.0f : 0.0f) + std::log10(nebula.radius);
				catalogue.landmarks.push_back({ nebula.name, nebula.description, nebula.kind, nebula.position, nebula.radius, nebula.luminosity, priority });
			}
			else
			{
				auto [region, added] = regions.emplace(entry.region, std::pair{ (double)nebula.radius, index });
				if (!added && nebula.radius > region->second.first)
					region->second = { nebula.radius, index };
			}
			catalogue.nebulae.push_back(std::move(nebula));
		}
		for (const auto& [region, largest] : regions)
		{
			const ExtendedObject& nebula = catalogue.nebulae[largest.second];
			catalogue.landmarks.push_back({ nebula.name, nebula.description, nebula.kind, nebula.position, nebula.radius, nebula.luminosity,
											std::log10(nebula.radius) });
		}
	}
}
