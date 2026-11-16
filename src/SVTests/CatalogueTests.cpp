#include <cmath>
#include <cstdio>
#include <filesystem>

#include <glm/glm.hpp>

#include "SV/Universe/Catalogue.hpp"
#include "SV/Universe/Coordinates.hpp"
#include "Test.hpp"

using namespace SV;

namespace
{
	// The catalogues, loaded once (empty if they haven't been downloaded)
	const Catalogue& GetCatalogue()
	{
		static const Catalogue catalogue = LoadCatalogue(GetCatalogueDirectory());
		return catalogue;
	}

	const CatalogueLandmark* FindLandmark(const char* name)
	{
		for (const CatalogueLandmark& landmark : GetCatalogue().landmarks)
		{
			if (landmark.name == name)
				return &landmark;
		}
		return nullptr;
	}

	// Declination (degrees) of a direction in world axes
	double Declination(const glm::dvec3& world)
	{
		// World to ecliptic (EclipticToWorld's inverse), then to equatorial
		const glm::dvec3 ecliptic(world.x, -world.z, world.y);
		const double e = Universe::OBLIQUITY;
		const double z = std::sin(e) * ecliptic.y + std::cos(e) * ecliptic.z;
		return glm::degrees(std::asin(z / glm::length(ecliptic)));
	}
}

TEST(BarnardsStarMoves)
{
	const CatalogueLandmark* star = FindLandmark("Barnard's Star");
	if (star == nullptr)
	{
		std::printf("    (skipped: no catalogues in %s)\n", GetCatalogueDirectory().string().c_str());
		return;
	}
	// The fastest moving star on the sky: 10.4" a year, almost due north (it is approaching, so
	// its proper motion is growing), so 2.9 degrees in a thousand years
	const glm::dvec3 later = star->basePosition + glm::dvec3(star->velocity) * 1000.0;
	const double moved = glm::degrees(std::acos(glm::dot(glm::normalize(later), glm::normalize(star->basePosition))));
	CHECK_NEAR(moved, 2.9, 0.15);
	CHECK(Declination(later) > Declination(star->basePosition) + 2.5);
	// And nearer: it passes 1.15 pc from the Sun in about 9,800 years (from 1.83 pc now)
	CHECK(glm::length(later) < glm::length(star->basePosition));
}

TEST(ConstellationsFollowTheirStars)
{
	if (GetCatalogue().constellations.empty())
	{
		std::printf("    (skipped: no catalogues)\n");
		return;
	}
	// Most of the figures' points are matched to a naked-eye star (and so move)
	size_t points = 0, moving = 0;
	for (const Constellation& constellation : GetCatalogue().constellations)
	{
		CHECK(constellation.motions.size() == constellation.figures.size());
		for (const std::vector<glm::dvec3>& motions : constellation.motions)
		{
			for (const glm::dvec3& motion : motions)
			{
				points++;
				moving += glm::length(motion) > 0.0 ? 1 : 0;
			}
		}
	}
	CHECK(points > 0);
	CHECK(moving > points * 9 / 10);
}
