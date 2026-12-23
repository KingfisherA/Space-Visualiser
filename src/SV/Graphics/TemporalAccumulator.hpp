#pragma once
#include <array>
#include <cstddef>

#include <glm/glm.hpp>

#include "Dahlia/Utilities/Memory.h"
#include "SV/Graphics/SceneContext.hpp"

namespace DH
{
	class Buffer;
	class CommandList;
	class Framebuffer;
	class GraphicsPipeline;
}

namespace SV
{
	// How the accumulator finds where what a pixel shows was in the last frame
	enum class Reprojection
	{
		Still,  // It doesn't: frames only add up while the camera holds still (lensed scenes, sharp surfaces)
		Volume, // A cloud about the origin: at the ray's nearest point to its centre
		Disc,   // A thin disc about the origin in the XZ plane: where the ray crosses it, if it does
	};

	// Adds a ray-marched scene's frames up over time into an image at the viewport's full
	// resolution. Each frame is drawn at a lower resolution with its rays moved a little (the
	// jitter Begin returns) and its steps offset differently, so over a few frames the samples fill
	// in the detail between them, and the steps' noise averages out. What has moved is found by
	// reprojecting with the last frame's camera, and what has changed by keeping the history within
	// the range of the new frame's nearby pixels (Shaders/Temporal.frag).
	class TemporalAccumulator
	{
	public:
		explicit TemporalAccumulator(const SceneContext& context);
		~TemporalAccumulator();

		// Before the scene is drawn: `frame` holds the camera (as the scene's frame uniforms) and
		// `centre` where the scene's origin is in the same coordinates. Returns the jitter for the
		// scene's shader (Shaders/Include/Temporal.glsl): xy in its pixels, z the frame's number.
		[[nodiscard]] glm::vec4 Begin(const FrameUniforms& frame, const glm::vec3& centre, Reprojection reprojection);

		// Outside a render pass, once the scene is drawn into `scene` (RGBA16F): the image so far,
		// at this size. `radius` is the scene's (to reproject it).
		[[nodiscard]] const sRef<DH::Framebuffer>& Resolve(DH::CommandList& cmd, const sRef<DH::Framebuffer>& scene, size_t width, size_t height,
														   float radius);

	private:
		SceneContext context;
		sRef<DH::Buffer> uniformBuffer;
		sRef<DH::BindGroupLayout> layout;
		sRef<DH::GraphicsPipeline> pipeline;
		// The image so far and the one before, swapped each frame
		std::array<sRef<DH::Framebuffer>, 2> history;
		std::array<sRef<DH::BindGroup>, 2> groups; // Reading history[i] and the scene
		sRef<DH::Framebuffer> source;
		size_t latest = 0;

		struct Camera
		{
			glm::vec3 position{ 0.0f }; // From the scene's origin
			glm::mat4 view{ 1.0f };
			glm::mat4 projection{ 1.0f };
		};
		Camera camera, previous;
		Reprojection mode = Reprojection::Still;
		glm::vec4 jitter{ 0.0f };
		unsigned int frameNumber = 0;
		int accumulated = 0; // Frames in the history (0 to start again)
		bool still = false;
	};
}
