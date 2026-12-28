#pragma once
#include <filesystem>
#include <functional>
#include <future>
#include <string>
#include <vector>

#include "Dahlia/Graphics/CompressedImage.h"
#include "Dahlia/Graphics/Texture.h"
#include "Dahlia/Utilities/Memory.h"

namespace SV
{
	// Directory the planet texture paths are relative to (SV_DEFAULT_DATA_DIR unless overridden)
	void SetTextureDirectory(const std::filesystem::path& directory);
	const std::filesystem::path& GetTextureDirectory();

	// Textures should take no more than this (without their mip maps), to bound memory use. A 2:1 map
	// can be up to 8192x4096 in a DDS file (BC7, a byte per pixel), or 4096x2048 in a JPEG or PNG,
	// which are decoded to RGBA8. Larger textures still load, with a warning.
	constexpr size_t MAX_TEXTURE_BYTES = 32 * 1024 * 1024;

	// The file to load for a texture path. A path naming a size ("Mars 1536x768.jpg", or a folder
	// "1536x768/Earth.jpg") loads the largest version of it beside it that fits MAX_TEXTURE_BYTES
	// ("Mars 4096x2048.jpg"), or the one named if there are none. DDS files count as versions of any
	// image ("Mars 8192x4096.dds"), and are preferred at the same size, unless `compressed` is false.
	std::filesystem::path ResolveTexturePath(const std::filesystem::path& directory, const std::string& relativePath,
											 bool compressed = true);

	// The first mip level of a compressed image to decode where the graphics device can't use it as it
	// is: the largest that fits MAX_TEXTURE_BYTES as RGBA8 (4096x2048 of an 8192x4096 map)
	[[nodiscard]] uint32_t GetFirstDecodedLevel(const DH::MipmappedImage& image);

	// A texture whose image is decoded on a background thread. Call Poll once a frame from the
	// render thread: when decoding has finished it uploads the image (with mip maps) and returns true.
	// Compressed (DDS) images are uploaded as they are, where the graphics device has BC7 textures.
	class AsyncTexture
	{
	public:
		// Turns a decoded RGBA8 image into tightly packed texels of another format, for an image of
		// the same dimensions (on the decoding thread)
		using ImageConverter = std::function<std::vector<unsigned char>(const DH::TextureLoader& image)>;

		// relativePath is relative to the texture directory
		explicit AsyncTexture(const std::string& relativePath);

		// An image uploaded as texels of `format`, which `convert` makes from the decoded image (for
		// values that need more precision or range than RGBA8 holds). Never made from a DDS file.
		AsyncTexture(const std::string& relativePath, ImageConverter convert, DH::Format format);

		// A texture made in memory (such as a generated ring profile), uploaded on the first Poll.
		// `data` is tightly packed texels of `format`.
		AsyncTexture(const DH::Dimension2D& dimensions, std::vector<unsigned char> data, DH::Format format);

		// Returns true on the call that makes the texture available
		bool Poll();

		[[nodiscard]] bool IsReady() const { return texture != nullptr; }
		// Still loading or waiting to be uploaded: false once ready, or if it failed to load
		[[nodiscard]] bool IsPending() const { return !generatedData.empty() || pendingImage.valid() || pendingLevels.valid() || pendingConversion.valid(); }
		// nullptr until the texture is ready
		[[nodiscard]] const sRef<DH::Texture2D>& GetTexture() const { return texture; }

	private:
		std::filesystem::path path;
		std::future<uRef<DH::TextureLoader>> pendingImage;
		std::future<DH::MipmappedImage> pendingLevels; // Of a DDS file
		sRef<DH::Texture2D> texture;

		// Converted images: once converted they are uploaded as generated textures are
		struct ConvertedImage
		{
			DH::Dimension2D dimensions{};
			std::vector<unsigned char> data;
		};
		std::future<ConvertedImage> pendingConversion;

		// Generated textures
		DH::Dimension2D generatedDimensions{};
		std::vector<unsigned char> generatedData;
		DH::Format generatedFormat = DH::Format::None;
	};
}
