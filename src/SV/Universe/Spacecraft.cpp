#include "Spacecraft.hpp"

#include <algorithm>
#include <cmath>

#include "Dahlia/Graphics/Buffer.h"
#include "Dahlia/Graphics/CommandList.h"
#include "Dahlia/Graphics/GraphicsPipeline.h"
#include "SV/Graphics/DisplaySettings.hpp"
#include "SV/Graphics/ShaderSources.hpp"
#include "SV/Universe/Coordinates.hpp"
#include "SV/Universe/PlanetarySystem.hpp"
#include "SV/Universe/SolarSystem.hpp"

namespace SV
{
	namespace
	{
		constexpr double METRES_PER_AU = 149597870700.0;
		constexpr double SECONDS_PER_DAY = 86400.0;

		// The path is drawn as straight segments, each within this of the interpolated path at its
		// middle (so far from the spacecraft its line runs through the path's turns)
		constexpr double SEGMENT_TOLERANCE_AU = 50.0 / 149597870.7;
		constexpr int MAX_SEGMENTS_PER_SAMPLE = 4096;
		// Each chunk of a path spans at most this many vertices and this far from its origin, so its
		// float vertices are within a few km of the path
		constexpr size_t CHUNK_VERTICES = 1024;
		constexpr double CHUNK_EXTENT_AU = 1.0;
		// The stretch drawn exactly around each spacecraft: this many points (mirrors POINTS in
		// Shaders/TrajectoryNear.vert), reaching this many times the camera's distance from it, and
		// at least this far (world units), either way (within the span of samples it is in)
		constexpr uint32_t NEAR_POINTS = 129;
		constexpr double NEAR_REACH = 4.0;
		constexpr double NEAR_MIN_UNITS = 30.0;

		// Mirrors the push constants in Shaders/Include/TrajectoryPushConstants.glsl
		struct TrajectoryPushConstants
		{
			glm::vec4 origin; // xyz = the chunk's origin, or the spacecraft (render coordinates), w = now
			glm::vec4 colour; // rgb, a = opacity
			glm::vec4 fade;   // x = days the trail fades over, y = the opacity ahead, zw = ages not drawn
			glm::vec4 c1{ 0.0f }, c2{ 0.0f }, c3{ 0.0f }; // The near stretch's cubic (and its range in w)
		};

		const glm::vec3 PATH_COLOUR(0.55f, 0.95f, 0.75f);
		constexpr float PATH_OPACITY = 0.6f;
		constexpr float TRAIL_DAYS = 3.0f * 365.25f;
		constexpr float AHEAD_OPACITY = 0.18f;

		// Position (AU) at a time between two samples
		glm::dvec3 Hermite(const Universe::SpacecraftSample& a, const Universe::SpacecraftSample& b, const double days, glm::dvec3* velocity)
		{
			const double h = b.days - a.days;
			const double s = (days - a.days) / h;
			const glm::dvec3 p0(a.x, a.y, a.z), p1(b.x, b.y, b.z);
			const glm::dvec3 m0 = glm::dvec3(a.vx, a.vy, a.vz) * h, m1 = glm::dvec3(b.vx, b.vy, b.vz) * h;
			const double s2 = s * s, s3 = s2 * s;
			if (velocity != nullptr)
			{
				*velocity = ((6.0 * s2 - 6.0 * s) * p0 + (3.0 * s2 - 4.0 * s + 1.0) * m0 + (-6.0 * s2 + 6.0 * s) * p1 +
							 (3.0 * s2 - 2.0 * s) * m1) / h;
			}
			return (2.0 * s3 - 3.0 * s2 + 1.0) * p0 + (s3 - 2.0 * s2 + s) * m0 + (-2.0 * s3 + 3.0 * s2) * p1 + (s3 - s2) * m1;
		}

		// From ecliptic AU to world units
		glm::dvec3 ToWorld(const glm::dvec3& au)
		{
			return Universe::EclipticToWorld(au) * Universe::AU_IN_UNITS;
		}

		// The samples either side of a time (clamped to the path's ends)
		const Universe::SpacecraftSample* FindSpan(const Universe::SpacecraftData& data, const double days)
		{
			const Universe::SpacecraftSample* end = data.samples + data.sampleCount;
			const Universe::SpacecraftSample* next = std::upper_bound(data.samples, end, days,
				[](const double value, const Universe::SpacecraftSample& sample) { return value < sample.days; });
			return std::clamp(next, data.samples + 1, end - 1) - 1;
		}
	}

	Spacecraft::Spacecraft(const Universe::SpacecraftData& dataIn) :
		CelestrialBody(CelestrialBodyType::Spacecraft, dataIn.massKg), data(dataIn)
	{
		Scale(glm::vec3((float)(0.5 * data.sizeMetres / 1000.0 / Universe::KM_PER_UNIT)));
	}

	double Spacecraft::GetFirstDay() const noexcept
	{
		return data.sampleCount > 0 ? data.samples[0].days : 0.0;
	}

	double Spacecraft::GetLastDay() const noexcept
	{
		return data.sampleCount > 0 ? data.samples[data.sampleCount - 1].days : 0.0;
	}

	bool Spacecraft::GetHeliocentricState(const double days, glm::dvec3& outPosition, glm::dvec3& outVelocity) const
	{
		if (data.sampleCount < 2)
			return false;
		const double t = std::clamp(days, GetFirstDay(), GetLastDay());
		const Universe::SpacecraftSample* span = FindSpan(data, t);
		glm::dvec3 auPerDay;
		outPosition = ToWorld(Hermite(span[0], span[1], t, &auPerDay));
		outVelocity = Universe::EclipticToWorld(auPerDay) * (METRES_PER_AU / SECONDS_PER_DAY);
		return days >= GetFirstDay() && days <= GetLastDay();
	}

	SpacecraftRenderer::SpacecraftRenderer(const SceneContext& context)
	{
		// Each path as segments short enough to follow its curves (densest around flybys)
		for (const Universe::SpacecraftData& data : Universe::GetSpacecraftData())
		{
			if (data.sampleCount < 2)
				continue;
			struct Point
			{
				glm::dvec3 position; // From the Sun (world units)
				double days;
			};
			std::vector<Point> points;
			for (size_t i = 0; i + 1 < data.sampleCount; i++)
			{
				const Universe::SpacecraftSample& a = data.samples[i];
				const Universe::SpacecraftSample& b = data.samples[i + 1];
				// A chord's sag goes as its length squared: from the sag of one chord over the whole
				// span, the number that keeps each within the tolerance
				const glm::dvec3 start(a.x, a.y, a.z), end(b.x, b.y, b.z);
				double sag = glm::length(Hermite(a, b, 0.5 * (a.days + b.days), nullptr) - 0.5 * (start + end));
				// (And at the quarters, for S-shaped spans whose middle is on the chord)
				sag = std::max(sag, 4.0 / 3.0 * glm::length(Hermite(a, b, 0.75 * a.days + 0.25 * b.days, nullptr) - 0.75 * start - 0.25 * end));
				const int segments = std::clamp((int)std::ceil(std::sqrt(sag / SEGMENT_TOLERANCE_AU)), 1, MAX_SEGMENTS_PER_SAMPLE);
				for (int s = 0; s < segments; s++)
				{
					const double days = a.days + (b.days - a.days) * s / segments;
					points.push_back({ ToWorld(Hermite(a, b, days, nullptr)), days });
				}
			}
			const Universe::SpacecraftSample& last = data.samples[data.sampleCount - 1];
			points.push_back({ ToWorld(glm::dvec3(last.x, last.y, last.z)), last.days });

			// Split into chunks (each starting where the last ended), relative to their first points
			Path path;
			path.data = &data;
			std::vector<glm::vec4> vertices;
			const double maxExtent = CHUNK_EXTENT_AU * Universe::AU_IN_UNITS;
			size_t i = 0;
			while (i + 1 < points.size())
			{
				Chunk chunk;
				chunk.origin = points[i].position;
				chunk.firstDay = points[i].days;
				chunk.first = (uint32_t)vertices.size();
				size_t j = i;
				do
				{
					vertices.emplace_back(glm::vec3(points[j].position - chunk.origin), (float)(points[j].days - chunk.firstDay));
					j++;
				} while (j < points.size() && j - i < CHUNK_VERTICES &&
						 glm::distance(points[j].position, chunk.origin) <= maxExtent);
				// (A chunk always has a segment, even one longer than the extent)
				if (j - i == 1)
				{
					vertices.emplace_back(glm::vec3(points[j].position - chunk.origin), (float)(points[j].days - chunk.firstDay));
					j++;
				}
				chunk.count = (uint32_t)(vertices.size() - chunk.first);
				chunk.lastDay = points[j - 1].days;
				path.chunks.push_back(chunk);
				i = j - 1;
			}
			path.vertices = DH::Buffer::Create({ vertices.size() * sizeof(glm::vec4), DH::BufferUsage::Vertex, DH::BufferMemory::Static },
											   vertices.data());
			paths.push_back(std::move(path));
		}

		DH::GraphicsPipelineDesc desc;
		desc.vertexShader = Shaders::Create("Trajectory.vert");
		desc.fragmentShader = Shaders::Create("Trajectory.frag");
		desc.vertexBindings = { { 0, (uint32_t)sizeof(glm::vec4), false } };
		desc.vertexAttributes = { { 0, 0, DH::Format::RGBA32F, 0 } };
		desc.topology = DH::PrimitiveTopology::LineStrip;
		// As the orbits: hidden by the bodies in front, hiding nothing
		desc.depth = { true, false, DH::CompareOp::Less };
		desc.blend = DH::BlendPreset::Alpha;
		desc.targetLayout = context.targetLayout;
		desc.bindGroupLayouts = { context.frameLayout };
		desc.pushConstantSize = sizeof(TrajectoryPushConstants);
		pipeline = DH::GraphicsPipeline::Create(desc);

		desc.vertexShader = Shaders::Create("TrajectoryNear.vert");
		desc.vertexBindings = {};
		desc.vertexAttributes = {};
		nearPipeline = DH::GraphicsPipeline::Create(desc);
	}

	SpacecraftRenderer::~SpacecraftRenderer() = default;

	void SpacecraftRenderer::Render(DH::CommandList& cmd, const std::vector<const Spacecraft*>& spacecraft, const View& view) const
	{
		if (view.opacity <= 0.0f)
			return;
		for (const Path& path : paths)
		{
			// Only the paths of those shown (launched, and still in the data)
			const bool shown = std::any_of(spacecraft.begin(), spacecraft.end(),
										   [&](const Spacecraft* craft) { return &craft->GetData() == path.data && craft->IsActive(); });
			if (!shown)
				continue;
			const Universe::SpacecraftData& data = *path.data;

			// The stretch around the spacecraft: its span of samples as a cubic in days from now,
			// about where it is (in double, relative to the camera, so precise however close)
			TrajectoryPushConstants constants;
			constants.colour = glm::vec4(PATH_COLOUR, LineOpacity(PATH_OPACITY * view.opacity));
			const Universe::SpacecraftSample* span = FindSpan(data, view.days);
			const Universe::SpacecraftSample& a = span[0];
			const Universe::SpacecraftSample& b = span[1];
			const double h = b.days - a.days;
			const double s = (view.days - a.days) / h;
			const glm::dvec3 p0(a.x, a.y, a.z), p1(b.x, b.y, b.z);
			const glm::dvec3 m0 = glm::dvec3(a.vx, a.vy, a.vz) * h, m1 = glm::dvec3(b.vx, b.vy, b.vz) * h;
			const glm::dvec3 A = 2.0 * p0 + m0 - 2.0 * p1 + m1, B = -3.0 * p0 - 2.0 * m0 + 3.0 * p1 - m1;
			const glm::dvec3 here = view.sun + ToWorld(((A * s + B) * s + m0) * s + p0);
			const glm::dvec3 c1 = ToWorld((3.0 * A * s + 2.0 * B) * s + m0) / h;
			const glm::dvec3 c2 = ToWorld(3.0 * A * s + B) / (h * h);
			const glm::dvec3 c3 = ToWorld(A) / (h * h * h);
			const double reach = NEAR_REACH * glm::distance(here, view.camera) + NEAR_MIN_UNITS;
			const double reachDays = reach / std::max(glm::length(c1), 1e-9);
			const double from = std::max(a.days - view.days, -reachDays), to = std::min(b.days - view.days, reachDays);
			constants.origin = glm::vec4(glm::vec3(here), 0.0f);
			constants.fade = glm::vec4(TRAIL_DAYS, AHEAD_OPACITY, 1.0f, 0.0f);
			constants.c1 = glm::vec4(glm::vec3(c1), (float)from);
			constants.c2 = glm::vec4(glm::vec3(c2), (float)to);
			constants.c3 = glm::vec4(glm::vec3(c3), 0.0f);
			cmd.BindPipeline(*nearPipeline);
			cmd.PushConstants(constants);
			cmd.Draw(NEAR_POINTS);

			// The rest, a chunk at a time (leaving out the stretch just drawn)
			cmd.BindPipeline(*pipeline);
			cmd.BindVertexBuffer(0, *path.vertices);
			constants.fade = glm::vec4(TRAIL_DAYS, AHEAD_OPACITY, (float)-to, (float)-from);
			constants.c1 = constants.c2 = constants.c3 = glm::vec4(0.0f);
			for (const Chunk& chunk : path.chunks)
			{
				constants.origin = glm::vec4(glm::vec3(view.sun + chunk.origin), (float)(view.days - chunk.firstDay));
				cmd.PushConstants(constants);
				cmd.Draw(chunk.count, 1, chunk.first);
			}
		}
	}
}
