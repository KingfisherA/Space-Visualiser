// Galaxies: the UNGC and the 2MRS, with the Milky Way and the galaxies shown close up
#include "SV/Universe/CatalogueLoading.hpp"

namespace SV::CatalogueLoading
{
	// ---- Galaxies ---------------------------------------------------------------------------

	// The disc's orientation: its major axis at a position angle (degrees, from north through
	// east) and its normal tilted from the line of sight by the inclination
	// (`nearSide` +1 for the end of the minor axis at positionAngle - 90 degrees to be the nearer,
	// -1 for the other, 0 to choose at random)
	void Orient(ExtendedObject& galaxy, const glm::dvec3& direction, const double positionAngle, const double inclination, const double nearSide = 0.0)
	{
		const glm::dvec3 north = Universe::EquatorialDirectionToWorld(0.0, 90.0);
		const glm::dvec3 up = glm::normalize(north - glm::dot(north, direction) * direction);
		const glm::dvec3 east = glm::cross(up, direction);
		const double pa = positionAngle * Universe::DEGREES, i = inclination * Universe::DEGREES;
		const glm::dvec3 major = std::cos(pa) * up + std::sin(pa) * east;
		const glm::dvec3 minorAxis = -std::sin(pa) * up + std::cos(pa) * east;
		// Which side is nearer is usually unknown: chosen at random
		const double side = nearSide != 0.0 ? nearSide : galaxy.seed < 0.5 ? 1.0 : -1.0;
		galaxy.majorAxis = glm::vec3(major);
		galaxy.normal = glm::vec3(glm::normalize(-std::cos(i) * direction + side * std::sin(i) * minorAxis));
	}

	double InclinationFromAxisRatio(const double axisRatio)
	{
		const double q = std::clamp(axisRatio, DISC_THICKNESS, 1.0);
		return std::acos(std::sqrt((q * q - DISC_THICKNESS * DISC_THICKNESS) / (1.0 - DISC_THICKNESS * DISC_THICKNESS))) / Universe::DEGREES;
	}

	// The colour of a galaxy's stars (K) by its type: redder for ellipticals, bluer for late
	// spirals and irregulars
	float GalaxyTemperature(const double typeCode, const SpriteShape shape)
	{
		if (shape == SpriteShape::EllipticalGalaxy)
			return typeCode <= -3.0 ? 4300.0f : 4700.0f;
		if (shape == SpriteShape::IrregularGalaxy)
			return 8000.0f;
		return (float)std::clamp(4700.0 + 300.0 * typeCode, 4700.0, 7500.0);
	}

	const char* GalaxyKindName(const SpriteShape shape, const double typeCode)
	{
		switch (shape)
		{
		case SpriteShape::EllipticalGalaxy:
			return typeCode <= -3.0 ? "Elliptical galaxy" : typeCode < 0.0 ? "Lenticular galaxy" : "Dwarf spheroidal galaxy";
		case SpriteShape::IrregularGalaxy:
			return "Irregular galaxy";
		case SpriteShape::BarredSpiralGalaxy:
			return "Barred spiral galaxy";
		default:
			return typeCode < 0.5 ? "Lenticular galaxy" : "Spiral galaxy";
		}
	}

	// Galaxies shown close up that the catalogues miss: the Cartwheel is too faint in Ks for the
	// 2MRS, and not an NGC or IC object. Its distance is from its redshift, as the 2MRS's are; its
	// size is its outer ring's, and its axis ratio and B magnitude are approximate.
	struct ExtraGalaxy
	{
		const char* name;
		const char* designation;
		const char* kind;
		double ra, dec;   // J2000 (degrees)
		double cz;        // km/s
		double radius;    // pc
		double axisRatio;
		double magnitude; // B
		float typeCode;
	};
	constexpr ExtraGalaxy EXTRA_GALAXIES[] = {
		{ "Cartwheel Galaxy", "ESO 350-40", "Ring galaxy", 9.42125, -33.71639, 9050.0, 22500.0, 0.8, 15.2, 5.0f } };

	void FinishGalaxy(Catalogue& catalogue, ExtendedObject galaxy, const NgcObject* match, const std::string& designation, const bool label,
					  std::unordered_map<const NgcObject*, bool>& named, const char* kind = nullptr)
	{
		// Each OpenNGC object names one galaxy
		if (match != nullptr && !named.emplace(match, true).second)
			match = nullptr;
		std::string known = designation;
		if (match != nullptr)
		{
			galaxy.name = match->displayName;
			known = match->designation;
		}
		char description[256];
		std::snprintf(description, sizeof(description), "%s, %s\n%.3g kpc across, %.2g times the Sun's luminosity (B)\n%s",
					  kind != nullptr ? kind : GalaxyKindName(galaxy.shape, galaxy.typeCode), FormatDistance(galaxy.distance).c_str(), 2.0 * galaxy.radius / 1000.0,
					  galaxy.luminosity, known.c_str());
		galaxy.description = description;
		galaxy.designation = known;
		if (label && !galaxy.name.empty())
		{
			const float priority = (match != nullptr && match->displayName != match->designation ? 3.0f : 0.0f) + (float)std::log10(galaxy.luminosity) - 6.0f;
			catalogue.landmarks.push_back({ galaxy.name, galaxy.description, CatalogueKind::Galaxy, galaxy.position, galaxy.radius, galaxy.luminosity, priority });
		}
		catalogue.galaxies.push_back(std::move(galaxy));
	}

	void LoadGalaxies(const std::filesystem::path& directory, const NgcIndex& ngc, Catalogue& catalogue)
	{
		std::vector<glm::dvec3> nearby; // Directions of the UNGC's galaxies
		std::unordered_map<std::string, bool> nearbyNames;
		std::unordered_map<const NgcObject*, bool> named;

		// The Local Volume, with measured distances
		if (const std::optional<Table> table = ReadTable(directory / "ungc.tsv"))
		{
			const size_t before = catalogue.galaxies.size();
			for (const auto& row : table->rows)
			{
				const double distance = table->Number(row, "Dist") * 1.0e6;
				// (Not the Milky Way itself)
				if (!IsNumber(distance) || distance < 2.0e4)
					continue;
				const glm::dvec3 direction = Universe::EquatorialDirectionToWorld(table->Number(row, "_RAJ2000"), table->Number(row, "_DEJ2000"));
				const std::string id(table->Get(row, "Name"));
				const std::string_view dwarf = table->Get(row, "Mcl");
				const double typeCode = table->Number(row, "TT");
				const NgcObject* match = ngc.Find(id);
				if (match == nullptr)
					match = ngc.Nearest(ngc.galaxies, direction, SAME_GALAXY_ANGLE);

				ExtendedObject galaxy;
				galaxy.position = direction * distance;
				galaxy.distance = (float)distance;
				galaxy.seed = Seed(id);
				galaxy.typeCode = IsNumber(typeCode) ? (float)typeCode : 9.0f;
				if (dwarf == "Sph" || dwarf == "dE" || dwarf == "dEem" || dwarf == "dS0em" || dwarf == "Tr" || galaxy.typeCode <= -3.0f)
					galaxy.shape = SpriteShape::EllipticalGalaxy;
				else if (dwarf == "Ir" || dwarf == "Im" || dwarf == "BCD" || dwarf == "HIcld" || galaxy.typeCode >= 9.0f)
					galaxy.shape = SpriteShape::IrregularGalaxy;
				else if (match != nullptr && match->hubble.find("SB") != std::string::npos)
					galaxy.shape = SpriteShape::BarredSpiralGalaxy;
				else
					galaxy.shape = SpriteShape::SpiralGalaxy;

				const double linear = table->Number(row, "A26") * 1000.0, angular = table->Number(row, "a26") * ARCMIN * distance;
				galaxy.radius = (float)(0.5 * (IsNumber(linear) ? linear : IsNumber(angular) ? angular : 1000.0));
				const double axisRatio = table->Number(row, "b/a");
				galaxy.axisRatio = IsNumber(axisRatio) ? (float)std::clamp(axisRatio, 0.1, 1.0) : 0.8f;
				double absolute = table->Number(row, "BMag");
				if (!IsNumber(absolute))
					absolute = table->Number(row, "Bmag") - 5.0 * std::log10(distance / 10.0);
				galaxy.luminosity = IsNumber(absolute) ? (float)std::pow(10.0, -0.4 * (absolute - SUN_ABSOLUTE_B)) : 1.0e7f;
				galaxy.temperature = GalaxyTemperature(galaxy.typeCode, galaxy.shape);
				double inclination = table->Number(row, "i");
				if (!IsNumber(inclination))
					inclination = InclinationFromAxisRatio(galaxy.axisRatio);
				double positionAngle = match != nullptr && IsNumber(match->positionAngle) ? match->positionAngle : 180.0 * Seed(id + "pa");
				// The Magellanic Clouds, which have no NGC entries, as measured: the LMC's disc
				// (line of nodes at 150 degrees, 35 degrees from face-on, its north-east side
				// nearer; van der Marel & Kallivayalil 2014) and the SMC's bar (at 45 degrees,
				// its south-east side, with the Wing, nearer). Their galaxy model presets
				// (Galaxy.cpp) are built in these frames.
				double nearSide = 0.0;
				if (id == "LMC" || id == "SMC")
				{
					positionAngle = id == "LMC" ? 150.0 : 45.0;
					inclination = id == "LMC" ? 35.0 : 58.0;
					nearSide = id == "LMC" ? 1.0 : -1.0;
				}
				Orient(galaxy, direction, positionAngle, inclination, nearSide);
				// (The UNGC abbreviates the Magellanic Clouds, which aren't NGC objects)
				galaxy.name = id == "LMC" ? "Large Magellanic Cloud" : id == "SMC" ? "Small Magellanic Cloud" : PrettyId(id);
				nearby.push_back(direction);
				nearbyNames[NormaliseId(id)] = true;
				const std::string designation = PrettyId(id);
				FinishGalaxy(catalogue, std::move(galaxy), match, designation, true, named);
			}
			catalogue.report.push_back("ungc.tsv: " + std::to_string(catalogue.galaxies.size() - before) + " galaxies of the Local Volume (UNGC, Karachentsev et al. 2013)");
		}
		else
		{
			catalogue.report.push_back("ungc.tsv: not found");
		}

		// Further out, at distances from their redshifts
		if (const std::optional<Table> table = ReadTable(directory / "2mrs.tsv"))
		{
			const size_t before = catalogue.galaxies.size();
			const double sameCosine = std::cos(SAME_GALAXY_ANGLE);
			for (const auto& row : table->rows)
			{
				const double distance = table->Number(row, "cz") / HUBBLE_CONSTANT * 1.0e6;
				if (!IsNumber(distance) || distance < MIN_REDSHIFT_DISTANCE)
					continue;
				const std::string id(table->Get(row, "CAT"));
				if (nearbyNames.contains(NormaliseId(id)))
					continue;
				const glm::dvec3 direction = Universe::EquatorialDirectionToWorld(table->Number(row, "_RAJ2000"), table->Number(row, "_DEJ2000"));
				bool duplicate = false;
				for (const glm::dvec3& other : nearby)
				{
					if (glm::dot(other, direction) > sameCosine)
					{
						duplicate = true;
						break;
					}
				}
				if (duplicate)
					continue;

				// The ZCAT type: the T-type, then A (unbarred), X (weakly) or B (barred)
				const std::string_view type = table->Get(row, "type");
				const double typeCode = ParseNumber(type.substr(0, type.find_first_not_of("-0123456789")));
				const bool barred = type.find('B') != std::string_view::npos;
				const NgcObject* match = ngc.Find(id);

				ExtendedObject galaxy;
				galaxy.position = direction * distance;
				galaxy.distance = (float)distance;
				galaxy.seed = Seed(std::string(table->Get(row, "ID")));
				galaxy.typeCode = IsNumber(typeCode) ? (float)typeCode : 3.0f;
				galaxy.shape = galaxy.typeCode <= -2.0f ? SpriteShape::EllipticalGalaxy
							 : galaxy.typeCode >= 9.0f ? SpriteShape::IrregularGalaxy
							 : barred ? SpriteShape::BarredSpiralGalaxy
									  : SpriteShape::SpiralGalaxy;
				const double isophote = table->Number(row, "Riso");
				galaxy.radius = (float)(KS_ISOPHOTE_TO_OPTICAL * (IsNumber(isophote) ? std::pow(10.0, isophote) : 20.0) * ARCSEC * distance);
				const double axisRatio = table->Number(row, "b/a");
				galaxy.axisRatio = IsNumber(axisRatio) ? (float)std::clamp(axisRatio, 0.1, 1.0) : 0.8f;
				const double absoluteK = table->Number(row, "Ktmag") - 5.0 * std::log10(distance / 10.0);
				const double luminosityK = std::pow(10.0, -0.4 * (absoluteK - SUN_ABSOLUTE_K));
				galaxy.luminosity = (float)(luminosityK * (galaxy.shape == SpriteShape::EllipticalGalaxy ? ELLIPTICAL_B_PER_K : SPIRAL_B_PER_K));
				galaxy.temperature = GalaxyTemperature(galaxy.typeCode, galaxy.shape);
				const double positionAngle = match != nullptr && IsNumber(match->positionAngle) ? match->positionAngle : 180.0 * galaxy.seed;
				Orient(galaxy, direction, positionAngle, InclinationFromAxisRatio(galaxy.axisRatio));
				// Only galaxies of the NGC, IC, Messier and UGC catalogues are named
				const std::string normalised = NormaliseId(id);
				const bool isNamed = normalised.rfind("NGC", 0) == 0 || normalised.rfind("IC", 0) == 0 || normalised.rfind("UGC", 0) == 0 ||
								   (normalised.size() > 1 && normalised[0] == 'M' && std::isdigit((unsigned char)normalised[1]));
				galaxy.name = isNamed ? PrettyId(id) : std::string();
				FinishGalaxy(catalogue, std::move(galaxy), match, isNamed ? PrettyId(id) : "2MASX J" + std::string(table->Get(row, "ID")), isNamed, named);
			}
			catalogue.report.push_back("2mrs.tsv: " + std::to_string(catalogue.galaxies.size() - before) + " more distant galaxies (2MRS, Huchra et al. 2012)");
		}
		else
		{
			catalogue.report.push_back("2mrs.tsv: not found");
		}

		// And those they miss, named as OpenNGC's are (so kept until the end, while `named` is)
		std::vector<NgcObject> extraNames;
		extraNames.reserve(std::size(EXTRA_GALAXIES));
		for (const ExtraGalaxy& extra : EXTRA_GALAXIES)
		{
			const glm::dvec3 direction = Universe::EquatorialDirectionToWorld(extra.ra, extra.dec);
			const double distance = extra.cz / HUBBLE_CONSTANT * 1.0e6;
			ExtendedObject galaxy;
			galaxy.position = direction * distance;
			galaxy.distance = (float)distance;
			galaxy.seed = Seed(extra.designation);
			galaxy.typeCode = extra.typeCode;
			galaxy.shape = SpriteShape::SpiralGalaxy;
			galaxy.radius = (float)extra.radius;
			galaxy.axisRatio = (float)extra.axisRatio;
			const double absolute = extra.magnitude - 5.0 * std::log10(distance / 10.0);
			galaxy.luminosity = (float)std::pow(10.0, -0.4 * (absolute - SUN_ABSOLUTE_B));
			galaxy.temperature = GalaxyTemperature(galaxy.typeCode, galaxy.shape);
			Orient(galaxy, direction, 180.0 * galaxy.seed, InclinationFromAxisRatio(galaxy.axisRatio));
			NgcObject& known = extraNames.emplace_back();
			known.displayName = extra.name;
			known.designation = extra.designation;
			FinishGalaxy(catalogue, std::move(galaxy), &known, extra.designation, true, named, extra.kind);
		}
	}
}
