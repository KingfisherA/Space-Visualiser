#include "TemporalAccumulator.hpp"

#include <algorithm>
#include <cmath>

#include "Dahlia/Graphics/BindGroup.h"
#include "Dahlia/Graphics/Buffer.h"
#include "Dahlia/Graphics/CommandList.h"
#include "Dahlia/Graphics/Framebuffer.h"
#include "Dahlia/Graphics/GraphicsPipeline.h"
#include "Dahlia/Platform/GPUContext.h"
#include "ShaderSources.hpp"

namespace SV
{
	namespace
	{
		// Mirrors TemporalUniforms in Shaders/Temporal.frag (std140)
		struct TemporalUniforms
		{
			glm::mat4 view;
			glm::mat4 previousView;
			glm::vec4 position;         // xyz = the camera (from the scene's origin), w = the scene's radius
			glm::vec4 previousPosition;
			glm::vec4 projection;       // xy = the projection's scales, zw = the last frame's
			glm::vec4 sizes;            // xy = the scene's size in pixels, zw = the image's
			glm::vec4 blend;            // xy = the jitter (scene pixels), z = this frame's share, w = reprojection
		};

		// The least share a new frame has of the image: while the camera holds still, and while it moves
		constexpr float STILL_SHARE = 0.03f;
		constexpr float MOVING_SHARE = 0.12f;

		// The Halton sequence: evenly spread points in [0, 1)
		float Halton(unsigned int index, const unsigned int base)
		{
			float result = 0.0f, fraction = 1.0f;
			while (index > 0)
			{
				fraction /= (float)base;
				result += fraction * (float)(index % base);
				index /= base;
			}
			return result;
		}

		bool Differs(const glm::mat4& a, const glm::mat4& b, const float tolerance)
		{
			for (int i = 0; i < 4; i++)
			{
				if (glm::any(glm::greaterThan(glm::abs(a[i] - b[i]), glm::vec4(tolerance))))
					return true;
			}
			return false;
		}
	}

	TemporalAccumulator::TemporalAccumulator(const SceneContext& contextIn) :
		context(contextIn)
	{
		const TemporalUniforms uniforms{};
		uniformBuffer = DH::Buffer::Create({ sizeof(TemporalUniforms), DH::BufferUsage::Uniform, DH::BufferMemory::Dynamic }, &uniforms);
		layout = DH::BindGroupLayout::Create({
			{ 0, DH::ShaderResourceType::UniformBuffer, DH::ShaderStage::AllGraphics },
			{ 1, DH::ShaderResourceType::CombinedTextureSampler, DH::ShaderStage::Fragment },
			{ 2, DH::ShaderResourceType::CombinedTextureSampler, DH::ShaderStage::Fragment } });
		DH::GraphicsPipelineDesc desc;
		desc.vertexShader = Shaders::Create("GalaxyGlow.vert"); // A full screen triangle with each pixel's NDC
		desc.fragmentShader = Shaders::Create("Temporal.frag");
		desc.depth = { false, false, DH::CompareOp::Always };
		desc.blend = DH::BlendPreset::None;
		desc.targetLayout.colourFormats = { DH::Format::RGBA16F };
		desc.bindGroupLayouts = { layout };
		pipeline = DH::GraphicsPipeline::Create(desc);
	}

	TemporalAccumulator::~TemporalAccumulator() = default;

	glm::vec4 TemporalAccumulator::Begin(const FrameUniforms& frame, const glm::vec3& centre, const Reprojection reprojection)
	{
		previous = camera;
		camera.position = glm::vec3(frame.cameraPosition) - centre;
		// (Only the turn: positions are from the scene's origin)
		camera.view = glm::mat4(glm::mat3(frame.view));
		camera.projection = frame.projection;
		mode = reprojection;
		const float distance = std::max(glm::length(camera.position), 1e-12f);
		still = glm::distance(camera.position, previous.position) < 1e-5f * distance && !Differs(camera.view, previous.view, 1e-6f) &&
				std::abs(camera.projection[1][1] - previous.projection[1][1]) < 1e-6f &&
				std::abs(camera.projection[0][0] - previous.projection[0][0]) < 1e-6f;
		if (!still && mode == Reprojection::Still)
			accumulated = 0;
		// A camera that has jumped shows something else
		if (glm::distance(camera.position, previous.position) > 0.5f * distance)
			accumulated = 0;

		frameNumber++;
		const unsigned int index = frameNumber % 64u + 1u;
		// (Moving, with no history to add to, a jitter would only shake the image)
		jitter = !still && mode == Reprojection::Still
					 ? glm::vec4(0.0f)
					 : glm::vec4(Halton(index, 2) - 0.5f, Halton(index, 3) - 0.5f, (float)(frameNumber % 1024u), 0.0f);
		return jitter;
	}

	const sRef<DH::Framebuffer>& TemporalAccumulator::Resolve(DH::CommandList& cmd, const sRef<DH::Framebuffer>& scene, const size_t width,
															  const size_t height, const float radius)
	{
		const bool resized = history[0] == nullptr || history[0]->GetWidth() != width || history[0]->GetHeight() != height;
		if (resized || source != scene)
		{
			// The previous targets may still be in use
			if (history[0] != nullptr)
				DH::GPUContext::Get()->WaitIdle();
			if (resized)
			{
				for (sRef<DH::Framebuffer>& image : history)
				{
					image = DH::Framebuffer::Create(DH::FramebufferSpecification{ std::max<size_t>(width, 1), std::max<size_t>(height, 1), 1,
																				  { DH::FramebufferAttachment(DH::Format::RGBA16F) } });
				}
				accumulated = 0;
			}
			source = scene;
			for (size_t i = 0; i < history.size(); i++)
			{
				groups[i] = DH::BindGroup::Create(layout, {
					DH::BindGroupEntry::UniformBuffer(0, uniformBuffer),
					DH::BindGroupEntry::TextureSampler(1, scene->GetAttachmentTexture(0), context.clampSampler),
					DH::BindGroupEntry::TextureSampler(2, history[i]->GetAttachmentTexture(0), context.clampSampler) });
			}
		}

		const float share = std::max(1.0f / (float)(accumulated + 1), still ? STILL_SHARE : MOVING_SHARE);
		accumulated = std::min(accumulated + 1, 1000);
		const TemporalUniforms uniforms{
			camera.view, previous.view,
			glm::vec4(camera.position, radius), glm::vec4(previous.position, 0.0f),
			glm::vec4(camera.projection[0][0], camera.projection[1][1], previous.projection[0][0], previous.projection[1][1]),
			glm::vec4((float)scene->GetWidth(), (float)scene->GetHeight(), (float)width, (float)height),
			glm::vec4(jitter.x, jitter.y, share, still ? (float)Reprojection::Still : (float)mode)
		};
		uniformBuffer->Update(&uniforms, sizeof(uniforms));

		const size_t next = 1 - latest;
		DH::RenderPassDesc pass;
		pass.target = history[next].get();
		pass.colourLoadOp = DH::LoadOp::DontCare;
		pass.depthLoadOp = DH::LoadOp::DontCare;
		cmd.BeginRenderPass(pass);
		cmd.BindPipeline(*pipeline);
		cmd.BindGroup(0, *groups[latest]);
		cmd.Draw(3);
		cmd.EndRenderPass();
		latest = next;
		return history[latest];
	}
}
