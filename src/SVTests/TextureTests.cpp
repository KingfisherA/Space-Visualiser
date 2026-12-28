#include <filesystem>
#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <stdexcept>
#include <vector>

#include "Dahlia/Graphics/CompressedImage.h"
#include "Dahlia/Platform/GPUContext.h"
#include "Dahlia/Platform/PipelineCacheFile.h"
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

	// A BC7 block of one colour (mode 6: 7 bit endpoints, with a shared lowest bit, and every index 0)
	std::array<unsigned char, 16> SolidBlock(const std::array<unsigned char, 4>& colour)
	{
		std::array<unsigned char, 16> block{};
		int bit = 0;
		auto Put = [&](const unsigned int value, const int bits)
		{
			for (int i = 0; i < bits; i++, bit++)
				block[bit / 8] |= (unsigned char)((value >> i & 1) << (bit % 8));
		};
		Put(1 << 6, 7);
		for (const unsigned char channel : colour)
		{
			Put(channel >> 1, 7);
			Put(channel >> 1, 7);
		}
		Put(colour[0] & 1, 1);
		Put(colour[0] & 1, 1);
		return block;
	}

	// A DDS file of BC7 blocks, each level of one colour: (10, 20, 30, 254) times its number, from 1
	// (all even, as mode 6's lowest bit is shared)
	std::vector<unsigned char> MakeDds(const uint32_t width, const uint32_t height, const uint32_t levels)
	{
		std::vector<unsigned char> file(148);
		auto Put = [&file](const size_t offset, const uint32_t value)
		{
			for (int i = 0; i < 4; i++)
				file[offset + i] = (unsigned char)(value >> (8 * i));
		};
		std::memcpy(file.data(), "DDS ", 4);
		std::memcpy(file.data() + 84, "DX10", 4);
		Put(4, 124);
		Put(12, height);
		Put(16, width);
		Put(28, levels);
		Put(128, 98); // DXGI_FORMAT_BC7_UNORM
		Put(132, 3);  // 2D
		Put(140, 1);  // Array size
		for (uint32_t level = 0; level < levels; level++)
		{
			const auto n = (unsigned char)(level + 1);
			const auto block = SolidBlock({ (unsigned char)(10 * n), (unsigned char)(20 * n), (unsigned char)(30 * n), 254 });
			const size_t blocks = (size_t)((std::max(width >> level, 1u) + 3) / 4) * ((std::max(height >> level, 1u) + 3) / 4);
			for (size_t i = 0; i < blocks; i++)
				file.insert(file.end(), block.begin(), block.end());
		}
		return file;
	}

	void Save(const std::filesystem::path& path, const std::vector<unsigned char>& bytes)
	{
		std::filesystem::create_directories(path.parent_path());
		std::ofstream(path, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()), (std::streamsize)bytes.size());
	}

	bool Loads(const std::filesystem::path& path)
	{
		try
		{
			(void)DH::LoadCompressedImage(path);
			return true;
		}
		catch (const std::runtime_error&)
		{
			return false;
		}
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

TEST(TexturePathPrefersCompressed)
{
	const std::filesystem::path root = std::filesystem::temp_directory_path() / "sv-tests-compressed-paths";
	std::filesystem::remove_all(root);
	Touch(root / "Mars" / "Mars 1536x768.jpg");
	Touch(root / "Mars" / "Mars 4096x2048.jpg");
	Touch(root / "Mars" / "Mars 4096x2048.dds");
	CHECK(ResolveTexturePath(root, "Mars/Mars 1536x768.jpg") == root / "Mars/Mars 4096x2048.dds");
	CHECK(ResolveTexturePath(root, "Mars/Mars 1536x768.jpg", false) == root / "Mars/Mars 4096x2048.jpg");
	// A byte per pixel: 8192x4096 fits, 16384x8192 doesn't
	Touch(root / "Mars" / "Mars 8192x4096.dds");
	Touch(root / "Mars" / "Mars 16384x8192.dds");
	Touch(root / "Mars" / "Mars Normal 8192x4096.dds"); // Another map
	CHECK(ResolveTexturePath(root, "Mars/Mars 1536x768.jpg") == root / "Mars/Mars 8192x4096.dds");
	// A smaller DDS file is not chosen over a larger image, whichever comes first
	Touch(root / "Io" / "Io 1024x512.dds");
	Touch(root / "Io" / "Io 2048x1024.png");
	CHECK(ResolveTexturePath(root, "Io/Io 1024x512.png") == root / "Io/Io 2048x1024.png");

	// Only the DDS file (as packaged), with the size in the folder's name, and without a size
	Touch(root / "Earth" / "8192x4096" / "Earth.dds");
	CHECK(ResolveTexturePath(root, "Earth/1536x768/Earth.jpg") == root / "Earth/8192x4096/Earth.dds");
	Touch(root / "Rings.dds");
	CHECK(ResolveTexturePath(root, "Rings.png") == root / "Rings.dds");
	CHECK(ResolveTexturePath(root, "Rings.png", false) == root / "Rings.png");
	std::filesystem::remove_all(root);
}

TEST(CompressedImagesDecode)
{
	const std::filesystem::path root = std::filesystem::temp_directory_path() / "sv-tests-compressed";
	std::filesystem::remove_all(root);
	Save(root / "image.dds", MakeDds(16, 8, 5));
	const DH::MipmappedImage image = DH::LoadCompressedImage(root / "image.dds");
	CHECK(image.format == DH::Format::BC7);
	CHECK(image.dimensions == DH::Dimension2D(16, 8));
	CHECK(image.levelCount == 5);
	CHECK(image.GetLevels().size() == 5);
	CHECK(image.GetLevels()[0].size() == 8 * 16 && image.GetLevels()[4].size() == 16);

	// From the second level: 8x4, 4x2, 2x1 and 1x1, each its own colour throughout
	const DH::MipmappedImage decoded = DH::DecodeToRGBA8(image, 1);
	CHECK(decoded.format == DH::Format::RGBA8);
	CHECK(decoded.dimensions == DH::Dimension2D(8, 4));
	CHECK(decoded.levelCount == 4);
	CHECK(decoded.data.size() == (32 + 8 + 2 + 1) * 4);
	bool right = true;
	for (uint32_t level = 0; level < decoded.levelCount; level++)
	{
		const std::span<const unsigned char> pixels = decoded.GetLevels()[level];
		for (size_t i = 0; i < pixels.size(); i += 4)
			right = right && pixels[i] == 10 * (level + 2) && pixels[i + 1] == 20 * (level + 2) && pixels[i + 2] == 30 * (level + 2) &&
					pixels[i + 3] == 254;
	}
	CHECK(right);

	// Files that are cut short, or not of the right kind
	std::vector<unsigned char> file = MakeDds(16, 8, 5);
	file.pop_back();
	Save(root / "short.dds", file);
	CHECK(!Loads(root / "short.dds"));
	file.resize(100);
	Save(root / "header.dds", file);
	CHECK(!Loads(root / "header.dds"));
	file = MakeDds(16, 8, 5);
	file[128] = 71; // BC1
	Save(root / "bc1.dds", file);
	CHECK(!Loads(root / "bc1.dds"));
	Save(root / "levels.dds", MakeDds(16, 8, 6)); // More than a full chain
	CHECK(!Loads(root / "levels.dds"));
	Save(root / "odd.dds", MakeDds(18, 8, 1));
	CHECK(!Loads(root / "odd.dds"));
	CHECK(!Loads(root / "missing.dds"));
	std::filesystem::remove_all(root);
}

TEST(DecodedLevelFitsTheBudget)
{
	DH::MipmappedImage image;
	image.format = DH::Format::BC7;
	image.dimensions = { 8192, 4096 };
	image.levelCount = 14;
	CHECK(GetFirstDecodedLevel(image) == 1); // 4096x2048
	image.dimensions = { 4096, 2048 };
	CHECK(GetFirstDecodedLevel(image) == 0);
	image.dimensions = { 8192, 4096 };
	image.levelCount = 1; // No smaller level to use
	CHECK(GetFirstDecodedLevel(image) == 0);
}

TEST(PipelineCacheFilesAreChecked)
{
	const std::filesystem::path root = std::filesystem::temp_directory_path() / "sv-tests-pipelines";
	std::filesystem::remove_all(root);
	const std::filesystem::path file = root / "cache.dhcache";
	const std::vector<uint8_t> payload = { 1, 2, 3, 4, 5, 6, 7, 8, 9 };
	CHECK(!DH::PipelineCacheFile::Read(file, "device").has_value());
	CHECK(DH::PipelineCacheFile::Write(file, "device", payload));
	CHECK(DH::PipelineCacheFile::Read(file, "device") == payload);
	CHECK(!DH::PipelineCacheFile::Read(file, "another device").has_value());
	CHECK(!std::filesystem::exists(root / "cache.dhcache.part"));

	// A flipped bit in the payload, then a file cut short, then one with more at its end
	std::vector<unsigned char> bytes((size_t)std::filesystem::file_size(file));
	std::ifstream(file, std::ios::binary).read(reinterpret_cast<char*>(bytes.data()), (std::streamsize)bytes.size());
	std::vector<unsigned char> damaged = bytes;
	damaged.back() ^= 1;
	Save(file, damaged);
	CHECK(!DH::PipelineCacheFile::Read(file, "device").has_value());
	damaged = bytes;
	damaged.pop_back();
	Save(file, damaged);
	CHECK(!DH::PipelineCacheFile::Read(file, "device").has_value());
	damaged = bytes;
	damaged.push_back(0);
	Save(file, damaged);
	CHECK(!DH::PipelineCacheFile::Read(file, "device").has_value());
	std::filesystem::remove_all(root);
}

TEST(ClearingThePipelineCacheKeepsOtherFiles)
{
	const std::filesystem::path root = std::filesystem::temp_directory_path() / "sv-tests-clear";
	std::filesystem::remove_all(root);
	Touch(root / "Vulkan.dhcache");
	Touch(root / "Metal.metalarchive");
	Touch(root / "notes.txt");
	DH::GPUContext::SetPipelineCacheDirectory(root);
	CHECK(DH::GPUContext::ClearPipelineCache());
	CHECK(!std::filesystem::exists(root / "Vulkan.dhcache"));
	CHECK(!std::filesystem::exists(root / "Metal.metalarchive"));
	CHECK(std::filesystem::exists(root / "notes.txt"));
	CHECK(DH::GPUContext::GetPipelineCacheDirectory().empty()); // So nothing is saved on exit
	std::filesystem::remove_all(root);
}
