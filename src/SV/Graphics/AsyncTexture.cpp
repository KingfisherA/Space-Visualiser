#include "AsyncTexture.hpp"

#include <chrono>
#include <exception>
#include <iostream>
#include <regex>
#include <stdexcept>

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

	std::filesystem::path ResolveTexturePath(const std::filesystem::path& directory, const std::string& relativePath)
	{
		// The size in the path (its last "<width>x<height>"), and the parts either side of it
		static const std::regex SIZE(R"((\d+)x(\d+))");
		std::smatch match, last;
		for (auto it = relativePath.cbegin(); std::regex_search(it, relativePath.cend(), match, SIZE); it = match.suffix().first)
			last = match;
		const std::filesystem::path fallback = directory / relativePath;
		if (last.empty())
			return fallback;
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

		std::filesystem::path best = fallback;
		size_t bestPixels = 0;
		std::error_code error;
		for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(parent, error))
		{
			const std::string name = entry.path().filename().string();
			if (name.size() <= before.size() + after.size() || name.compare(0, before.size(), before) != 0 ||
				name.compare(name.size() - after.size(), after.size(), after) != 0)
				continue;
			std::smatch size;
			const std::string middle = name.substr(before.size(), name.size() - before.size() - after.size());
			if (!std::regex_match(middle, size, SIZE))
				continue;
			const size_t width = std::stoul(size[1].str()), height = std::stoul(size[2].str());
			const std::filesystem::path candidate = rest.empty() ? entry.path() : entry.path() / rest;
			if (width * height * 4 > MAX_TEXTURE_BYTES || width * height <= bestPixels ||
				!std::filesystem::is_regular_file(candidate, error))
				continue;
			best = candidate;
			bestPixels = width * height;
		}
		return best;
	}

	AsyncTexture::AsyncTexture(const std::string& relativePath, ImageProcessor process) :
		path(ResolveTexturePath(GetTextureDirectory(), relativePath))
	{
		// Always decode to RGBA8: 3 channel formats are OpenGL only
		pendingImage = std::async(std::launch::async, [file = path.string(), process = std::move(process)]()
			{
				uRef<DH::TextureLoader> image = umake<DH::TextureLoader>(file, 4);
				if (process && image->GetData() != nullptr)
					process(*image);
				return image;
			});
	}

	AsyncTexture::AsyncTexture(const std::string& relativePath, ImageConverter convert, const DH::Format format) :
		path(ResolveTexturePath(GetTextureDirectory(), relativePath)), generatedFormat(format)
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
