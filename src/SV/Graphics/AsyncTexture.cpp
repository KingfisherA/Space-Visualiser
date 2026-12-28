#include "AsyncTexture.hpp"

#include <chrono>
#include <exception>
#include <iostream>
#include <regex>
#include <stdexcept>

#include "Dahlia/Platform/GPUContext.h"
#include "SV/Application/DebugHooks.hpp"

namespace SV
{
	static std::filesystem::path& TextureDirectory()
	{
		static std::filesystem::path directory = SV_DEFAULT_DATA_DIR;
		return directory;
	}

	void SetTextureDirectory(const std::filesystem::path& directory)
	{
		TextureDirectory() = directory;
	}

	const std::filesystem::path& GetTextureDirectory()
	{
		return TextureDirectory();
	}

	std::filesystem::path ResolveTexturePath(const std::filesystem::path& directory, const std::string& relativePath,
											 const bool compressed)
	{
		std::error_code error;
		std::filesystem::path best = directory / relativePath;
		// Takes a version of the image, or the DDS file in its place, if it is the largest yet that fits
		size_t bestPixels = 0;
		auto Consider = [&](const std::filesystem::path& candidate, const size_t pixels)
		{
			const std::filesystem::path dds = std::filesystem::path(candidate).replace_extension(".dds");
			if (compressed && pixels <= MAX_TEXTURE_BYTES && pixels >= bestPixels && std::filesystem::is_regular_file(dds, error))
			{
				best = dds;
				bestPixels = pixels;
			}
			else if (candidate.extension() != ".dds" && pixels * 4 <= MAX_TEXTURE_BYTES && pixels > bestPixels &&
					 std::filesystem::is_regular_file(candidate, error))
			{
				best = candidate;
				bestPixels = pixels;
			}
		};

		// The size in the path (its last "<width>x<height>"), and the parts either side of it
		static const std::regex SIZE(R"((\d+)x(\d+))");
		std::smatch match, last;
		for (auto it = relativePath.cbegin(); std::regex_search(it, relativePath.cend(), match, SIZE); it = match.suffix().first)
			last = match;
		if (last.empty())
		{
			Consider(best, 1);
			return best;
		}
		const size_t start = (size_t)(last[0].first - relativePath.cbegin());
		const std::string prefix = relativePath.substr(0, start);
		const std::string suffix = relativePath.substr(start + last.length(0));

		// The file or folder named with the size, and what follows it
		const size_t slash = prefix.find_last_of('/');
		const std::filesystem::path parent = directory / (slash == std::string::npos ? "" : prefix.substr(0, slash));
		const std::string before = slash == std::string::npos ? prefix : prefix.substr(slash + 1);
		const size_t next = suffix.find('/');
		const std::string after = suffix.substr(0, next);
		const std::string rest = next == std::string::npos ? "" : suffix.substr(next + 1);
		// (A DDS file in place of one named with the size has another extension)
		const std::string afterDds = std::filesystem::path("x" + after).replace_extension(".dds").string().substr(1);

		for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(parent, error))
		{
			const std::string name = entry.path().filename().string();
			for (const std::string& ending : { after, afterDds })
			{
				if ((!rest.empty() && ending != after) || name.size() <= before.size() + ending.size() || !name.starts_with(before) ||
					!name.ends_with(ending))
					continue;
				std::smatch size;
				const std::string middle = name.substr(before.size(), name.size() - before.size() - ending.size());
				if (std::regex_match(middle, size, SIZE))
				{
					Consider(rest.empty() ? entry.path() : entry.path() / rest, std::stoul(size[1].str()) * std::stoul(size[2].str()));
					break;
				}
			}
		}
		return best;
	}

	uint32_t GetFirstDecodedLevel(const DH::MipmappedImage& image)
	{
		uint32_t level = 0;
		for (; level + 1 < image.levelCount; level++)
		{
			const DH::Dimension2D size = image.GetLevelDimensions(level);
			if (size.x * size.y * 4 <= MAX_TEXTURE_BYTES)
				break;
		}
		return level;
	}

	namespace
	{
		bool HasCompressedTextures()
		{
			return DH::GPUContext::Exists() && DH::GPUContext::Get()->GetLimits().supportsBC7 && !GetDebugHooks().noBC7;
		}
	}

	AsyncTexture::AsyncTexture(const std::string& relativePath) :
		path(ResolveTexturePath(GetTextureDirectory(), relativePath))
	{
		if (path.extension() == ".dds")
		{
			pendingLevels = std::async(std::launch::async, [file = path, compressed = HasCompressedTextures()]()
				{
					DH::MipmappedImage image = DH::LoadCompressedImage(file);
					return compressed ? std::move(image) : DH::DecodeToRGBA8(image, GetFirstDecodedLevel(image));
				});
			return;
		}
		// Always decode to RGBA8: 3 channel formats are OpenGL only
		pendingImage = std::async(std::launch::async, [file = path.string()]() { return umake<DH::TextureLoader>(file, 4); });
	}

	AsyncTexture::AsyncTexture(const std::string& relativePath, ImageConverter convert, const DH::Format format) :
		path(ResolveTexturePath(GetTextureDirectory(), relativePath, false)), generatedFormat(format)
	{
		pendingConversion = std::async(std::launch::async, [file = path.string(), convert = std::move(convert)]()
			{
				const DH::TextureLoader image(file, 4);
				if (image.GetData() == nullptr)
					throw std::runtime_error("the image could not be decoded");
				return ConvertedImage{ image.GetDimensions(), convert(image) };
			});
	}

	AsyncTexture::AsyncTexture(const DH::Dimension2D& dimensions, std::vector<unsigned char> data, const DH::Format format) :
		generatedDimensions(dimensions), generatedData(std::move(data)), generatedFormat(format)
	{
	}

	bool AsyncTexture::Poll()
	{
		if (pendingConversion.valid())
		{
			if (pendingConversion.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
				return false;
			try
			{
				ConvertedImage image = pendingConversion.get();
				generatedDimensions = image.dimensions;
				generatedData = std::move(image.data);
			}
			catch (const std::exception& e)
			{
				std::cerr << "[SV::AsyncTexture] Failed to load \"" << path.string() << "\": " << e.what() << '\n';
				return false;
			}
		}

		if (!generatedData.empty())
		{
			// Mip maps are generated on creation
			texture = DH::Texture2D::Create(generatedDimensions, generatedData.data(), generatedFormat);
			generatedData = {};
			return true;
		}

		if (pendingLevels.valid())
		{
			if (pendingLevels.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
				return false;
			try
			{
				const DH::MipmappedImage image = pendingLevels.get();
				texture = DH::Texture2D::Create(image.dimensions, image.GetLevels(), image.format);
				return true;
			}
			catch (const std::exception& e)
			{
				std::cerr << "[SV::AsyncTexture] Failed to load \"" << path.string() << "\": " << e.what() << '\n';
				return false;
			}
		}

		if (!pendingImage.valid() ||
			pendingImage.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
			return false;

		try
		{
			const uRef<DH::TextureLoader> image = pendingImage.get();
			const DH::Dimension2D& size = image->GetDimensions();
			const size_t decodedBytes = size.x * size.y * 4;
			if (decodedBytes > MAX_TEXTURE_BYTES)
			{
				std::cerr << "[SV::AsyncTexture] \"" << path.string() << "\" is " << size.x << 'x' << size.y
						  << " (" << decodedBytes / (1024 * 1024) << " MB decoded), over the " << MAX_TEXTURE_BYTES / (1024 * 1024)
						  << " MB texture budget: use a downscaled copy\n";
			}
			texture = DH::Texture2D::Create(*image);
			texture->GenerateMipMaps();
			return true;
		}
		catch (const std::exception& e)
		{
			std::cerr << "[SV::AsyncTexture] Failed to load \"" << path.string() << "\": " << e.what() << '\n';
			return false;
		}
	}
}
