#pragma once
#include <optional>
#include <vector>

#include <glm/glm.hpp>

#include "Dahlia/Utilities/Memory.h"
#include "SV/Graphics/SceneContext.hpp"

namespace DH
{
	class CommandList;
	class GPUMesh;
	class GraphicsPipeline;
}

namespace SV
{
	// A Kepler ellipse about a focus, in world units: a point of it is
	// centre + majorAxis cos(E) + minorAxis sin(E) from the focus, at eccentric anomaly E (which
	// grows with time along the orbit)
	struct OrbitEllipse
	{
		glm::dvec3 centre{ 0.0 };    // From the focus
		glm::dvec3 majorAxis{ 0.0 }; // To periapsis, the semi-major axis long
		glm::dvec3 minorAxis{ 0.0 }; // The semi-minor axis long, along the motion at periapsis
		double eccentricAnomaly = 0.0; // Where the body is now (radians)
		double trueAnomaly = 0.0;      // The same, as its angle from periapsis about the focus
		double semiMajorAxis = 0.0;  // World units
		double eccentricity = 0.0;
		double period = 0.0;         // Seconds

		// The ellipse's centre, from the body (its point at eccentricAnomaly)
		[[nodiscard]] glm::dvec3 CentreFromBody() const;
	};

	// The ellipse a body would follow from its position (world units) and velocity (m/s) relative
	// to what it orbits, of standard gravitational parameter mu (m^3/s^2). None if the orbit is
	// unbound (or degenerate).
	[[nodiscard]] std::optional<OrbitEllipse> OsculatingEllipse(const glm::dvec3& position, const glm::dvec3& velocity, double mu);

	// Draws bodies' orbits as faint lines through them, brightest at the body and fading out
	// around the orbit behind it (so the direction of motion shows). Each is drawn relative to its
	// body, from the angle swept back from it, which keeps the line on the body at any zoom. Its
	// vertices are spread evenly in true anomaly, so they gather where the orbit curves most (around
	// a comet's perihelion).
	class OrbitRenderer
	{
	public:
		struct Line
		{
			glm::dvec3 body{ 0.0 }; // Where the body is (world units)
			OrbitEllipse ellipse;
			glm::vec3 colour{ 1.0f };
			float opacity = 1.0f;
		};

		explicit OrbitRenderer(const SceneContext& context);
		~OrbitRenderer();

		// Inside the scene pass, with the frame uniforms bound at set 0. `origin` is the render
		// origin (world units).
		void Render(DH::CommandList& cmd, const std::vector<Line>& lines, const glm::dvec3& origin) const;

	private:
		sRef<DH::GPUMesh> mesh;
		sRef<DH::GraphicsPipeline> pipeline;
	};
}
