#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <string>
#include <string_view>

#if defined(__APPLE__)
#include <mach-o/dyld.h>
#elif defined(_WIN32)
#include <windows.h>
#endif

#include "Dahlia/Platform/GPUContext.h"
#include "SV/Application/Application.hpp"
#include "SV/Graphics/AsyncTexture.hpp"
#include "SV/Universe/Catalogue.hpp"

namespace
{
	void PrintUsage(const char* program)
	{
		std::cout << "Usage: " << program << " [--opengl | --metal | --vulkan] [--data <texture directory>] [--catalogues <catalogue directory>]\n";
	}

	// The folder the running executable is in (empty if it can't be found)
	std::filesystem::path GetExecutableDirectory(const char* argv0)
	{
		std::error_code error;
#ifdef __APPLE__
		uint32_t size = 0;
		_NSGetExecutablePath(nullptr, &size);
		std::string path(size, '\0');
		if (_NSGetExecutablePath(path.data(), &size) == 0)
		{
			path.resize(std::char_traits<char>::length(path.c_str()));
			return std::filesystem::canonical(path, error).parent_path();
		}
#elif defined(_WIN32)
		std::wstring path(MAX_PATH, L'\0');
		for (;;)
		{
			const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
			if (length == 0)
				break;
			if (length < path.size())
			{
				path.resize(length);
				return std::filesystem::path(path).parent_path();
			}
			path.resize(path.size() * 2); // Truncated: try a larger buffer
		}
#elif defined(__linux__)
		const std::filesystem::path self = std::filesystem::read_symlink("/proc/self/exe", error);
		if (!error)
			return self.parent_path();
#endif
		return std::filesystem::canonical(argv0, error).parent_path();
	}

	// Installed data, used in place of the compiled-in folders (and overridden by --data and
	// --catalogues): the Textures and Catalogues folders in the app bundle's Resources folder
	// (macOS, SV_BUNDLE_DATA) or in <prefix>/share/space-visualiser (Linux packages, see
	// cmake/SVPackaging.cmake)
	void UseBundledData(const char* argv0)
	{
		const std::filesystem::path exeDir = GetExecutableDirectory(argv0);
		for (const std::filesystem::path& resources : {exeDir / ".." / "Resources", exeDir / ".." / "share" / "space-visualiser"})
		{
			std::error_code error;
			if (std::filesystem::is_directory(resources / "Textures", error))
				SV::SetTextureDirectory(resources / "Textures");
			if (std::filesystem::is_directory(resources / "Catalogues", error))
				SV::SetCatalogueDirectory(resources / "Catalogues");
		}
	}
}

// Entry point to Space Visualiser
int main(int argc, char** argv)
{
	std::cout << "Space Visualiser 1.0\n";

	// Metal by default on macOS, OpenGL 4.1 elsewhere; every Dahlia backend renders the same scene
#ifdef __APPLE__
	DH::GraphicsAPI api = DH::GraphicsAPI::Metal;
	uint32_t major = 0, minor = 0;
#else
	DH::GraphicsAPI api = DH::GraphicsAPI::OpenGL;
	uint32_t major = 4, minor = 1;
#endif
	UseBundledData(argv[0]);
	for (int i = 1; i < argc; i++)
	{
		const std::string_view arg = argv[i];
		if (arg == "--opengl")
		{
			api = DH::GraphicsAPI::OpenGL;
			major = 4;
			minor = 1;
		}
		else if (arg == "--vulkan")
		{
			api = DH::GraphicsAPI::Vulkan;
			major = 1;
			minor = 3;
		}
		else if (arg == "--metal")
		{
			api = DH::GraphicsAPI::Metal;
		}
		else if (arg == "--data" && i + 1 < argc)
		{
			SV::SetTextureDirectory(argv[++i]);
		}
		else if (arg == "--catalogues" && i + 1 < argc)
		{
			SV::SetCatalogueDirectory(argv[++i]);
		}
		else
		{
			PrintUsage(argv[0]);
			return arg == "--help" || arg == "-h" ? EXIT_SUCCESS : EXIT_FAILURE;
		}
	}

	try
	{
		SV::Application app;
		if (!app.Init(api, major, minor))
		{
			std::cerr << "Failed to initialise Space Visualiser\n";
			return EXIT_FAILURE;
		}
		app.Run();
	}
	catch (const std::exception& e)
	{
		std::cerr << "Space Visualiser stopped with an error: " << e.what() << '\n';
		return EXIT_FAILURE;
	}

	return EXIT_SUCCESS;
}
