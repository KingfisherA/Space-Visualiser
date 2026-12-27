#include "ShaderSources.hpp"

#include <cstdint>
#include <span>
#include <stdexcept>
#include <string>
#include <unordered_map>

// Each .inc is generated from Shaders/ by dahlia_compile_shaders (see Projects/cmake/SV.cmake)
namespace
{
	const uint32_t kGridVert[] =
#include "Grid.vert.inc"
		;
	const uint32_t kGridFrag[] =
#include "Grid.frag.inc"
		;
	const uint32_t kStarVert[] =
#include "Star.vert.inc"
		;
	const uint32_t kStarFrag[] =
#include "Star.frag.inc"
		;
	const uint32_t kCoronaVert[] =
#include "Corona.vert.inc"
		;
	const uint32_t kCoronaFrag[] =
#include "Corona.frag.inc"
		;
	const uint32_t kFlareVert[] =
#include "Flare.vert.inc"
		;
	const uint32_t kFlareFrag[] =
#include "Flare.frag.inc"
		;
	const uint32_t kRingsVert[] =
#include "Rings.vert.inc"
		;
	const uint32_t kRingsFrag[] =
#include "Rings.frag.inc"
		;
	const uint32_t kPlanetVert[] =
#include "Planet.vert.inc"
		;
	const uint32_t kPlanetFrag[] =
#include "Planet.frag.inc"
		;
	const uint32_t kJupiterWindFrag[] =
#include "JupiterWind.frag.inc"
		;
	const uint32_t kJupiterStepFrag[] =
#include "JupiterStep.frag.inc"
		;
	const uint32_t kJupiterColourFrag[] =
#include "JupiterColour.frag.inc"
		;
	const uint32_t kJupiterDownsampleFrag[] =
#include "JupiterDownsample.frag.inc"
		;
	const uint32_t kGalaxyGlowVert[] =
#include "GalaxyGlow.vert.inc"
		;
	const uint32_t kGalaxyGlowFrag[] =
#include "GalaxyGlow.frag.inc"
		;
	const uint32_t kGalaxyGlowSkyFrag[] =
#include "GalaxyGlowSky.frag.inc"
		;
	const uint32_t kGalaxyGlowCachedFrag[] =
#include "GalaxyGlowCached.frag.inc"
		;
	const uint32_t kGalaxyStarsVert[] =
#include "GalaxyStars.vert.inc"
		;
	const uint32_t kGalaxyStarsFrag[] =
#include "GalaxyStars.frag.inc"
		;
	const uint32_t kGalaxyStarsExtinctionFrag[] =
#include "GalaxyStarsExtinction.frag.inc"
		;
	const uint32_t kGalaxyCompositeFrag[] =
#include "GalaxyComposite.frag.inc"
		;
	const uint32_t kCompactObjectFrag[] =
#include "CompactObject.frag.inc"
		;
	const uint32_t kSkyBakeFrag[] =
#include "SkyBake.frag.inc"
		;
	const uint32_t kNebulaFrag[] =
#include "Nebula.frag.inc"
		;
	const uint32_t kNebulaLightFrag[] =
#include "NebulaLight.frag.inc"
		;
	const uint32_t kStarSystemFrag[] =
#include "StarSystem.frag.inc"
		;
	const uint32_t kBloomCompositeFrag[] =
#include "BloomComposite.frag.inc"
		;
	const uint32_t kBloomDownsampleFrag[] =
#include "BloomDownsample.frag.inc"
		;
	const uint32_t kBloomBlurFrag[] =
#include "BloomBlur.frag.inc"
		;
	const uint32_t kUniversePointsVert[] =
#include "UniversePoints.vert.inc"
		;
	const uint32_t kUniversePointsFrag[] =
#include "UniversePoints.frag.inc"
		;
	const uint32_t kUniverseSpritesVert[] =
#include "UniverseSprites.vert.inc"
		;
	const uint32_t kUniverseSpritesFrag[] =
#include "UniverseSprites.frag.inc"
		;
	const uint32_t kOrbitVert[] =
#include "Orbit.vert.inc"
		;
	const uint32_t kOrbitFrag[] =
#include "Orbit.frag.inc"
		;
	const uint32_t kTrajectoryVert[] =
#include "Trajectory.vert.inc"
		;
	const uint32_t kTrajectoryFrag[] =
#include "Trajectory.frag.inc"
		;
	const uint32_t kTrajectoryNearVert[] =
#include "TrajectoryNear.vert.inc"
		;
	const uint32_t kSmallBodiesVert[] =
#include "SmallBodies.vert.inc"
		;
	const uint32_t kSmallBodiesFrag[] =
#include "SmallBodies.frag.inc"
		;
	const uint32_t kCometVert[] =
#include "Comet.vert.inc"
		;
	const uint32_t kCometFrag[] =
#include "Comet.frag.inc"
		;
	const uint32_t kCometNucleusFrag[] =
#include "CometNucleus.frag.inc"
		;
	const uint32_t kUniverseClustersVert[] =
#include "UniverseClusters.vert.inc"
		;
	const uint32_t kUniverseClustersFrag[] =
#include "UniverseClusters.frag.inc"
		;
	const uint32_t kClusterStarsVert[] =
#include "ClusterStars.vert.inc"
		;
	const uint32_t kSkyLinesVert[] =
#include "SkyLines.vert.inc"
		;
	const uint32_t kSkyLinesFrag[] =
#include "SkyLines.frag.inc"
		;
	const uint32_t kExposureMeterFrag[] =
#include "ExposureMeter.frag.inc"
		;
	const uint32_t kTemporalFrag[] =
#include "Temporal.frag.inc"
		;
	const uint32_t kExoplanetVert[] =
#include "Exoplanet.vert.inc"
		;
	const uint32_t kExoplanetFrag[] =
#include "Exoplanet.frag.inc"
		;
	const uint32_t kFullscreenVert[] =
#include "Fullscreen.vert.inc"
		;
	const uint32_t kTransmittanceFrag[] =
#include "Transmittance.frag.inc"
		;
	const uint32_t kDirectIrradianceFrag[] =
#include "DirectIrradiance.frag.inc"
		;
	const uint32_t kSingleScatteringFrag[] =
#include "SingleScattering.frag.inc"
		;
	const uint32_t kScatteringDensityFrag[] =
#include "ScatteringDensity.frag.inc"
		;
	const uint32_t kIndirectIrradianceFrag[] =
#include "IndirectIrradiance.frag.inc"
		;
	const uint32_t kMultipleScatteringFrag[] =
#include "MultipleScattering.frag.inc"
		;

	const std::unordered_map<std::string_view, std::span<const uint32_t>> kShaders = {
		{ "Grid.vert", kGridVert },
		{ "Grid.frag", kGridFrag },
		{ "Star.vert", kStarVert },
		{ "Star.frag", kStarFrag },
		{ "Corona.vert", kCoronaVert },
		{ "Corona.frag", kCoronaFrag },
		{ "Flare.vert", kFlareVert },
		{ "Flare.frag", kFlareFrag },
		{ "Rings.vert", kRingsVert },
		{ "Rings.frag", kRingsFrag },
		{ "Planet.vert", kPlanetVert },
		{ "Planet.frag", kPlanetFrag },
		{ "JupiterWind.frag", kJupiterWindFrag },
		{ "JupiterStep.frag", kJupiterStepFrag },
		{ "JupiterColour.frag", kJupiterColourFrag },
		{ "JupiterDownsample.frag", kJupiterDownsampleFrag },
		{ "GalaxyGlow.vert", kGalaxyGlowVert },
		{ "GalaxyGlow.frag", kGalaxyGlowFrag },
		{ "GalaxyGlowSky.frag", kGalaxyGlowSkyFrag },
		{ "GalaxyGlowCached.frag", kGalaxyGlowCachedFrag },
		{ "GalaxyStars.vert", kGalaxyStarsVert },
		{ "GalaxyStars.frag", kGalaxyStarsFrag },
		{ "GalaxyStarsExtinction.frag", kGalaxyStarsExtinctionFrag },
		{ "GalaxyComposite.frag", kGalaxyCompositeFrag },
		{ "CompactObject.frag", kCompactObjectFrag },
		{ "SkyBake.frag", kSkyBakeFrag },
		{ "Nebula.frag", kNebulaFrag },
		{ "NebulaLight.frag", kNebulaLightFrag },
		{ "StarSystem.frag", kStarSystemFrag },
		{ "BloomComposite.frag", kBloomCompositeFrag },
		{ "BloomDownsample.frag", kBloomDownsampleFrag },
		{ "BloomBlur.frag", kBloomBlurFrag },
		{ "UniversePoints.vert", kUniversePointsVert },
		{ "UniversePoints.frag", kUniversePointsFrag },
		{ "UniverseSprites.vert", kUniverseSpritesVert },
		{ "UniverseSprites.frag", kUniverseSpritesFrag },
		{ "Orbit.vert", kOrbitVert },
		{ "Orbit.frag", kOrbitFrag },
		{ "Trajectory.vert", kTrajectoryVert },
		{ "Trajectory.frag", kTrajectoryFrag },
		{ "TrajectoryNear.vert", kTrajectoryNearVert },
		{ "SmallBodies.vert", kSmallBodiesVert },
		{ "SmallBodies.frag", kSmallBodiesFrag },
		{ "Comet.vert", kCometVert },
		{ "Comet.frag", kCometFrag },
		{ "CometNucleus.frag", kCometNucleusFrag },
		{ "UniverseClusters.vert", kUniverseClustersVert },
		{ "UniverseClusters.frag", kUniverseClustersFrag },
		{ "ClusterStars.vert", kClusterStarsVert },
		{ "SkyLines.vert", kSkyLinesVert },
		{ "SkyLines.frag", kSkyLinesFrag },
		{ "ExposureMeter.frag", kExposureMeterFrag },
		{ "Temporal.frag", kTemporalFrag },
		{ "Exoplanet.vert", kExoplanetVert },
		{ "Exoplanet.frag", kExoplanetFrag },
		{ "Fullscreen.vert", kFullscreenVert },
		{ "Transmittance.frag", kTransmittanceFrag },
		{ "DirectIrradiance.frag", kDirectIrradianceFrag },
		{ "SingleScattering.frag", kSingleScatteringFrag },
		{ "ScatteringDensity.frag", kScatteringDensityFrag },
		{ "IndirectIrradiance.frag", kIndirectIrradianceFrag },
		{ "MultipleScattering.frag", kMultipleScatteringFrag },
	};
}

namespace SV::Shaders
{
	std::span<const uint32_t> GetSpirv(const std::string_view name)
	{
		const auto it = kShaders.find(name);
		if (it == kShaders.end())
			throw std::invalid_argument("Unknown shader: " + std::string(name));
		return it->second;
	}

	sRef<DH::ShaderModule> Create(const std::string_view name)
	{
		const DH::ShaderStage stage = name.ends_with(".vert") ? DH::ShaderStage::Vertex : DH::ShaderStage::Fragment;
		return DH::ShaderModule::Create(stage, GetSpirv(name));
	}
}
