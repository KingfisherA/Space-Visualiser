#include "Catalogue.hpp"

#include <chrono>
#include <string>

#include "SV/Universe/CatalogueLoading.hpp"

namespace SV
{
	using namespace CatalogueLoading;

	namespace
	{
		std::filesystem::path& CatalogueDirectory()
		{
			static std::filesystem::path directory = SV_DEFAULT_CATALOGUE_DIR;
			return directory;
		}
	}


	const char* GetCatalogueKindName(const CatalogueKind kind)
	{
		switch (kind)
		{
		case CatalogueKind::Star: return "Star";
		case CatalogueKind::Pulsar: return "Pulsar";
		case CatalogueKind::MillisecondPulsar: return "Millisecond pulsar";
		case CatalogueKind::Magnetar: return "Magnetar";
		case CatalogueKind::NeutronStar: return "Isolated neutron star";
		case CatalogueKind::XrayBinary: return "X-ray binary";
		case CatalogueKind::BlackHole: return "Black hole";
		case CatalogueKind::PlanetaryNebula: return "Planetary nebula";
		case CatalogueKind::HIIRegion: return "H II region (star-forming nebula)";
		case CatalogueKind::SupernovaRemnant: return "Supernova remnant";
		case CatalogueKind::Galaxy: return "Galaxy";
		case CatalogueKind::OpenCluster: return "Open cluster";
		case CatalogueKind::GlobularCluster: return "Globular cluster";
		case CatalogueKind::PlanetarySystem: return "Planetary system";
		default: return "";
		}
	}

	void SetCatalogueDirectory(const std::filesystem::path& directory)
	{
		CatalogueDirectory() = directory;
	}

	const std::filesystem::path& GetCatalogueDirectory()
	{
		return CatalogueDirectory();
	}

	glm::dvec3 GetGalacticCentre()
	{
		return Universe::EquatorialDirectionToWorld(SGR_A_RIGHT_ASCENSION, SGR_A_DECLINATION) * SGR_A_DISTANCE;
	}

	glm::dmat3 GetGalacticModelToWorld()
	{
		// +x from the centre to the Sun, +y to the north galactic pole (square to it); then turned
		// about z so the Sun is SUN_HEIGHT above the mid-plane
		const glm::dvec3 toSun = -glm::normalize(GetGalacticCentre());
		const glm::dvec3 pole = GalacticDirectionToWorld({ 0.0, 0.0, 1.0 });
		glm::dvec3 x = toSun;
		glm::dvec3 y = glm::normalize(pole - glm::dot(pole, x) * x);
		const glm::dvec3 z = glm::cross(x, y);
		const double tilt = std::asin(SUN_HEIGHT / SGR_A_DISTANCE);
		const glm::dvec3 tiltedX = std::cos(tilt) * x - std::sin(tilt) * y;
		y = std::sin(tilt) * x + std::cos(tilt) * y;
		x = tiltedX;
		return glm::dmat3(x, y, z);
	}


	Catalogue LoadCatalogue(const std::filesystem::path& directory)
	{
		const auto start = std::chrono::steady_clock::now();
		Catalogue catalogue;
		if (!std::filesystem::is_directory(directory))
		{
			catalogue.report.push_back("No catalogues in \"" + directory.string() + "\": run Tools/Catalogues/download_catalogues.py");
			return catalogue;
		}
		const NgcIndex ngc = LoadOpenNgc(directory / "NGC.csv", catalogue.report);
		LoadStars(directory / "hygdata_v41.csv", catalogue);
		LoadPulsars(directory / "psrcat.db", catalogue);
		LoadXrayBinaries(directory, catalogue);
		LoadNebulae(directory, ngc, catalogue);
		LoadGalaxies(directory, ngc, catalogue);
		LoadSmallBodies(directory / "smallbodies.csv", catalogue);
		LoadStarClusters(directory, ngc, catalogue);
		LoadConstellations(directory / "constellations.tsv", catalogue);
		LoadExoplanets(directory / "exoplanets.csv", catalogue);

		// The Milky Way itself (seen from afar as a galaxy among the others): a barred spiral, 30 kpc
		// across, in the plane of the galaxy model around Sagittarius A*
		{
			const glm::dmat3 model = GetGalacticModelToWorld();
			ExtendedObject milkyWay;
			milkyWay.position = GetGalacticCentre();
			milkyWay.kind = CatalogueKind::Galaxy;
			milkyWay.shape = SpriteShape::BarredSpiralGalaxy;
			milkyWay.radius = 15000.0f;
			milkyWay.majorAxis = glm::vec3(model[0]);
			milkyWay.normal = glm::vec3(model[1]);
			milkyWay.luminosity = static_cast<float>(MILKY_WAY_LUMINOSITY);
			milkyWay.temperature = GalaxyTemperature(4.0, milkyWay.shape);
			milkyWay.typeCode = 4.0f;
			milkyWay.seed = 0.3f;
			milkyWay.name = "Milky Way";
			milkyWay.designation = "Milky Way";
			milkyWay.distance = (float)SGR_A_DISTANCE;
			milkyWay.description = "Our galaxy: a barred spiral 30 kpc across, of a few hundred billion stars\nThe Sun is " + FormatDistance(SGR_A_DISTANCE) + " from its centre";
			catalogue.landmarks.push_back({ milkyWay.name, milkyWay.description, CatalogueKind::Galaxy, milkyWay.position, milkyWay.radius,
											milkyWay.luminosity, 3.0f + (float)std::log10(MILKY_WAY_LUMINOSITY) - 6.0f });
			catalogue.galaxies.push_back(std::move(milkyWay));
		}

		// Sagittarius A*
		CompactSource sgrA;
		sgrA.position = GetGalacticCentre();
		sgrA.kind = CatalogueKind::BlackHole;
		sgrA.name = "Sagittarius A*";
		sgrA.description = "Supermassive black hole at the centre of the Milky Way, " + FormatDistance(SGR_A_DISTANCE) + "\n4.3 million solar masses";
		catalogue.landmarks.push_back({ sgrA.name, sgrA.description, CatalogueKind::BlackHole, sgrA.position, 0.0f, 0.0f, 20.0f });
		catalogue.compactSources.push_back(std::move(sgrA));

		// Where each landmark is at J2000.0 (the stars among them move from there)
		for (CatalogueLandmark& landmark : catalogue.landmarks)
			landmark.basePosition = landmark.position;
		MatchConstellationStars(catalogue);

		const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
		catalogue.report.push_back("Parsed in " + std::to_string(seconds).substr(0, 4) + " s");
		return catalogue;
	}
}
