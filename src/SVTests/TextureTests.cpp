#include <filesystem>
#include <fstream>

#include "SV/Graphics/AsyncTexture.hpp"
#include "Test.hpp"

using namespace SV;

namespace
{
	void Touch(const std::filesystem::path& path)
	{
		std::filesystem::create_directories(path.parent_path());
		std::ofstream(path) << "x";
	}
}

TEST(TexturePathPicksTheLargestThatFits)
{
	const std::filesystem::path root = std::filesystem::temp_directory_path() / "sv-tests-textures";
	std::filesystem::remove_all(root);
	Touch(root / "Mars" / "Mars 1536x768.jpg");
	Touch(root / "Mars" / "Mars 4096x2048.jpg");
	Touch(root / "Mars" / "Mars 8192x4096.jpg");        // Over the budget
	Touch(root / "Mars" / "Mars Clouds 4096x2048.jpg"); // Another map
	CHECK(ResolveTexturePath(root, "Mars/Mars 1536x768.jpg") == root / "Mars" / "Mars 4096x2048.jpg");

	// The size in a folder's name, only where the file is there too
	Touch(root / "Earth" / "1536x768" / "Earth.jpg");
	Touch(root / "Earth" / "1536x768" / "Earth Night.jpg");
	Touch(root / "Earth" / "4096x2048" / "Earth.jpg");
	CHECK(ResolveTexturePath(root, "Earth/1536x768/Earth.jpg") == root / "Earth" / "4096x2048" / "Earth.jpg");
	CHECK(ResolveTexturePath(root, "Earth/1536x768/Earth Night.jpg") == root / "Earth/1536x768/Earth Night.jpg");

	// Missing, or without a size: as named
	CHECK(ResolveTexturePath(root, "Venus/Venus 1536x768.jpg") == root / "Venus/Venus 1536x768.jpg");
	CHECK(ResolveTexturePath(root, "Rings.png") == root / "Rings.png");
	std::filesystem::remove_all(root);
}
