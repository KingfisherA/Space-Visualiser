#include <filesystem>
#include <fstream>

#include "SV/Atmosphere/Atmosphere.hpp"
#include "SV/Atmosphere/AtmospherePrecomputer.hpp"
#include "Test.hpp"

using namespace SV::Atmosphere;

TEST(AtmosphereCacheKeys)
{
	const EarthAtmosphere earth, sameAgain;
	const MarsAtmosphere mars;
	const uint64_t key = earth.GetPrecomputer()->GetCacheKey(4);
	// The same atmosphere, precomputed the same way: the same key, each time it is asked for
	CHECK(key == sameAgain.GetPrecomputer()->GetCacheKey(4));
	CHECK(key == earth.GetPrecomputer()->GetCacheKey(4));
	// Another atmosphere, or fewer scattering orders: another key
	CHECK(key != mars.GetPrecomputer()->GetCacheKey(4));
	CHECK(key != earth.GetPrecomputer()->GetCacheKey(1));
}

// What can be checked without a graphics device: a file that isn't a whole cache file for the key
// is turned down before any texture is made
TEST(AtmosphereCacheRejectsOtherFiles)
{
	const std::filesystem::path root = std::filesystem::temp_directory_path() / "sv-tests-atmospheres";
	std::filesystem::remove_all(root);
	std::filesystem::create_directories(root);
	EarthAtmosphere earth;
	AtmospherePrecomputer& precomputer = *earth.GetPrecomputer();
	const uint64_t key = precomputer.GetCacheKey(4);

	CHECK(!precomputer.LoadTextures(root / "missing.bin", key));
	std::ofstream(root / "junk.bin", std::ios::binary) << "not a cache file";
	CHECK(!precomputer.LoadTextures(root / "junk.bin", key));
	CHECK(!precomputer.IsPrecomputed());
	std::filesystem::remove_all(root);
}
