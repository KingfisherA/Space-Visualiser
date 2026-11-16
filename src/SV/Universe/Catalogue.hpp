#pragma once
#include <cstdint>
#include <filesystem>
#include <string>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

namespace SV
{
	// World units (Earth radii) per parsec (as Universe::AU_IN_UNITS, in SolarSystem.hpp, per AU)
	constexpr double PARSEC_IN_UNITS = 206264.806247 * 149597870.7 / 6371.0;

	// Sagittarius A*, the black hole at the centre of the Milky Way: its position (Reid & Brunthaler
	// 2004), distance and mass (GRAVITY Collaboration 2022)
	constexpr double SGR_A_RIGHT_ASCENSION = 266.416837; // Degrees (J2000)
	constexpr double SGR_A_DECLINATION = -29.007811;
	constexpr double SGR_A_DISTANCE = 8277.0; // Parsecs
	constexpr double SGR_A_MASS = 4.297e6;    // Solar masses

	// What a catalogue object is
	enum class CatalogueKind : uint8_t
	{
		Star,
		Pulsar,
		MillisecondPulsar,
		Magnetar,
		NeutronStar,   // Isolated (seen by its heat), not pulsing in radio
		XrayBinary,    // A neutron star feeding on a companion star
		BlackHole,     // Sagittarius A*, or a stellar black hole feeding on a companion star
		PlanetaryNebula,
		HIIRegion,
		SupernovaRemnant,
		Galaxy,
		OpenCluster,
		GlobularCluster,
		PlanetarySystem, // A star with known exoplanets
		Count
	};

	[[nodiscard]] const char* GetCatalogueKindName(CatalogueKind kind);

	// Catalogue positions are in parsecs from the Sun, along the world's axes (the ecliptic, see
	// Universe::EclipticToWorld)

	// A star of the HYG database
	struct CatalogueStar
	{
		glm::dvec3 position{ 0.0 };
		float luminosity = 1.0f;     // In the V band, in solar luminosities
		float temperature = 5772.0f; // Of its surface (K), from its colour
		glm::vec3 velocity{ 0.0f };  // Relative to the Sun (pc per Julian year, world axes; 0 if unknown)
	};

	// Julian years since J2000.0 of a time in days since it: stars move by velocity * years
	[[nodiscard]] inline double YearsSinceJ2000(const double days) { return days / 365.25; }

	// A pulsar, neutron star or black hole (as a point)
	struct CompactSource
	{
		glm::dvec3 position{ 0.0 };
		CatalogueKind kind = CatalogueKind::Pulsar;
		float period = 0.0f; // Spin period (s, 0 if unknown)
		std::string name;
		std::string description;
		// Pulsars: in a supernova remnant, at a distance measured other than by its dispersion
		// (which its remnant is moved to)
		bool inRemnant = false;
		bool measuredDistance = false;
		// The stars known to orbit it (1 in a binary, 2 in a triple), and whether its companion is
		// a massive star (in a high-mass X-ray binary) rather than a small one or a white dwarf
		uint8_t companions = 0;
		bool massiveCompanion = false;
		float mass = 0.0f; // Solar masses (0 if unknown)
	};

	// The shapes of nebulae and galaxies drawn
	enum class SpriteShape : uint8_t
	{
		SpiralGalaxy,
		BarredSpiralGalaxy,
		EllipticalGalaxy, // Also lenticulars and dwarf spheroidals
		IrregularGalaxy,
		PlanetaryNebula,
		HIIRegion,
		ShellRemnant,     // A supernova remnant's expanding shell
		FilledRemnant,    // A pulsar wind nebula, such as the Crab
	};

	// A nebula or galaxy: drawn as a sprite (an ellipse, or for disc galaxies a disc in 3D)
	struct ExtendedObject
	{
		glm::dvec3 position{ 0.0 };
		CatalogueKind kind = CatalogueKind::Galaxy;
		SpriteShape shape = SpriteShape::SpiralGalaxy;
		float radius = 1.0f;     // Parsecs
		float axisRatio = 1.0f;  // Minor to major axis
		// The major axis and, for discs, the normal to the disc (world axes, unit)
		glm::vec3 majorAxis{ 1.0f, 0.0f, 0.0f };
		glm::vec3 normal{ 0.0f, 1.0f, 0.0f };
		float luminosity = 1.0f; // Solar luminosities (galaxies: B band)
		float temperature = 6000.0f; // Colour of its stars (galaxies)
		float typeCode = 0.0f;   // Galaxies: the de Vaucouleurs T-type
		float seed = 0.0f;       // [0, 1): varies its pattern
		std::string name;        // Empty for none (unnamed galaxies of the 2MRS)
		std::string description;
		std::string designation; // In its catalogues, such as "M31 / NGC 224"
		float distance = 0.0f;   // From the Sun (pc), for its description
	};

	// A labelled object that can be travelled to: a named star, nebula, galaxy or compact source
	struct CatalogueLandmark
	{
		std::string name;
		std::string description;
		CatalogueKind kind = CatalogueKind::Star;
		glm::dvec3 position{ 0.0 };
		float radius = 0.0f;      // Parsecs (0 for points)
		float luminosity = 0.0f;  // Solar luminosities (stars and nebulae: V band, galaxies: B band)
		// Which landmarks are labelled first where they would overlap (higher first)
		float priority = 0.0f;
		float temperature = 0.0f; // Stars' surfaces (K; 0 if unknown)
		// Stars' (and planetary systems' hosts') motion relative to the Sun (pc per Julian year);
		// `position` is where it is at the time last set, basePosition at J2000.0
		glm::vec3 velocity{ 0.0f };
		glm::dvec3 basePosition{ 0.0 };
	};

	// A star cluster: an open cluster (Hunt & Reffert 2023) or a globular cluster (Harris 2010)
	struct StarCluster
	{
		glm::dvec3 position{ 0.0 };
		bool globular = false;
		float radius = 1.0f;      // Half-light radius (pc)
		float coreRadius = 0.0f;  // Globulars' King core radius (pc)
		float tidalRadius = 0.0f; // Out to where its stars are bound (pc)
		float luminosity = 1.0f;  // V band, in solar luminosities (after the dust in front of it)
		float temperature = 6000.0f; // The colour of its light (K)
		float seed = 0.0f;        // [0, 1): varies its stars
		// Open clusters near enough that their bright stars are the catalogue's own (drawn only as
		// those stars)
		bool resolvedByStars = false;
	};

	// A constellation: its stick figure (lines between its stars' directions, world axes) and where
	// its name goes
	struct Constellation
	{
		std::string abbreviation; // "Ori"
		std::string name;         // "Orion"
		glm::dvec3 labelDirection{ 0.0 };
		std::vector<std::vector<glm::dvec3>> figures;
		// How each figure's points move across the sky (the change in their unit directions per
		// Julian year, from their stars' proper motions; 0 where no catalogue star is matched)
		std::vector<std::vector<glm::dvec3>> motions;
	};

	// A planet of another star (NASA Exoplanet Archive). Values it doesn't measure are assumed, and
	// flagged.
	struct Exoplanet
	{
		std::string name;
		double semiMajorAxis = 0.0;  // AU
		double eccentricity = 0.0;
		double period = 0.0;         // Days
		double inclination = 90.0;   // Degrees, of its orbit to the sky (90 seen edge on, as transiting planets are)
		double argumentOfPeriastron = 0.0; // Degrees
		double transitTime = 0.0;    // A transit's middle (days since J2000.0), if it transits
		bool transits = false;
		float radius = 1.0f;         // Earth radii
		float mass = 0.0f;           // Earth masses (0 if unknown)
		float temperature = 0.0f;    // Equilibrium (K)
		int discoveryYear = 0;
		std::string discoveryMethod;
		bool assumedRadius = false, assumedEccentricity = false, assumedInclination = false, assumedTemperature = false,
			 assumedOrbit = false;
	};

	// A star with known planets
	struct PlanetarySystemEntry
	{
		std::string host;
		glm::dvec3 position{ 0.0 }; // pc (the catalogue star's, if it is one of them), at J2000.0
		glm::vec3 velocity{ 0.0f }; // pc per Julian year (the catalogue star's)
		float starRadius = 1.0f;    // Solar radii
		float starTemperature = 5772.0f;
		float starMass = 1.0f;      // Solar masses
		float starLuminosity = 1.0f; // Bolometric, solar
		std::vector<Exoplanet> planets;
	};

	// Which population of the solar system a small body belongs to
	enum class SmallBodyKind : uint8_t
	{
		MainBelt,       // The asteroid belt (and the Mars-crossers at its inner edge)
		NearEarth,      // Apollos, Atens, Amors and Atiras
		Trojan,         // Jupiter's Trojans, in its L4 and L5 points
		Centaur,        // Between Jupiter and Neptune
		TransNeptunian, // The Kuiper belt and beyond
		Other,          // Hildas, Hungarias and the rest
		Count
	};

	// An asteroid or trans-Neptunian object of the JPL Small-Body Database: its heliocentric
	// osculating elements (ecliptic J2000)
	struct SmallBody
	{
		std::string name;           // Such as "3 Juno (A804 RA)"
		double semiMajorAxis = 0.0; // AU
		double eccentricity = 0.0;
		double inclination = 0.0;   // Degrees
		double ascendingNode = 0.0;
		double argumentOfPeriapsis = 0.0;
		double meanAnomaly = 0.0;   // At the epoch
		double epoch = 0.0;         // Days since J2000.0 (TDB)
		float absoluteMagnitude = 15.0f; // H
		SmallBodyKind kind = SmallBodyKind::Other;
	};

	// Everything parsed from the catalogue files (see Tools/Catalogues/download_catalogues.py)
	struct Catalogue
	{
		std::vector<CatalogueStar> stars;
		std::vector<CompactSource> compactSources;
		std::vector<ExtendedObject> nebulae;
		std::vector<ExtendedObject> galaxies;
		std::vector<CatalogueLandmark> landmarks;
		// The asteroids and trans-Neptunian objects, brightest first (not the dwarf planets the
		// solar system draws itself)
		std::vector<SmallBody> smallBodies;
		std::vector<StarCluster> clusters;
		std::vector<Constellation> constellations;
		std::vector<PlanetarySystemEntry> planetarySystems;
		// The stars by their Hipparcos and Henry Draper numbers (indices into stars), for matching
		// other catalogues' stars to them
		std::unordered_map<long, size_t> starsByHip;
		std::unordered_map<long, size_t> starsByHd;
		// What was loaded (or couldn't be), one line per file
		std::vector<std::string> report;
	};

	// Directory the catalogue files are in (SV_DEFAULT_CATALOGUE_DIR unless overridden)
	void SetCatalogueDirectory(const std::filesystem::path& directory);
	[[nodiscard]] const std::filesystem::path& GetCatalogueDirectory();

	// Parses every catalogue file in the directory (missing files are skipped and reported). Slow
	// (about a second): run it on a worker thread.
	[[nodiscard]] Catalogue LoadCatalogue(const std::filesystem::path& directory);

	// The rotation from the Milky Way model's axes (Galaxy.hpp: the centre at the origin, the disc
	// in the XZ plane, the north galactic pole along +y and the Sun towards +x) to world axes
	[[nodiscard]] glm::dmat3 GetGalacticModelToWorld();
	// Where Sagittarius A* is (pc from the Sun, world axes)
	[[nodiscard]] glm::dvec3 GetGalacticCentre();
}
