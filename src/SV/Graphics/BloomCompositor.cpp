#include "BloomCompositor.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

#include <glm/glm.hpp>

#include "Dahlia/Graphics/BindGroup.h"
#include "Dahlia/Graphics/CommandList.h"
#include "Dahlia/Graphics/Framebuffer.h"
#include "Dahlia/Graphics/GraphicsPipeline.h"
#include "Dahlia/Platform/GPUContext.h"
#include "DisplaySettings.hpp"
#include "ShaderSources.hpp"

namespace SV
{
	namespace
	{
		// Mirrors the push constants of Shaders/BloomDownsample.frag and BloomBlur.frag
		struct BloomPushConstants
		{
			glm::vec4 params; // xy = the offset between taps (source UV), zw = 1 / the target's size
		};

		// Mirrors the push constants of Shaders/BloomComposite.frag
		struct CompositePushConstants
		{
			glm::vec4 params; // x = exposure, y = bloom, zw = 1 / the target's size
			glm::vec4 blend;  // x = alpha, y = colour scale, z = tone map operator, w = 1 for auto exposure
			glm::vec4 levels; // xyz = each bloom level's weight, w = 1 to hide what is behind by the scene's alpha
			glm::vec4 tint;   // rgb = the bloom's colour
		};

		constexpr DH::Format HDR_FORMAT = DH::Format::RGBA16F;
		constexpr DH::Format DEPTH_FORMAT = DH::Format::D24S8;
		// Each bloom level is a quarter of the size (across and down) of the one above
		constexpr size_t BLOOM_REDUCTION = 4;
		// Each level is blurred (across then down) this many times, for a wider, softer glow. (The
		// blur's taps sit between pairs of texels to sample both, so spreading them out would skip
		// texels and leave a grid in the glow.)
		constexpr int BLUR_PASSES = 2;
		// Auto exposure eases towards the scene's brightness over about this long (s)
		constexpr float ADAPTATION_TIME = 0.6f;
	}

	DH::RenderTargetLayout BloomCompositor::GetSceneLayout()
	{
		DH::RenderTargetLayout layout;
		layout.colourFormats = { HDR_FORMAT };
		return layout;
	}

	DH::RenderTargetLayout BloomCompositor::GetDisplaySceneLayout()
	{
		DH::RenderTargetLayout layout = GetSceneLayout();
		layout.depthFormat = DEPTH_FORMAT;
		return layout;
	}

	BloomCompositor::BloomCompositor(const SceneContext& contextIn, const bool forDisplayIn) :
		context(contextIn),
		forDisplay(forDisplayIn)
	{
		// Set 0 of the bloom passes: their source
		textureLayout = DH::BindGroupLayout::Create({ { 0, DH::ShaderResourceType::CombinedTextureSampler, DH::ShaderStage::Fragment } });
		// Set 0 of the composite: the scene, the bloom levels and the metered luminance
		std::vector<DH::BindGroupLayoutEntry> compositeEntries;
		for (uint32_t binding = 0; binding <= BLOOM_LEVELS + 1; binding++)
			compositeEntries.push_back({ binding, DH::ShaderResourceType::CombinedTextureSampler, DH::ShaderStage::Fragment });
		compositeLayout = DH::BindGroupLayout::Create(compositeEntries);

		DH::GraphicsPipelineDesc bloomDesc;
		bloomDesc.vertexShader = Shaders::Create("Fullscreen.vert");
		bloomDesc.depth = { false, false, DH::CompareOp::Always };
		bloomDesc.blend = DH::BlendPreset::None;
		bloomDesc.targetLayout = GetSceneLayout();
		bloomDesc.bindGroupLayouts = { textureLayout };
		bloomDesc.pushConstantSize = sizeof(BloomPushConstants);
		bloomDesc.fragmentShader = Shaders::Create("BloomDownsample.frag");
		downsamplePipeline = DH::GraphicsPipeline::Create(bloomDesc);
		bloomDesc.fragmentShader = Shaders::Create("BloomBlur.frag");
		blurPipeline = DH::GraphicsPipeline::Create(bloomDesc);
		bloomDesc.fragmentShader = Shaders::Create("ExposureMeter.frag");
		bloomDesc.blend = DH::BlendPreset::Alpha;
		meterPipeline = DH::GraphicsPipeline::Create(bloomDesc);
		adapted = DH::Framebuffer::Create(DH::FramebufferSpecification{ 1, 1, 1, { DH::FramebufferAttachment(HDR_FORMAT) } });

		DH::GraphicsPipelineDesc compositeDesc;
		compositeDesc.vertexShader = Shaders::Create("Fullscreen.vert");
		compositeDesc.fragmentShader = Shaders::Create("BloomComposite.frag");
		compositeDesc.depth = { false, false, DH::CompareOp::Always };
		compositeDesc.targetLayout = context.targetLayout;
		compositeDesc.bindGroupLayouts = { compositeLayout };
		compositeDesc.pushConstantSize = sizeof(CompositePushConstants);
		for (const auto& [mode, blend] : { std::pair{ CompositeMode::Replace, DH::BlendPreset::None },
										   std::pair{ CompositeMode::Blend, DH::BlendPreset::Alpha },
										   std::pair{ CompositeMode::Add, DH::BlendPreset::AdditiveOne } })
		{
			compositeDesc.blend = blend;
			compositePipelines[(size_t)mode] = DH::GraphicsPipeline::Create(compositeDesc);
		}
		// Premultiplied
		compositeDesc.blend = DH::BlendState(DH::BlendFactor::One, DH::BlendFactor::OneMinusSrcAlpha);
		compositePipelines[(size_t)CompositeMode::Over] = DH::GraphicsPipeline::Create(compositeDesc);
	}

	BloomCompositor::~BloomCompositor() = default;

	DH::Framebuffer& BloomCompositor::GetSceneTarget(const size_t width, const size_t height, const float scaleIn)
	{
		const float scale = std::clamp(scaleIn, 0.1f, 1.0f);
		if (sceneTarget != nullptr && targetWidth == width && targetHeight == height && targetScale == scale)
			return *sceneTarget;
		// The previous targets may still be in use
		if (sceneTarget != nullptr)
			DH::GPUContext::Get()->WaitIdle();
		targetWidth = width;
		targetHeight = height;
		targetScale = scale;

		auto CreateTarget = [](const size_t w, const size_t h)
		{
			return DH::Framebuffer::Create(DH::FramebufferSpecification{ std::max<size_t>(w, 1), std::max<size_t>(h, 1), 1,
																		 { DH::FramebufferAttachment(HDR_FORMAT) } });
		};
		auto CreateGroup = [this](const sRef<DH::Framebuffer>& source)
		{
			return DH::BindGroup::Create(textureLayout, { DH::BindGroupEntry::TextureSampler(0, source->GetAttachmentTexture(0), context.clampSampler) });
		};

		const size_t sceneWidth = std::max<size_t>((size_t)std::ceil((float)width * scale), 1);
		const size_t sceneHeight = std::max<size_t>((size_t)std::ceil((float)height * scale), 1);
		sceneTarget = forDisplay ? DH::Framebuffer::Create(DH::FramebufferSpecification{
									   sceneWidth, sceneHeight, 1, { DH::FramebufferAttachment(HDR_FORMAT), DH::FramebufferAttachment(DEPTH_FORMAT) } })
								 : CreateTarget(sceneWidth, sceneHeight);
		sceneGroup = CreateGroup(sceneTarget);
		size_t levelWidth = sceneTarget->GetWidth(), levelHeight = sceneTarget->GetHeight();
		for (BloomLevel& level : bloomLevels)
		{
			levelWidth = std::max<size_t>((levelWidth + BLOOM_REDUCTION - 1) / BLOOM_REDUCTION, 1);
			levelHeight = std::max<size_t>((levelHeight + BLOOM_REDUCTION - 1) / BLOOM_REDUCTION, 1);
			level.result = CreateTarget(levelWidth, levelHeight);
			level.across = CreateTarget(levelWidth, levelHeight);
			level.resultGroup = CreateGroup(level.result);
			level.acrossGroup = CreateGroup(level.across);
		}

		compositeGroup = CreateCompositeGroup(sceneTarget);
		resolvedGroups = {};
		return *sceneTarget;
	}

	sRef<DH::BindGroup> BloomCompositor::CreateCompositeGroup(const sRef<DH::Framebuffer>& scene) const
	{
		std::vector<DH::BindGroupEntry> compositeEntries = { DH::BindGroupEntry::TextureSampler(0, scene->GetAttachmentTexture(0), context.clampSampler) };
		for (size_t i = 0; i < BLOOM_LEVELS; i++)
			compositeEntries.push_back(DH::BindGroupEntry::TextureSampler((uint32_t)i + 1, bloomLevels[i].result->GetAttachmentTexture(0), context.clampSampler));
		compositeEntries.push_back(DH::BindGroupEntry::TextureSampler((uint32_t)BLOOM_LEVELS + 1, adapted->GetAttachmentTexture(0), context.clampSampler));
		return DH::BindGroup::Create(compositeLayout, compositeEntries);
	}

	void BloomCompositor::Composite(DH::CommandList& cmd, DH::Framebuffer& target, const float exposure, const float bloom,
									const CompositeMode mode, const float opacity, const BloomShape& shape,
									const sRef<DH::Framebuffer>& resolved)
	{
		const DH::BindGroup* shown = compositeGroup.get();
		if (resolved != nullptr)
		{
			const auto found = std::find_if(resolvedGroups.begin(), resolvedGroups.end(), [&](const ResolvedGroup& g) { return g.image == resolved; });
			ResolvedGroup& entry = found != resolvedGroups.end() ? *found : resolvedGroups[nextResolved];
			if (found == resolvedGroups.end())
			{
				// (The image it was for may still be drawing)
				if (entry.group != nullptr)
					DH::GPUContext::Get()->WaitIdle();
				entry = { resolved, CreateCompositeGroup(resolved) };
				nextResolved = 1 - nextResolved;
			}
			shown = entry.group.get();
		}

		DH::RenderPassDesc pass;
		pass.clearColour = glm::vec4(0.0f);
		pass.depthLoadOp = DH::LoadOp::DontCare;

		// The bloom: each level from the one above, blurred across then down
		auto Pass = [&](DH::Framebuffer& passTarget, DH::GraphicsPipeline& pipeline, DH::BindGroup& source, const glm::vec2 offset)
		{
			pass.target = &passTarget;
			cmd.BeginRenderPass(pass);
			cmd.BindPipeline(pipeline);
			cmd.BindGroup(0, source);
			cmd.PushConstants(BloomPushConstants{ glm::vec4(offset, 1.0f / (float)passTarget.GetWidth(), 1.0f / (float)passTarget.GetHeight()) });
			cmd.Draw(3);
			cmd.EndRenderPass();
		};
		DH::Framebuffer* source = sceneTarget.get();
		DH::BindGroup* sourceGroup = sceneGroup.get();
		// (Not needed with no bloom and nothing to meter)
		const bool blooms = bloom > 0.0f || (GetDisplaySettings().autoExposure && !forDisplay);
		for (BloomLevel& level : bloomLevels)
		{
			if (!blooms)
				break;
			Pass(*level.result, *downsamplePipeline, *sourceGroup, 1.0f / glm::vec2((float)source->GetWidth(), (float)source->GetHeight()));
			const glm::vec2 texel = 1.0f / glm::vec2((float)level.result->GetWidth(), (float)level.result->GetHeight());
			for (int blur = 0; blur < BLUR_PASSES; blur++)
			{
				Pass(*level.across, *blurPipeline, *level.resultGroup, glm::vec2(texel.x, 0.0f));
				Pass(*level.result, *blurPipeline, *level.acrossGroup, glm::vec2(0.0f, texel.y));
			}
			source = level.result.get();
			sourceGroup = level.resultGroup.get();
		}

		// Its brightness, metered for auto exposure (eased towards each frame's)
		const DisplaySettings& display = GetDisplaySettings();
		if (display.autoExposure && !forDisplay)
		{
			const auto now = std::chrono::steady_clock::now();
			const float elapsed = std::clamp(std::chrono::duration<float>(now - lastMetered).count(), 0.0f, 0.5f);
			lastMetered = now;
			const float rate = adaptedValid ? 1.0f - std::exp(-elapsed / ADAPTATION_TIME) : 1.0f;
			adaptedValid = true;
			pass.target = adapted.get();
			pass.colourLoadOp = DH::LoadOp::Load;
			cmd.BeginRenderPass(pass);
			cmd.BindPipeline(*meterPipeline);
			cmd.BindGroup(0, *bloomLevels.back().resultGroup);
			cmd.PushConstants(BloomPushConstants{ glm::vec4(rate, 0.0f, 1.0f, 1.0f) });
			cmd.Draw(3);
			cmd.EndRenderPass();
			pass.colourLoadOp = DH::LoadOp::Clear;
		}
		else
			adaptedValid = false;

		// The scene and its bloom, tone mapped into the target
		pass.target = &target;
		pass.clearColour = { 0.0f, 0.0f, 0.0f, 1.0f };
		pass.colourLoadOp = mode == CompositeMode::Replace ? DH::LoadOp::Clear : DH::LoadOp::Load;
		pass.depthLoadOp = DH::LoadOp::Clear;
		cmd.BeginRenderPass(pass);
		cmd.BindPipeline(*compositePipelines[(size_t)mode]);
		cmd.BindGroup(0, *shown);
		glm::vec4 output = mode == CompositeMode::Blend ? glm::vec4(opacity, 1.0f, 0.0f, 0.0f)
						   : mode == CompositeMode::Add || mode == CompositeMode::Over ? glm::vec4(opacity, opacity, 0.0f, 0.0f)
														: glm::vec4(1.0f, 1.0f, 0.0f, 0.0f);
		output.z = forDisplay ? (float)display.toneMap : -1.0f;
		output.w = display.autoExposure && !forDisplay ? 1.0f : 0.0f;
		cmd.PushConstants(CompositePushConstants{ glm::vec4(exposure, bloom, 1.0f / (float)target.GetWidth(), 1.0f / (float)target.GetHeight()), output,
														glm::vec4(shape.weights, mode == CompositeMode::Over ? 1.0f : 0.0f), glm::vec4(shape.tint, 0.0f) });
		cmd.Draw(3);
		cmd.EndRenderPass();
	}
}
