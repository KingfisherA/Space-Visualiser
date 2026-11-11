#pragma once
#include <array>
#include <chrono>
#include <cstddef>

#include <glm/glm.hpp>

#include "Dahlia/Graphics/GraphicsTypes.h"
#include "Dahlia/Utilities/Memory.h"
#include "SV/Graphics/SceneContext.hpp"

namespace DH
{
	class CommandList;
	class Framebuffer;
	class GraphicsPipeline;
}

namespace SV
{
	// How the composite meets what is already in the target
	enum class CompositeMode
	{
		Replace, // Overwrites it
		Blend,   // Fades over it (by the opacity)
		Add      // Adds to it (times the opacity), for light over a scene
	};

	// The bloom's shape: how much each of its levels (narrowest first) adds, and its colour
	struct BloomShape
	{
		glm::vec3 weights{ 0.5f, 0.3f, 0.2f };
		glm::vec3 tint{ 1.0f };
	};

	// The last stage of the test scenes: they render HDR radiance into its scene target, which it
	// blooms (downsampled and blurred at three scales, each wider) and tone maps into a viewport
	// framebuffer (with the operator and auto exposure of the DisplaySettings). For auto exposure it
	// meters the scene's log-average luminance from its widest bloom level into a 1x1 target, eased
	// towards each frame's (as eyes adapt), which the tone map reads back on the GPU.
	class BloomCompositor
	{
	public:
		explicit BloomCompositor(const SceneContext& context);
		~BloomCompositor();

		// The attachments of the scene target, for the pipelines drawing into it
		[[nodiscard]] static DH::RenderTargetLayout GetSceneLayout();

		// The scene target for a viewport of this size, at `scale` (0.25 to 1) of its resolution.
		// It (and the bloom) is recreated when either changes.
		[[nodiscard]] DH::Framebuffer& GetSceneTarget(size_t width, size_t height, float scale);

		// Outside a render pass, after the scene target has been rendered; ends with `target`
		// rendered. `bloom` is the bloom's brightness relative to the scene's.
		void Composite(DH::CommandList& cmd, DH::Framebuffer& target, float exposure, float bloom,
					   CompositeMode mode = CompositeMode::Replace, float opacity = 1.0f, const BloomShape& shape = {});

	private:
		static constexpr size_t BLOOM_LEVELS = 3;

		// A level of the bloom: blurred across into `across`, then down back into `result`
		struct BloomLevel
		{
			sRef<DH::Framebuffer> result;
			sRef<DH::Framebuffer> across;
			sRef<DH::BindGroup> resultGroup;
			sRef<DH::BindGroup> acrossGroup;
		};

		SceneContext context;

		sRef<DH::Framebuffer> sceneTarget;
		size_t targetWidth = 0;
		size_t targetHeight = 0;
		float targetScale = 0.0f;
		sRef<DH::BindGroupLayout> textureLayout;
		sRef<DH::BindGroup> sceneGroup;
		std::array<BloomLevel, BLOOM_LEVELS> bloomLevels;
		sRef<DH::BindGroupLayout> compositeLayout;
		sRef<DH::BindGroup> compositeGroup;

		// The metered luminance, and how long ago it was last metered
		sRef<DH::Framebuffer> adapted;
		bool adaptedValid = false;
		std::chrono::steady_clock::time_point lastMetered;
		sRef<DH::GraphicsPipeline> meterPipeline;

		sRef<DH::GraphicsPipeline> downsamplePipeline;
		sRef<DH::GraphicsPipeline> blurPipeline;
		std::array<sRef<DH::GraphicsPipeline>, 3> compositePipelines; // By CompositeMode
	};
}
