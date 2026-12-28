#include "SV/Application/Application.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <iostream>
#include <limits>
#include <system_error>
#include <type_traits>
#include <utility>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtx/norm.hpp>
#include <glm/gtx/transform.hpp>
#include <imgui.h>
#include <imgui_internal.h>

#include "Dahlia/Events/KeyEvents.h"
#include "Dahlia/Events/MouseEvents.h"
#include "Dahlia/Graphics/BindGroup.h"
#include "Dahlia/Graphics/Buffer.h"
#include "Dahlia/Graphics/CommandList.h"
#include "Dahlia/Graphics/Framebuffer.h"
#include "Dahlia/Graphics/GraphicsPipeline.h"
#include "Dahlia/Graphics/Texture.h"
#include "Dahlia/Maths/Geometry.h"
#include "Dahlia/Maths/Maths.h"
#include "Dahlia/Platform/GPUContext.h"
#include "SV/Application/SplashScreen.hpp"
#include "SV/Atmosphere/AtmospherePrecomputer.hpp"
#include "SV/Graphics/AsyncTexture.hpp"
#include "SV/Graphics/DisplaySettings.hpp"
#include "SV/Graphics/ShaderSources.hpp"
#include "SV/Platform/Trackpad.hpp"
#include "SV/Universe/CompactObject.hpp"
#include "SV/Universe/Galaxy.hpp"
#include "SV/Universe/MoonData.hpp"
#include "SV/Universe/Moon.hpp"
#include "SV/Universe/Nebula.hpp"
#include "SV/Universe/PlanetarySystem.hpp"
#include "SV/Universe/SolarSystem.hpp"
#include "SV/Universe/StarSystem.hpp"

#include "SV/Application/ApplicationInternal.hpp"
#include "SV/Graphics/Profiler.hpp"
#include "SV/UI/Icons.hpp"
#include "SV/UI/Theme.hpp"
#include "SV/UI/Widgets.hpp"

// The developer window: the test scenes (each a galaxy, black hole, pulsar,
// nebula or star system alone) and their parameters, the camera and the
// renderer
namespace SV
{
	void Application::RenderGalaxyControls()
	{
		if (!ImGui::CollapsingHeader("Galaxy", ImGuiTreeNodeFlags_DefaultOpen))
			return;

		GalaxyParameters& p = galaxyRenderer->parameters;
		ImGui::Checkbox("Show labels (L)", &showLabels);
		ImGui::SliderFloat("Brightness", &p.brightness, 0.05f, 50.0f, "%.2f",
						   ImGuiSliderFlags_Logarithmic);
		ImGui::SliderFloat("Star brightness", &p.starBrightness, 0.01f, 100.0f,
						   "%.2f", ImGuiSliderFlags_Logarithmic);
		ImGui::SliderFloat("Bulge glow", &p.bulgeGlow, 0.0f, 10.0f);
		ImGui::SliderFloat("Disc glow", &p.discGlow, 0.0f, 10.0f);
		ImGui::SliderFloat("Arm glow", &p.armGlow, 0.0f, 5.0f);
		ImGui::SliderFloat("Nebulae", &p.nebulaGlow, 0.0f, 5.0f);
		ImGui::SetItemTooltip(
			"Brightness of the H II regions (glowing hydrogen) along the arms");
		if (!p.companions.empty())
			ImGui::SliderFloat("Companions", &p.companionGlow, 0.0f, 5.0f);
		ImGui::SliderFloat("Dust", &p.dustDepth, 0.0f, 10.0f);
		ImGui::SetItemTooltip(
			"Optical depth of the dust seen face-on through an arm (0 for none)");
		ImGui::SliderFloat("Dust thickness", &p.dustScaleHeight, 20.0f, 500.0f,
						   "%.0f pc");

		// The glow follows these straight away; the stars are placed again when a
		// slider is let go
		ImGui::SeparatorText("Shape");
		bool regenerate = false;
		auto Reshape = [&regenerate]()
		{
			regenerate |= ImGui::IsItemDeactivatedAfterEdit();
		};
		ImGui::SliderFloat("Bar angle", &p.barAngle, 0.0f, 90.0f, "%.0f deg");
		Reshape();
		ImGui::SetItemTooltip("From the +x axis (in the Milky Way, the line between "
							  "the Sun and the galactic centre)");
		ImGui::SliderFloat("Bar share", &p.barShare, 0.0f, 1.0f);
		Reshape();
		ImGui::SetItemTooltip(
			"The bar's share of the central light (the rest is in a round bulge)");
		ImGui::SliderFloat("Bar length", &p.barHalfLength, 1000.0f, 8000.0f,
						   "%.0f pc");
		Reshape();
		ImGui::SliderFloat("Peanut", &p.peanut, 0.0f, 3.0f);
		Reshape();
		ImGui::SetItemTooltip("How much the bar thickens towards its ends (seen "
							  "edge-on, a boxy/peanut bulge)");
		ImGui::SliderFloat("Long bar", &p.longBarShare, 0.0f, 1.0f);
		Reshape();
		ImGui::SetItemTooltip("A long, thin bar's share of the bar's light (0 for "
							  "none)");
		ImGui::SliderInt("Arms", &p.armCount, 2, 8);
		Reshape();
		ImGui::SliderFloat("Arm pitch", &p.armPitch, 5.0f, 30.0f, "%.1f deg");
		Reshape();
		ImGui::SliderFloat("Arm start", &p.armRadius, 500.0f, 10000.0f, "%.0f pc");
		Reshape();
		ImGui::SetItemTooltip("Where the major arms leave the ends of the bar");
		ImGui::SliderFloat("Minor arms", &p.minorArmStrength, 0.0f, 1.0f);
		Reshape();
		ImGui::SetItemTooltip(
			"The minor arms' young stars, relative to the major arms'");
		ImGui::SliderFloat("Arm width", &p.armWidth, 100.0f, 1500.0f, "%.0f pc");
		Reshape();
		ImGui::SliderFloat("Spur", &p.spurStrength, 0.0f, 2.0f);
		Reshape();
		ImGui::SetItemTooltip("A short arm segment (in the Milky Way, the Local "
							  "Arm), relative to the arms (0 for none)");
		ImGui::SliderFloat("Warp", &p.warpAmplitude, -3000.0f, 3000.0f, "%.0f pc");
		Reshape();
		ImGui::SetItemTooltip("How far the disc's edge bends out of the plane");
		ImGui::SliderFloat("Flare length", &p.flareLength, 0.0f, 30000.0f,
						   "%.0f pc");
		Reshape();
		ImGui::SetItemTooltip("The outer disc's thickness grows by e over this (0 "
							  "for no flare)");
		ImGui::SliderFloat("Disc scale length", &p.discScaleLength, 1000.0f, 8000.0f,
						   "%.0f pc");
		Reshape();
		ImGui::SliderFloat("Ring radius", &p.ringRadius, 1000.0f, 20000.0f,
						   "%.0f pc");
		Reshape();
		ImGui::SliderFloat("Ring strength", &p.ringStrength, 0.0f, 3.0f);
		Reshape();
		ImGui::SetItemTooltip("A ring of young stars, nebulae and dust, relative to "
							  "the arms (0 for none)");
		ImGui::SliderFloat("Disc thickness", &p.discScaleHeight, 50.0f, 1000.0f,
						   "%.0f pc");
		Reshape();
		ImGui::SliderInt("Stars", &p.starCount, 1000, 2000000, "%d",
						 ImGuiSliderFlags_Logarithmic);
		Reshape();

		if (ImGui::Button("Defaults"))
		{
			p = GetGalaxyPreset(galaxyType).parameters;
			regenerate = true;
		}
		ImGui::SameLine();
		ImGui::TextDisabled("%zu stars", galaxyRenderer->GetStarCount());

		if (regenerate)
			galaxyRenderer->Regenerate();
	}

	void Application::RenderCompactObjectControls()
	{
		CompactObjectParameters& p = GetCompactObjectRenderer().parameters;
		const bool isPulsar = p.type == CompactObjectType::NeutronStar;
		if (!ImGui::CollapsingHeader(isPulsar ? "Pulsar" : "Black hole",
									 ImGuiTreeNodeFlags_DefaultOpen))
			return;
		// A switch for one of the feeding's details, with its tooltip; its sliders
		// follow between BeginDisabled(!show) and EndDisabled
		const auto feature = [](const char* label, bool& show, const char* tooltip)
		{
			ImGui::Checkbox(label, &show);
			ImGui::SetItemTooltip("%s", tooltip);
			ImGui::BeginDisabled(!show);
		};

		// The systems of this kind of object: alone, binaries and triples
		const CompactSystemType system = GetCompactSystemType();
		if (ImGui::BeginCombo("System##Compact",
							  GetCompactSystemPreset(system).name.c_str()))
		{
			for (size_t i = 0; i < (size_t)CompactSystemType::Count; i++)
			{
				const CompactSystemType type = (CompactSystemType)i;
				if (IsBlackHoleSystem(type) == isPulsar)
					continue;
				const bool selected = type == system;
				if (ImGui::Selectable(GetCompactSystemPreset(type).name.c_str(),
									  selected) &&
					!selected)
				{
					SetCompactSystemType(type);
					ImGui::EndCombo();
					return;
				}
				if (selected)
					ImGui::SetItemDefaultFocus();
			}
			ImGui::EndCombo();
		}
		ImGui::Checkbox("Show labels (L)", &showLabels);

		// The tidal disruption's story
		if (p.tidalDisruption)
		{
			CompactObjectRenderer& renderer = GetCompactObjectRenderer();
			const char* chapter = TIDAL_CHAPTERS.front().name;
			for (const TidalChapter& c : TIDAL_CHAPTERS)
			{
				if (renderer.tidalSeconds >= c.start)
					chapter = c.name;
			}
			ImGui::TextDisabled("%s", chapter);
			float seconds = (float)renderer.tidalSeconds;
			if (ImGui::SliderFloat("Moment", &seconds, 0.0f,
								   (float)TIDAL_STORY_LENGTH - 0.01f, "%.1f s"))
				renderer.tidalSeconds = seconds;
			ImGui::SetItemTooltip(
				"How far into the star's end: it is told in about a minute, over and "
				"over, though it takes days to months. The star is larger, and its "
				"debris returns sooner, than a real star's, so it fits in one view.");
			ImGui::Checkbox("Hold this moment", &renderer.holdTidal);
			ImGui::SliderFloat("Star's radius", &p.tidal.starRadius, 0.5f, 5.0f,
							   "%.1f r_s");
			ImGui::SliderFloat("Nearest approach", &p.tidal.pericentre, 8.0f, 25.0f,
							   "%.1f r_s");
		}

		ImGui::SliderFloat("Brightness", &p.brightness, 0.05f, 20.0f, "%.2f",
						   ImGuiSliderFlags_Logarithmic);
		ImGui::SliderFloat("Bloom", &p.bloom, 0.0f, 2.0f);
		ImGui::SetItemTooltip(
			"The glow around the brightest light, as scattered in a camera's lens");
		ImGui::SliderFloat("Lens flare", &p.lensFlare, 0.0f, 3.0f, "%.2f");
		ImGui::SetItemTooltip("A streak across the view through the disc's bright "
							  "middle, as an anamorphic lens draws it");
		ImGui::SliderFloat("Bloom spread", &p.bloomSpread, 0.0f, 1.0f);
		ImGui::SetItemTooltip(
			"0 keeps the glow tight around the light, 1 spreads it into a wide halo");
		ImGui::ColorEdit3("Bloom tint", &p.bloomTint.x, ImGuiColorEditFlags_NoInputs);
		ImGui::SliderFloat("Time scale", &p.timeScale, 0.0f, 50.0f, "%.1f",
						   ImGuiSliderFlags_Logarithmic);
		ImGui::SetItemTooltip(
			"How fast the disc turns and the jets flow (the time light takes to "
			"cross a Schwarzschild radius, per second)");
		ImGui::SliderFloat("Gravitational redshift", &p.gravitationalRedshift, 0.0f,
						   1.0f);
		ImGui::SetItemTooltip("Light from close to the %s loses energy climbing out "
							  "of its gravity (0 for none)",
							  isPulsar ? "neutron star" : "black hole");

		if (isPulsar)
		{
			ImGui::SeparatorText("Neutron star");
			ImGui::SliderFloat("Spin period", &p.spinPeriod, 0.1f, 10.0f, "%.2f s",
							   ImGuiSliderFlags_Logarithmic);
			ImGui::SetItemTooltip(
				"Real seconds per turn (real pulsars turn in milliseconds to seconds)");
			ImGui::SliderFloat("Magnetic tilt", &p.magneticTilt, 0.0f, 90.0f,
							   "%.0f deg");
			ImGui::SetItemTooltip(
				"Between the spin and magnetic axes: the beams sweep round a cone this "
				"wide, and the pulsar flashes as one passes the camera");
			ImGui::SliderFloat("Star brightness", &p.starBrightness, 0.05f, 20.0f,
							   "%.2f", ImGuiSliderFlags_Logarithmic);
			ImGui::SliderFloat("Surface detail", &p.surfaceDetail, 0.0f, 2.0f, "%.2f");
			ImGui::SetItemTooltip("The bright veins and cells of the boiling plasma on "
								  "its surface (0 for a smooth surface)");
			ImGui::SliderFloat("Glare", &p.glareBrightness, 0.0f, 10.0f, "%.2f");
			ImGui::SetItemTooltip("Its light scattered in the camera's lens: a white "
								  "glow at its limb in a wide blue halo");
			ImGui::SliderFloat("Glare size", &p.glareSize, 0.2f, 4.0f, "%.2f",
							   ImGuiSliderFlags_Logarithmic);
			ImGui::SliderFloat("Hot spots", &p.hotSpotBrightness, 0.0f, 30.0f, "%.1f");
			ImGui::SetItemTooltip(
				"The magnetic poles, where gas falling along the field lines lands");
			ImGui::SliderFloat("Hot spot size", &p.hotSpotSize, 2.0f, 40.0f,
							   "%.0f deg");
			ImGui::SliderFloat("Beam brightness", &p.beamBrightness, 0.0f, 10.0f,
							   "%.2f");
			ImGui::SetItemTooltip("The beams of radiation from the magnetic poles "
								  "(radio to X-rays, in false colour)");
			ImGui::SliderFloat("Beam width", &p.beamWidth, 1.0f, 30.0f, "%.1f deg");
			ImGui::SliderFloat("Beam length", &p.beamLength, 5.0f, 200.0f, "%.0f r_s");
			ImGui::SliderFloat("Magnetosphere", &p.magnetosphere, 0.0f, 3.0f, "%.2f");
			ImGui::SetItemTooltip(
				"Plasma glowing along the magnetic field lines (0 for none)");
			ImGui::SliderFloat("Star radius", &p.starRadius, 1.6f, 6.0f, "%.2f r_s");
			ImGui::SetItemTooltip(
				"12 km for 1.4 solar masses is 2.9 Schwarzschild radii. Light bends "
				"round it, so more than half of it is seen.");
			feature("Accretion curtains", p.showCurtains,
					"Gas lifted from the disc's inner edge along the magnetic field "
					"lines, streaming down onto the poles and landing in arcs round "
					"them (only with a disc)");
			ImGui::SliderFloat("Curtain brightness", &p.curtainBrightness, 0.0f, 5.0f,
							   "%.2f");
			ImGui::EndDisabled();
		}

		ImGui::SeparatorText("Accretion disc");
		ImGui::Checkbox("Show disc", &p.showDisc);
		ImGui::BeginDisabled(!p.showDisc);
		int discModel = (int)p.discModel;
		if (ImGui::Combo("Disc model", &discModel, "Thin sheet\0Volumetric\0"))
			p.discModel = (DiscModel)discModel;
		ImGui::SetItemTooltip(
			"Thin sheet: infinitely thin, with hard edges (fastest).\n"
			"Volumetric: a flared slab of gas, soft-edged and glowing edge-on "
			"(slower).");
		ImGui::BeginDisabled(p.discModel != DiscModel::Volumetric);
		ImGui::SliderFloat("Thickness", &p.discThickness, 0.005f, 0.15f, "%.3f",
						   ImGuiSliderFlags_Logarithmic);
		ImGui::SetItemTooltip("The gas's scale height, as a fraction of the radius");
		ImGui::EndDisabled();
		ImGui::SliderFloat("Doppler beaming", &p.dopplerBeaming, 0.0f, 1.0f);
		ImGui::SetItemTooltip(
			"The side of the disc turning towards the camera is brighter and bluer, "
			"the other side dimmer and redder.\n"
			"0 shows the disc as if it weren't moving (as Interstellar did), 1 as it "
			"would be seen.");
		ImGui::SliderFloat("Temperature", &p.discTemperature, 2000.0f, 30000.0f,
						   "%.0f K", ImGuiSliderFlags_Logarithmic);
		ImGui::SetItemTooltip(
			"The disc's hottest gas, just outside its inner edge, as it is emitted");
		ImGui::SliderFloat("Disc brightness", &p.discBrightness, 0.05f, 20.0f, "%.2f",
						   ImGuiSliderFlags_Logarithmic);
		ImGui::SliderFloat("Brightness falloff", &p.discFalloff, 0.5f, 4.0f, "%.2f");
		ImGui::SetItemTooltip("How fast the disc dims outwards: 4 as it would be "
							  "seen (T^4), less for a broader, more even disc");
		ImGui::SliderFloat("Colour saturation", &p.discSaturation, 0.0f, 4.0f);
		ImGui::SetItemTooltip("1 is a blackbody's colour at the gas's temperature, 0 "
							  "white (as in Interstellar), more than 1 more vivid (as "
							  "in artists' impressions)");
		ImGui::SliderFloat("Opacity", &p.discOpacity, 0.0f, 1.0f);
		ImGui::SliderFloat("Turbulence", &p.discTurbulence, 0.0f, 1.0f);
		ImGui::SliderFloat("Inner radius", &p.discInnerRadius, 1.5f, 20.0f,
						   "%.2f r_s");
		ImGui::SetItemTooltip(
			isPulsar ? "Where the star's magnetic field takes over from the disc"
					 : "3 Schwarzschild radii is the innermost stable orbit, inside "
					   "which gas falls in");
		ImGui::SliderFloat("Outer radius", &p.discOuterRadius, 4.0f, 60.0f,
						   "%.1f r_s");
		const bool hasDonor =
			!p.companions.empty() && p.companions.front().fillsRocheLobe;
		ImGui::BeginDisabled(!hasDonor);
		feature("Spiral arms", p.showDiscSpirals,
				"Two spiral arms of denser, hotter gas raised in the outer disc by "
				"the donor star's tide, turning with its orbit (with a donor only)");
		ImGui::SliderFloat("Spiral strength", &p.discSpirals, 0.0f, 3.0f, "%.2f");
		ImGui::SliderFloat("Spiral winding", &p.discSpiralWinding, 0.5f, 6.0f,
						   "%.2f");
		ImGui::SetItemTooltip("How tightly the arms wind round the disc");
		ImGui::EndDisabled();
		ImGui::EndDisabled();
		ImGui::BeginDisabled(p.discModel != DiscModel::ThinSheet);
		feature("Raised rim", p.showDiscRim,
				"The disc's outer edge, puffed up into a glowing rim lit by the "
				"X-rays from its middle (a thin sheet disc only: a volumetric "
				"disc has its own thickness)");
		ImGui::SliderFloat("Rim height", &p.discRimHeight, 0.01f, 0.25f, "%.3f");
		ImGui::SetItemTooltip("Its half height, as a fraction of its radius");
		ImGui::EndDisabled();
		ImGui::EndDisabled();
		feature("Corona", p.showCorona,
				"Hot gas above the disc's middle, glowing blue-white");
		ImGui::SliderFloat("Corona brightness", &p.coronaBrightness, 0.0f, 5.0f,
						   "%.2f");
		ImGui::SliderFloat("Corona size", &p.coronaSize, 0.5f, 20.0f, "%.1f r_s",
						   ImGuiSliderFlags_Logarithmic);
		ImGui::EndDisabled();
		ImGui::EndDisabled();

		ImGui::SeparatorText("Jets");
		ImGui::Checkbox("Show jets", &p.showJets);
		ImGui::SetItemTooltip("Relativistic jets from the poles of the spin axis, "
							  "glowing in X-rays (shown in false colour)");
		ImGui::BeginDisabled(!p.showJets);
		ImGui::SliderFloat("Jet brightness", &p.jetBrightness, 0.01f, 10.0f, "%.2f",
						   ImGuiSliderFlags_Logarithmic);
		ImGui::SliderFloat("Jet speed", &p.jetSpeed, 0.0f, 0.99f, "%.2f c");
		ImGui::SetItemTooltip(
			"The jets' gas's speed: the faster, the brighter the jet coming towards "
			"the camera and the fainter the other");
		ImGui::SliderFloat("Opening angle", &p.jetOpeningAngle, 0.5f, 15.0f,
						   "%.1f deg");
		ImGui::SliderFloat("Jet length", &p.jetLength, 10.0f, 200.0f, "%.0f r_s");
		ImGui::EndDisabled();

		if (!p.companions.empty())
		{
			ImGui::SeparatorText("Companion stars");
			ImGui::Checkbox("Show companions", &p.showCompanions);
			ImGui::SetItemTooltip(
				"The stars orbiting it. Not to scale: a real X-ray binary's stars are "
				"hundreds of thousands of Schwarzschild radii apart.");
			ImGui::BeginDisabled(!p.showCompanions);
			ImGui::SliderFloat("Orbit speed", &p.orbitTimeScale, 0.0f, 5000.0f,
							   "%.0f", ImGuiSliderFlags_Logarithmic);
			ImGui::SetItemTooltip(
				"How fast the companions orbit (the time light takes to cross a "
				"Schwarzschild radius, per second)");
			ImGui::SliderFloat("Star colour saturation", &p.companionSaturation, 0.0f,
							   6.0f, "%.2f");
			ImGui::SetItemTooltip(
				"The companions' colours and their stream's: a blackbody's (1), or "
				"more vivid (as artists' impressions draw them)");
			const bool donor = p.companions.front().fillsRocheLobe;
			if (donor)
			{
				ImGui::SliderFloat("Stream brightness", &p.streamBrightness, 0.0f, 5.0f,
								   "%.2f");
				ImGui::SetItemTooltip(
					"The gas the companion spills through the inner Lagrange point "
					"(L1), bent along the orbit as it falls onto the disc, and the hot "
					"spot where it strikes the disc's edge (0 for none)");
				ImGui::SliderFloat("Stream width", &p.streamWidth, 0.2f, 6.0f,
								   "%.2f r_s");
				ImGui::SliderFloat("Stream temperature", &p.streamTemperature, 3000.0f,
								   40000.0f, "%.0f K", ImGuiSliderFlags_Logarithmic);
				ImGui::SliderFloat("Stream opacity", &p.streamOpacity, 0.0f, 0.95f);
				ImGui::BeginDisabled(!p.showDisc || p.streamBrightness <= 0.0f);
				ImGui::BeginDisabled(p.discModel != DiscModel::ThinSheet);
				feature("Stream shock and spray", p.showStreamShock,
						"Where the stream strikes the disc's rim: a hot, flickering "
						"shock that swells the rim and throws plumes of gas out of the "
						"disc's plane (a thin sheet disc only)");
				ImGui::SliderFloat("Shock strength", &p.streamShock, 0.0f, 3.0f, "%.2f");
				ImGui::EndDisabled();
				ImGui::EndDisabled();
				feature("Stream overflow", p.showStreamOverflow,
						"Some of the stream's gas skims over the rim and across the "
						"disc's face, curving inwards");
				ImGui::SliderFloat("Overflow strength", &p.streamOverflow, 0.0f, 3.0f,
								   "%.2f");
				ImGui::EndDisabled();
				ImGui::EndDisabled();
				feature("Accelerating stream", p.showStreamAcceleration,
						"The stream's gas speeds up as it falls, its clumps drawn out "
						"further down");
				ImGui::SliderFloat("Acceleration", &p.streamAcceleration, 0.5f, 20.0f,
								   "%.1f", ImGuiSliderFlags_Logarithmic);
				ImGui::EndDisabled();
				ImGui::BeginDisabled(!p.showDisc);
				feature("Disc shadow", p.showDiscShadow,
						"The disc's rim shades a band round the donor's middle from "
						"the X-rays, leaving it cooler and dimmer");
				ImGui::SliderFloat("Shadow depth", &p.discShadow, 0.0f, 1.0f, "%.2f");
				ImGui::EndDisabled();
				ImGui::EndDisabled();
				feature("Nose glow", p.showNoseGlow,
						"The donor's nose glows hotter where its gas is squeezed "
						"through L1, with flames rising from it");
				ImGui::SliderFloat("Nose brightness", &p.noseGlow, 0.0f, 3.0f, "%.2f");
				ImGui::EndDisabled();
			}
			feature("Stellar wind", p.showWind,
					"A faint haze of gas blown off the (first) companion in streamers, "
					"focused towards the compact object, as a hot star's is");
			ImGui::SliderFloat("Wind brightness", &p.windBrightness, 0.0f, 3.0f,
							   "%.2f");
			ImGui::SliderFloat("Wind focus", &p.windFocus, 0.0f, 6.0f, "%.2f");
			ImGui::SetItemTooltip("How much more of it is blown towards the compact "
								  "object (0 for an even wind all round)");
			ImGui::EndDisabled();
			for (size_t i = 0; i < std::min(p.companions.size(), MAX_COMPANION_STARS);
				 i++)
			{
				CompanionStar& star = p.companions[i];
				ImGui::PushID((int)i);
				ImGui::TextDisabled("%s", star.name.c_str());
				ImGui::SliderFloat("Temperature", &star.temperature, 2500.0f, 50000.0f,
								   "%.0f K", ImGuiSliderFlags_Logarithmic);
				ImGui::SliderFloat("Brightness", &star.brightness, 0.0f, 5.0f, "%.2f");
				ImGui::SliderFloat("Mass", &star.mass, 0.05f, 60.0f, "%.2f suns",
								   ImGuiSliderFlags_Logarithmic);
				ImGui::SetItemTooltip("Its mass sets its orbit's speed and, for a "
									  "donor, the shape of its Roche lobe");
				ImGui::SliderFloat("Separation", &star.separation, 20.0f, 800.0f,
								   "%.0f r_s", ImGuiSliderFlags_Logarithmic);
				if (star.fillsRocheLobe)
				{
					ImGui::SliderFloat("Roche lobe fill", &star.rocheFill, 0.5f, 1.0f,
									   "%.2f");
					ImGui::SetItemTooltip(
						"How far its nose reaches towards L1: at 1 it fills its Roche "
						"lobe, pulled into a teardrop, and spills gas onto the disc");
				}
				else
				{
					ImGui::SliderFloat("Radius", &star.radius, 0.5f, 60.0f, "%.1f r_s",
									   ImGuiSliderFlags_Logarithmic);
				}
				ImGui::SliderFloat("X-ray heating", &star.irradiation, 0.0f, 2.0f,
								   "%.2f");
				ImGui::SetItemTooltip(
					"How much the X-rays from close to the compact object heat the "
					"side of the star facing it");
				ImGui::PopID();
			}
			ImGui::EndDisabled();
		}

		ImGui::SeparatorText("Sky");
		ImGui::SliderFloat("Stars", &p.starFieldBrightness, 0.0f, 10.0f, "%.2f");
		ImGui::SetItemTooltip("The sharp stars drawn over the sky (crowding into the "
							  "Milky Way's band)");
		ImGui::SliderFloat("Milky Way", &p.skyBrightness, 0.0f, 5.0f, "%.2f");
		ImGui::SetItemTooltip("The sky's glow: the Milky Way's band, its dust and "
							  "nebulae, and distant galaxies");
		ImGui::SliderFloat("Resolution", &p.renderScale, 0.25f, 1.0f, "%.2f");
		ImGui::SetItemTooltip(
			"The fraction of the viewport's resolution the light rays are traced at");

		if (ImGui::Button("Defaults"))
			p = GetCompactSystemPreset(system).parameters;
	}

	void Application::RenderNebulaControls()
	{
		if (!ImGui::CollapsingHeader("Nebula", ImGuiTreeNodeFlags_DefaultOpen))
			return;

		NebulaParameters& p = nebulaRenderer->parameters;
		const NebulaParameters& defaults = GetNebulaPreset(nebulaType).parameters;
		const bool isRemnant = p.kind == NebulaKind::SupernovaRemnant;
		const bool isShell = p.kind == NebulaKind::SupernovaShell;
		const bool isEmission =
			p.kind == NebulaKind::HIIRegion || p.kind == NebulaKind::EmissionNebula;
		ImGui::Checkbox("Show labels (L)", &showLabels);
		ImGui::SliderFloat("Brightness", &p.brightness, 0.05f, 20.0f, "%.2f",
						   ImGuiSliderFlags_Logarithmic);
		ImGui::SliderFloat("Bloom", &p.bloom, 0.0f, 2.0f);

		ImGui::SeparatorText("Emission");
		ImGui::Checkbox("Hubble palette", &p.hubblePalette);
		ImGui::SetItemTooltip(
			"Show the emission lines as in many of Hubble's images: [S II] as red, "
			"hydrogen as green and [O III] as blue.\n"
			"Otherwise they are shown in their own colours.");
		ImGui::SliderFloat("Hydrogen", &p.hydrogen, 0.0f, 3.0f);
		ImGui::SetItemTooltip(
			"H-alpha (red) and H-beta (blue-green), from hydrogen atoms recombining");
		ImGui::SliderFloat("Oxygen", &p.oxygen, 0.0f, 3.0f);
		ImGui::SetItemTooltip("[O III] (green-blue), from doubly ionised oxygen: "
							  "where the light ionising the gas is hardest");
		ImGui::SliderFloat("Nitrogen and sulphur", &p.sulphur, 0.0f, 3.0f);
		ImGui::SetItemTooltip("[N II] and [S II] (deep red)");
		if (isRemnant || isEmission)
		{
			ImGui::SliderFloat(isRemnant ? "Synchrotron" : "Scattered starlight",
							   &p.continuum, 0.0f, 3.0f);
			ImGui::SetItemTooltip(
				isRemnant ? "The blue-white glow of electrons spiralling in the "
							"magnetic field, spun up by the pulsar"
						  : "The stars' light scattered off the dust (blue)");
		}
		ImGui::SliderFloat("Dust", &p.dust, 0.0f, 4.0f);
		ImGui::SetItemTooltip(
			"How much the dust dims (and reddens) what is behind it");

		ImGui::SeparatorText("Structure");
		// The nebulae range from a fraction of a parsec across to tens of parsecs:
		// the scales of their structure are set about their presets'
		ImGui::SliderFloat("Detail", &p.detail, 0.25f * defaults.detail,
						   4.0f * defaults.detail, "%.3g",
						   ImGuiSliderFlags_Logarithmic);
		ImGui::SetItemTooltip("Larger for finer structure in the gas");
		ImGui::SliderFloat("Turbulence", &p.turbulence, 0.0f,
						   4.0f * defaults.turbulence, "%.3g pc");
		if (isRemnant)
		{
			ImGui::SliderFloat("Filaments", &p.filaments, 0.0f, 3.0f);
			ImGui::SliderFloat("Filament sharpness", &p.filamentSharpness, 2.0f, 30.0f,
							   "%.0f");
		}
		else if (isShell)
		{
			ImGui::SliderFloat("Filaments", &p.filaments, 0.0f, 3.0f);
			ImGui::SetItemTooltip("The glow of the gas the shock has swept up");
			ImGui::SliderFloat("Sheet sharpness", &p.filamentSharpness, 20.0f, 200.0f,
							   "%.0f", ImGuiSliderFlags_Logarithmic);
			ImGui::SetItemTooltip(
				"How thin the shock's sheet is (its radius over its thickness): its "
				"folds seen edge on are the filaments");
		}
		else if (p.kind == NebulaKind::EmissionNebula)
		{
			ImGui::SliderFloat("Wisps", &p.filaments, 0.0f, 1.0f);
			ImGui::SetItemTooltip(
				"How much of the gas is drawn out into wisps rather than clumps");
			ImGui::SliderFloat("Wisp sharpness", &p.filamentSharpness, 1.0f, 12.0f,
							   "%.1f");
		}
		ImGui::SliderFloat("Stars", &p.starFieldBrightness, 0.0f, 10.0f, "%.2f");
		ImGui::SliderFloat("Resolution", &p.renderScale, 0.25f, 1.0f, "%.2f");
		ImGui::SetItemTooltip(
			"The fraction of the viewport's resolution the gas is raymarched at");

		if (ImGui::Button("Defaults"))
			p = GetNebulaPreset(nebulaType).parameters;
	}

	void Application::RenderStarControls()
	{
		if (!ImGui::CollapsingHeader("Stars", ImGuiTreeNodeFlags_DefaultOpen))
			return;

		StarSystemRenderer& renderer = *starSystemRenderer;
		const StarSystemPreset& system = renderer.GetSystem();
		ImGui::Checkbox("Show labels (L)", &showLabels);
		ImGui::SliderFloat("Brightness", &renderer.brightness, 1e-4f, 1e8f, "%.3g",
						   ImGuiSliderFlags_Logarithmic);
		ImGui::SetItemTooltip("The exposure: in visible light, stars' surfaces range "
							  "from millions of times fainter than the Sun's "
							  "(brown dwarfs, which give out almost all their light "
							  "in the infrared) to tens of times brighter "
							  "(blue stars and white dwarfs)");
		ImGui::SliderFloat("Bloom", &renderer.bloom, 0.0f, 2.0f);
		ImGui::SliderFloat("Time scale", &renderer.daysPerSecond, 0.001f, 10000.0f,
						   "%.3g days/s", ImGuiSliderFlags_Logarithmic);
		ImGui::Checkbox("Stylised stars", &renderer.stylised);
		ImGui::SetItemTooltip("Draws the stars (not brown dwarfs) as the solar "
							  "system draws the Sun: coloured by their temperatures "
							  "(the Sun is white), with coronas as a total eclipse "
							  "shows them. Off, they are drawn physically.");
		if (!renderer.stylised)
			ImGui::SliderFloat("Surface detail", &renderer.surfaceDetail, 0.0f, 1.5f);
		ImGui::SetItemTooltip(
			"The contrast of the granulation, spots and cloud bands. The Sun's "
			"granules are tiny: zoom in close to its surface to see them.");
		ImGui::SliderFloat("Point stars", &renderer.pointGain, 0.0f, 200.0f, "%.0f",
						   ImGuiSliderFlags_Logarithmic);
		ImGui::SetItemTooltip("Raises the light of stars too far away to see as "
							  "discs, so they show as points.\n"
							  "0 gives their true share of a pixel's light, which is "
							  "lost at an exposure for stars' surfaces.");
		ImGui::SliderFloat("Background stars", &renderer.starFieldBrightness, 0.0f,
						   10.0f, "%.2f");
		ImGui::TextDisabled("Day %.1f", renderer.GetTime());

		// The bodies and pairs, each to follow
		ImGui::SeparatorText("Follow");
		for (size_t node = 0; node < system.nodes.size(); node++)
		{
			const StarSystemNode& n = system.nodes[node];
			ImGui::PushID((int)node);
			const bool following = starFocus == node;
			if (ImGui::RadioButton("##Follow", following) && !following)
				starFocus = node;
			ImGui::SameLine();
			if (n.body >= 0)
			{
				const StellarBody& body = system.bodies[(size_t)n.body];
				ImGui::Text("%s", body.name.c_str());
				ImGui::SetItemTooltip(
					"%s\n%.0f K, %.3g solar radii (%.3g km), %.3g solar masses",
					body.description.c_str(), body.temperature, body.radius,
					body.radius * 695700.0, body.mass);
			}
			else
			{
				ImGui::Text("%s (centre of mass)", n.name.c_str());
				ImGui::SetItemTooltip("%.3g AU apart (%.3g solar radii), every %.4g days",
									  n.separation / SOLAR_RADII_PER_AU, n.separation,
									  n.period);
			}
			ImGui::PopID();
		}

		if (ImGui::Button("Defaults"))
			SetStarSystemType(starSystemType);
	}

	const char* Application::GetSceneName(const SceneMode mode)
	{
		constexpr const char* NAMES[] = { "Solar system", "Galaxy test",
										  "Black hole test", "Pulsar test",
										  "Nebula test", "Star test" };
		static_assert(std::size(NAMES) == (size_t)SceneMode::Count);
		return NAMES[(size_t)mode];
	}

	void Application::RenderDeveloperWindow()
	{
		if (!showDeveloper)
			return;
		const ImGuiViewport* viewport = ImGui::GetMainViewport();
		const float fontSize = ImGui::GetFontSize();
		ImGui::SetNextWindowPos(
			ImVec2(viewport->WorkPos.x + viewport->WorkSize.x - 2.0f * GetHudMargin(),
				   viewport->WorkPos.y + 4.0f * GetHudMargin() + ImGui::GetFrameHeight()),
			ImGuiCond_FirstUseEver, ImVec2(1.0f, 0.0f));
		ImGui::SetNextWindowSize(
			ImVec2(25.0f * fontSize, std::min(40.0f * fontSize, viewport->WorkSize.y * 0.8f)),
			ImGuiCond_FirstUseEver);
		ImGui::SetNextWindowBgAlpha(0.94f);
		if (!ImGui::Begin(ICON_DEVELOPER "  Developer###Developer", &showDeveloper,
						  ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoDocking))
		{
			ImGui::End();
			return;
		}

		// The scene, and its preset
		if (ImGui::CollapsingHeader("Scene", ImGuiTreeNodeFlags_DefaultOpen))
		{
			int mode = (int)sceneMode;
			const char* names[(size_t)SceneMode::Count];
			for (size_t i = 0; i < (size_t)SceneMode::Count; i++)
				names[i] = GetSceneName((SceneMode)i);
			if (ImGui::Combo("Scene##Mode", &mode, names, (int)SceneMode::Count))
				SetSceneMode((SceneMode)mode);
			ImGui::SetItemTooltip("The tests show only a galaxy, a black hole, a "
								  "pulsar, a nebula or stars, in place of the solar "
								  "system");
			if (sceneMode == SceneMode::Galaxy)
			{
				const GalaxyPreset& current = GetGalaxyPreset(galaxyType);
				if (ImGui::BeginCombo("Galaxy##Preset", current.name.c_str()))
				{
					for (size_t i = 0; i < (size_t)GalaxyType::Count; i++)
					{
						const GalaxyType type = (GalaxyType)i;
						const bool selected = type == galaxyType;
						if (ImGui::Selectable(GetGalaxyPreset(type).name.c_str(), selected) &&
							!selected)
							SetGalaxyType(type);
						if (selected)
							ImGui::SetItemDefaultFocus();
					}
					ImGui::EndCombo();
				}
			}
			if (sceneMode == SceneMode::Stars)
			{
				const StarSystemPreset& current = GetStarSystemPreset(starSystemType);
				if (ImGui::BeginCombo("Stars##Preset", current.name.c_str()))
				{
					for (size_t i = 0; i < (size_t)StarSystemType::Count; i++)
					{
						const StarSystemType type = (StarSystemType)i;
						const bool selected = type == starSystemType;
						if (ImGui::Selectable(GetStarSystemPreset(type).name.c_str(),
											  selected) &&
							!selected)
							SetStarSystemType(type);
						if (selected)
							ImGui::SetItemDefaultFocus();
					}
					ImGui::EndCombo();
				}
			}
			if (sceneMode == SceneMode::Nebula)
			{
				const NebulaPreset& current = GetNebulaPreset(nebulaType);
				if (ImGui::BeginCombo("Nebula##Preset", current.name.c_str()))
				{
					for (size_t i = 0; i < (size_t)NebulaType::Count; i++)
					{
						const NebulaType type = (NebulaType)i;
						const bool selected = type == nebulaType;
						if (ImGui::Selectable(GetNebulaPreset(type).name.c_str(), selected) &&
							!selected)
							SetNebulaType(type);
						if (selected)
							ImGui::SetItemDefaultFocus();
					}
					ImGui::EndCombo();
				}
			}
			int style = (int)polygonMode;
			const char* styles[] = { "Solid (1)", "Wireframe (2)", "Points (3)" };
			if (ImGui::Combo("Render style", &style, styles, 3))
				polygonMode = (DH::PolygonMode)style;
			ImGui::SetItemTooltip("How the solar system's bodies are drawn");
		}

		// The test scene's parameters
		if (sceneMode == SceneMode::Galaxy)
			RenderGalaxyControls();
		if (sceneMode == SceneMode::BlackHole || sceneMode == SceneMode::Pulsar)
			RenderCompactObjectControls();
		if (sceneMode == SceneMode::Nebula)
			RenderNebulaControls();
		if (sceneMode == SceneMode::Stars)
			RenderStarControls();

		if (ImGui::CollapsingHeader("Performance"))
			RenderPerformance();

		if (ImGui::CollapsingHeader("Camera"))
			RenderCameraReadout();

		if (ImGui::CollapsingHeader("Renderer"))
		{
			ImGui::Text("API: %s", mVersionStr.c_str());
			ImGui::Text("Vendor: %s", mVendorStr.c_str());
			ImGui::Text("Device: %s", mDeviceStr.c_str());
			ImGui::Text("Frame rate: %.0f fps (%.1f ms)", ImGui::GetIO().Framerate,
						ImGui::GetIO().DeltaTime * 1000.0f);
			ImGui::Text("Viewport: %zu x %zu", mViewportFramebuffer->GetWidth(),
						mViewportFramebuffer->GetHeight());
			ImGui::Checkbox("ImGui metrics", &showImGuiMetrics);

			// The precomputed atmospheres and compiled shaders, kept between runs:
			// emptied, they are made again at the next start
			const std::filesystem::path& cache = Atmosphere::GetCacheDirectory();
			if (cache.empty())
			{
				ImGui::TextDisabled("Atmosphere and shader caches: off");
			}
			else
			{
				ImGui::TextWrapped("Atmosphere and shader caches: %s",
								   cache.parent_path().string().c_str());
				const DH::PipelineCacheStats& pipelines =
					DH::GPUContext::Get()->GetPipelineCacheStats();
				ImGui::Text("Pipelines: %u loaded, %u compiled", pipelines.loaded,
							pipelines.compiled);
				if (ImGui::Button("Clear the caches"))
				{
					std::error_code error;
					std::filesystem::remove_all(cache, error);
					const bool cleared = DH::GPUContext::ClearPipelineCache() && !error;
					ShowToast(cleared ? "Cleared the caches: the atmospheres and shaders "
										"will be made again at the next start"
									  : "Couldn't clear all of the caches");
				}
			}
		}
		ImGui::End();
	}

	void Application::RenderCameraReadout()
	{
		const glm::dvec3 centre =
			cameraOrigin + glm::dvec3(camera.GetCentrePosition());
		if (sceneMode == SceneMode::Galaxy)
		{
			const glm::dvec3 kpc = centre / 1000.0;
			ImGui::Text("Centre (kpc): X=%.3f, Y=%.3f, Z=%.3f", kpc.x, kpc.y, kpc.z);
			ImGui::Text("Zoom: %.3g kpc", camera.GetZoom() / 1000.0f);
		}
		else if (sceneMode == SceneMode::Stars)
		{
			ImGui::Text("Centre (solar radii): X=%.4g, Y=%.4g, Z=%.4g", centre.x,
						centre.y, centre.z);
			ImGui::Text("Zoom: %.3g solar radii (%.3g AU)", camera.GetZoom(),
						camera.GetZoom() / SOLAR_RADII_PER_AU);
			if (starFocus.has_value())
				ImGui::Text(
					"Following %s",
					starSystemRenderer->GetSystem().nodes[*starFocus].name.c_str());
		}
		else if (sceneMode == SceneMode::Nebula)
		{
			ImGui::Text("Centre (pc): X=%.2f, Y=%.2f, Z=%.2f", centre.x, centre.y,
						centre.z);
			ImGui::Text("Zoom: %.3g pc", camera.GetZoom());
		}
		else if (sceneMode == SceneMode::BlackHole ||
				 sceneMode == SceneMode::Pulsar)
		{
			ImGui::Text("Centre (Schwarzschild radii): X=%.2f, Y=%.2f, Z=%.2f",
						centre.x, centre.y, centre.z);
			ImGui::Text("Zoom: %.3g Schwarzschild radii", camera.GetZoom());
		}
		else
		{
			const glm::dvec3 au = centre / Universe::AU_IN_UNITS;
			if (glm::length(au) < 1.0e5)
				ImGui::Text("Centre (AU): X=%.4f, Y=%.4f, Z=%.4f", au.x, au.y, au.z);
			else
				ImGui::Text(
					"Centre: %s from the Sun",
					FormatLength(glm::distance(centre, lightSource->GetPosition()))
						.c_str());
			ImGui::Text("Zoom: %.3g Earth radii (%s)", camera.GetZoom(),
						FormatLength(camera.GetZoom()).c_str());
			const glm::dvec3 universe = GetUniverseCentre();
			ImGui::Text("Universe centre (pc): %.4g, %.4g, %.4g", universe.x,
						universe.y, universe.z);
		}
		ImGui::Text("Pitch: %.1f, Yaw: %.1f", camera.GetPitch(), camera.GetYaw());
		if (ImGui::Button("Reset camera"))
		{
			if (sceneMode != SceneMode::SolarSystem)
			{
				const CameraState overview = GetTestOverview();
				camera = overview.camera;
				cameraOrigin = overview.origin;
				if (sceneMode == SceneMode::Stars)
					starFocus = (size_t)GetStarSystemPreset(starSystemType).focus;
			}
			else
			{
				GoToOverview();
			}
		}
	}
	void Application::RenderPerformance()
	{
		Profiler& profiler = GetProfiler();
		bool profiling = profiler.IsEnabled();
		const bool supported = DH::GPUContext::Get()->SupportsGPUTiming();
		if (ImGui::Checkbox("Profile", &profiling))
			profiler.SetEnabled(profiling);
		ImGui::SetItemTooltip("Times each part of the frame on the CPU and%s the GPU",
							  supported ? "" : " (not on this device)");
		ImGui::SameLine();
		ImGui::Checkbox("The solar system in parts", &profileSceneParts);
		ImGui::SetItemTooltip("Splits the solar system's render pass where its parts are drawn, so "
							  "each is timed on the GPU (costing a little itself)");
		if (universeRenderer != nullptr)
		{
			ImGui::Checkbox("Keep the Milky Way's glow", &universeRenderer->cacheMilkyWay);
			ImGui::SetItemTooltip("Draws the Milky Way's glow into a map of the sky while the camera "
								  "stays put in the galaxy, and looks it up rather than marching "
								  "its rays every frame");
		}
		const DisplaySettings& display = GetDisplaySettings();
		ImGui::Text("Adaptive quality: %s, ray marches at %.0f%% (step %d), GPU %.1f ms of %.1f ms",
					display.adaptiveQuality ? "on" : "off", adaptiveResolution.GetScale() * 100.0f,
					adaptiveResolution.GetStep(), adaptiveResolution.GetAverage(),
					1000.0 / std::max(GetFrameRateCap() > 0 ? std::min((double)GetFrameRateCap(), mWindow->GetRefreshRate())
															 : mWindow->GetRefreshRate(), 1.0));
		if (!profiling)
			return;
		ImGui::SameLine();
		if (ImGui::SmallButton("Reset"))
			profiler.Reset();
		ImGui::SameLine();
		if (ImGui::SmallButton("Copy CSV"))
			ImGui::SetClipboardText(profiler.ToCsv().c_str());

		const std::vector<float> times = profiler.GetFrameTimes();
		const Profiler::Stat& frame = profiler.GetCpuFrame();
		const Profiler::Stat& gpuFrame = profiler.GetGpuFrame();
		ImGui::Text("Frame %.2f ms (%.0f fps), 1%% low %.0f fps, worst %.1f ms", frame.average,
					frame.average > 0.0 ? 1000.0 / frame.average : 0.0, profiler.GetOnePercentLow(),
					frame.worst);
		if (!times.empty())
		{
			char overlay[32];
			std::snprintf(overlay, sizeof(overlay), "%.1f ms", times.back());
			ImGui::PlotLines("##FrameTimes", times.data(), (int)times.size(), 0, overlay, 0.0f,
							 std::max(33.4f, (float)frame.worst * 1.1f),
							 ImVec2(ImGui::GetContentRegionAvail().x, 4.0f * ImGui::GetFontSize()));
		}

		auto Table = [](const char* id, const Profiler::Stat& total,
						const std::vector<Profiler::Stat>& stats)
		{
			if (!ImGui::BeginTable(id, 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_SizingStretchProp))
				return;
			ImGui::TableSetupColumn("Part", ImGuiTableColumnFlags_WidthStretch, 3.0f);
			ImGui::TableSetupColumn("Average", ImGuiTableColumnFlags_WidthStretch, 1.0f);
			ImGui::TableSetupColumn("Worst", ImGuiTableColumnFlags_WidthStretch, 1.0f);
			ImGui::TableHeadersRow();
			auto Row = [](const Profiler::Stat& stat, const bool bold)
			{
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				if (bold)
					ImGui::TextUnformatted(stat.name.c_str());
				else
					ImGui::Text("  %s", stat.name.c_str());
				ImGui::TableNextColumn();
				ImGui::Text("%.2f ms", stat.average);
				ImGui::TableNextColumn();
				ImGui::TextDisabled("%.2f ms", stat.worst);
			};
			Row(total, true);
			double timed = 0.0;
			for (const Profiler::Stat& stat : stats)
			{
				Row(stat, false);
				timed += stat.average;
			}
			ImGui::TableNextRow();
			ImGui::TableNextColumn();
			ImGui::TextDisabled("  Other");
			ImGui::TableNextColumn();
			ImGui::TextDisabled("%.2f ms", std::max(total.average - timed, 0.0));
			ImGui::EndTable();
		};
		if (supported)
			Table("##Gpu", gpuFrame, profiler.GetGpu());
		ImGui::Spacing();
		Table("##Cpu", frame, profiler.GetCpu());
	}
} // namespace SV
