#include "SV/Application/DebugHooks.hpp"

#include <cstdio>
#include <cstdlib>

namespace SV
{
	namespace
	{
		std::optional<std::string> Text(const char* name)
		{
#ifdef _MSC_VER
#pragma warning(suppress : 4996) // getenv is fine: the value is copied straight away
#endif
			const char* value = std::getenv(name);
			return value != nullptr ? std::optional<std::string>(value) : std::nullopt;
		}

		std::optional<double> Number(const char* name)
		{
			const std::optional<std::string> text = Text(name);
			return text ? std::optional<double>(std::atof(text->c_str())) : std::nullopt;
		}

		std::optional<int> Integer(const char* name)
		{
			const std::optional<std::string> text = Text(name);
			return text ? std::optional<int>(std::atoi(text->c_str())) : std::nullopt;
		}

		DebugHooks Read()
		{
			DebugHooks hooks;
			hooks.start = Text("SV_START");
			hooks.date = Text("SV_DATE");
			hooks.pause = Text("SV_PAUSE").has_value();
			hooks.noBC7 = Text("SV_NO_BC7").has_value();
			hooks.zoom = Number("SV_ZOOM");
			if (const std::optional<std::string> turn = Text("SV_TURN"))
			{
				float pitch = 0.0f, yaw = 0.0f;
				std::sscanf(turn->c_str(), "%f,%f", &pitch, &yaw);
				hooks.turnPitch = pitch;
				hooks.turnYaw = yaw;
			}
			hooks.landmark = Text("SV_LANDMARK");
			hooks.galaxy = Integer("SV_GALAXY");
			hooks.compact = Integer("SV_COMPACT");
			hooks.exoplanet = Integer("SV_EXOPLANET");
			hooks.nebula = Integer("SV_NEBULA");
			hooks.stars = Integer("SV_STARS");
			hooks.starView = Integer("SV_STAR_VIEW");
			hooks.skyGrid = Integer("SV_SKY_GRID");
			hooks.tour = Integer("SV_TOUR");
			hooks.jupiter = Integer("SV_JUPITER");
			hooks.ui = Text("SV_UI");
			hooks.screenshotAfter = Number("SV_SCREENSHOT");
			hooks.spin = Number("SV_SPIN");
			hooks.time = Number("SV_TIME");
			hooks.profileFor = Number("SV_PROFILE");
			return hooks;
		}
	}

	bool DebugHooks::HasUi(const char* entry) const
	{
		return ui.has_value() && ui->find(entry) != std::string::npos;
	}

	std::optional<std::string> DebugHooks::GetUiSearch() const
	{
		if (!ui)
			return std::nullopt;
		const size_t search = ui->find("search=");
		if (search == std::string::npos)
			return std::nullopt;
		const size_t end = ui->find(',', search);
		return ui->substr(search + 7, end == std::string::npos ? std::string::npos : end - search - 7);
	}

	const DebugHooks& GetDebugHooks()
	{
		static const DebugHooks hooks = Read();
		return hooks;
	}
}
