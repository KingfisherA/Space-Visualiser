#include "Rings.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include <glm/gtc/packing.hpp>

namespace SV::Rings
{
	namespace
	{
		// Rows of each map: all the same (only v = 0.5 is read)
		constexpr unsigned int MAP_HEIGHT = 4;
		// Samples per dust map texel, so narrow ringlets are averaged rather than missed
		constexpr int DUST_SUBSAMPLES = 16;

		constexpr double GAMMA = 2.2;

		// A photographic ring map's linear colour times this is the particles' albedo: more in the dense
		// rings (by the photograph's opacity) than in the thin ones, as the particles of the dense rings
		// are the cleaner ice (the B ring's reflect about 0.8 of red light, the A ring's 0.6, and the C
		// ring's and the Cassini Division's 0.2 to 0.35; Cuzzi and Estrada 1998). At its densest the
		// B ring is then about as bright as the middle of Saturn's disc.
		constexpr double THIN_ALBEDO_SCALE = 2.0;
		constexpr double DENSE_ALBEDO_SCALE = 3.4;
		constexpr double THIN_OPACITY = 0.5;
		constexpr double DENSE_OPACITY = 0.9;
		// (Mirrors the limit in SampleRings, Shaders/Include/Rings.glsl)
		constexpr double MAX_ALBEDO = 0.9;

		// A ring map texel: the opacity, and the albedo (gamma encoded) multiplied by it, as half floats
		uint64_t PackRingTexel(const double opacity, const glm::dvec3& albedo)
		{
			const glm::dvec3 colour = opacity * glm::pow(albedo, glm::dvec3(1.0 / GAMMA));
			return glm::packHalf4x16(glm::vec4(glm::vec3(colour), (float)opacity));
		}

		template<typename T>
		std::vector<unsigned char> RepeatRows(const std::vector<T>& row)
		{
			const size_t rowBytes = row.size() * sizeof(T);
			std::vector<unsigned char> data(rowBytes * MAP_HEIGHT);
			for (unsigned int y = 0; y < MAP_HEIGHT; y++)
				std::memcpy(data.data() + y * rowBytes, row.data(), rowBytes);
			return data;
		}
	}

	double Band(const double radius, const double inner, const double outer, const double edge)
	{
		if (radius >= inner && radius <= outer)
			return 1.0;
		if (edge <= 0.0)
			return 0.0;
		const double distance = radius < inner ? inner - radius : radius - outer;
		const double t = std::clamp(1.0 - distance / edge, 0.0, 1.0);
		return t * t * (3.0 - 2.0 * t);
	}

	double Gaussian(const double radius, const double centre, const double innerSigma, const double outerSigma)
	{
		const double x = (radius - centre) / (radius < centre ? innerSigma : outerSigma);
		return std::exp(-x * x);
	}

	sRef<AsyncTexture> CreateRingMap(const double innerRadius, const double outerRadius,
									 const std::span<const Ringlet> ringlets, const unsigned int width)
	{
		const double texelWidth = (outerRadius - innerRadius) / width;
		std::vector<uint64_t> row(width);
		for (unsigned int x = 0; x < width; x++)
		{
			const double texelInner = innerRadius + x * texelWidth;
			const double texelOuter = texelInner + texelWidth;

			// Opacity and opacity weighted albedo (gamma encoded), each ringlet weighted by the
			// fraction of the texel it covers
			double opacity = 0.0;
			glm::dvec3 colour(0.0);
			for (const Ringlet& ringlet : ringlets)
			{
				const double overlap = std::min(texelOuter, ringlet.centre + ringlet.width * 0.5) -
									   std::max(texelInner, ringlet.centre - ringlet.width * 0.5);
				if (overlap <= 0.0)
					continue;
				const double coverage = overlap / texelWidth * (1.0 - std::exp(-ringlet.opticalDepth));
				opacity += coverage;
				colour += coverage * glm::pow(glm::dvec3(ringlet.albedo), glm::dvec3(1.0 / GAMMA));
			}
			if (opacity > 1.0)
			{
				colour /= opacity;
				opacity = 1.0;
			}
			row[x] = glm::packHalf4x16(glm::vec4(glm::vec3(colour), (float)opacity));
		}
		return make<AsyncTexture>(DH::Dimension2D(width, MAP_HEIGHT), RepeatRows(row), DH::Format::RGBA16F);
	}

	sRef<AsyncTexture> CreateDustMap(const double outerRadius, const DustProfile& profile, const unsigned int width)
	{
		const double texelWidth = outerRadius / width;
		std::vector<uint64_t> row(width);
		for (unsigned int x = 0; x < width; x++)
		{
			glm::dvec3 depth(0.0);
			for (int s = 0; s < DUST_SUBSAMPLES; s++)
				depth += profile((x + (s + 0.5) / DUST_SUBSAMPLES) * texelWidth);
			depth /= DUST_SUBSAMPLES * DUST_DEPTH_UNIT;
			row[x] = glm::packHalf4x16(glm::vec4(glm::vec3(depth), 0.0f));
		}
		return make<AsyncTexture>(DH::Dimension2D(width, MAP_HEIGHT), RepeatRows(row), DH::Format::RGBA16F);
	}

	sRef<AsyncTexture> LoadPhotographicRingMap(const std::string& relativePath, const double innerRadius, const double outerRadius,
											   const std::span<const RingRegion> regions)
	{
		auto convert = [innerRadius, outerRadius, regions = std::vector<RingRegion>(regions.begin(), regions.end())](
						   const DH::TextureLoader& image)
		{
			const DH::Dimension2D& size = image.GetDimensions();
			const unsigned char* texels = image.GetData();
			std::vector<unsigned char> converted(size.x * size.y * sizeof(uint64_t));
			if (converted.empty())
				return converted;

			// Optical depth from opacity (kept short of 1, as Rings.glsl does)
			auto OpticalDepth = [](const unsigned char alpha) { return -std::log(1.0 - std::min(alpha / 255.0, 0.995)); };
			auto RadiusOf = [&](const size_t x) { return innerRadius + (x + 0.5) / size.x * (outerRadius - innerRadius); };

			// Each column's optical depth scale: each region's mean (over the map's first row) brought
			// to its measured value
			std::vector<double> depthScale(size.x, 1.0);
			for (const RingRegion& region : regions)
			{
				double total = 0.0;
				size_t count = 0;
				for (size_t x = 0; x < size.x; x++)
				{
					const double radius = RadiusOf(x);
					if (radius >= region.inner && radius < region.outer)
					{
						total += OpticalDepth(texels[x * 4 + 3]);
						count++;
					}
				}
				if (count == 0 || total <= 0.0)
					continue;
				const double scale = region.opticalDepth / (total / count);
				for (size_t x = 0; x < size.x; x++)
				{
					const double radius = RadiusOf(x);
					if (radius >= region.inner && radius < region.outer)
						depthScale[x] = scale;
				}
			}

			for (size_t i = 0; i < size.x * size.y; i++)
			{
				const unsigned char* texel = texels + i * 4;
				const double opacity = texel[3] / 255.0;
				const double scaledOpacity = 1.0 - std::exp(-OpticalDepth(texel[3]) * depthScale[i % size.x]);

				// The map's colour darkens with opacity; undo that for the particles' own colour, scaled
				// to their albedos. Nearly transparent texels have arbitrary colours, so faint rings
				// take a neutral grey. (The albedo is estimated from the photograph's own opacity.)
				const glm::dvec3 colour = glm::dvec3(texel[0], texel[1], texel[2]) / 255.0;
				const double density = std::clamp((opacity - THIN_OPACITY) / (DENSE_OPACITY - THIN_OPACITY), 0.0, 1.0);
				const double albedoScale = glm::mix(THIN_ALBEDO_SCALE, DENSE_ALBEDO_SCALE, density * density * (3.0 - 2.0 * density));
				const glm::dvec3 mapAlbedo = glm::clamp(glm::pow(colour / std::max(opacity, 0.5), glm::dvec3(GAMMA)) * albedoScale,
														0.0, MAX_ALBEDO);
				const double t = std::clamp((opacity - 0.02) / (0.15 - 0.02), 0.0, 1.0);
				const glm::dvec3 albedo = glm::mix(glm::dvec3(0.5), mapAlbedo, t * t * (3.0 - 2.0 * t));

				const uint64_t packed = PackRingTexel(scaledOpacity, albedo);
				std::memcpy(converted.data() + i * sizeof(uint64_t), &packed, sizeof(uint64_t));
			}
			return converted;
		};
		return make<AsyncTexture>(relativePath, std::move(convert), DH::Format::RGBA16F);
	}
}
