#include "TidalDisruption.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace SV
{
	namespace
	{
		constexpr double GM = 0.5;
		constexpr double PI = std::numbers::pi;
		// The debris is followed out to here
		constexpr double REACH = 230.0;
		// Gas that has been round this many times has joined the disc
		constexpr double SETTLED = 1.75;
		// The samples of the debris the stream's points are picked from, at most
		constexpr size_t SAMPLES = 900;

		double Smooth(const double low, const double high, const double x)
		{
			const double t = std::clamp((x - low) / (high - low), 0.0, 1.0);
			return t * t * (3.0 - 2.0 * t);
		}

		// The period of the most tightly bound gas
		double FallbackTime(const TidalParameters& p)
		{
			const double a = p.boundOrbit;
			return 2.0 * PI * std::sqrt(a * a * a / GM);
		}

		// Stumpff's functions
		double StumpffC(const double z)
		{
			if (z > 1e-4)
				return (1.0 - std::cos(std::sqrt(z))) / z;
			if (z < -1e-4)
				return (std::cosh(std::sqrt(-z)) - 1.0) / -z;
			return 0.5 - z / 24.0;
		}

		double StumpffS(const double z)
		{
			if (z > 1e-4)
			{
				const double root = std::sqrt(z);
				return (root - std::sin(root)) / (root * root * root);
			}
			if (z < -1e-4)
			{
				const double root = std::sqrt(-z);
				return (std::sinh(root) - root) / (root * root * root);
			}
			return 1.0 / 6.0 - z / 120.0;
		}

		// How long after the star's middle its ends pass a point: half its length, over its speed
		double Lag(const TidalParameters& p, const double time)
		{
			// The time its own length takes to pass, drawn out by the tide as it nears
			const double r = glm::length(TidalOrbit(p, 0.0, std::min(time, 0.0)).position);
			const double speed = std::sqrt(2.0 * GM / r);
			const double stretch = 1.0 + 1.6 * (1.0 - Smooth(0.45 * p.tidalRadius, 1.15 * p.tidalRadius, r));
			// (and further once it is past)
			return p.starRadius * stretch / speed * (1.0 + 4.0 * Smooth(0.0, 260.0, time));
		}
	}

	double TidalTime(const TidalParameters& p, const double seconds)
	{
		// Slow past the black hole, then faster and faster: a smooth curve through these moments
		const double back = FallbackTime(p);
		const std::array<glm::dvec2, 7> knots = { {
			{ 0.0, -620.0 }, { 8.0, 0.0 }, { 13.0, 330.0 }, { 24.0, 0.8 * back }, { 32.0, 1.35 * back }, { 46.0, 3.5 * back }, { TIDAL_STORY_LENGTH, 8.0 * back },
		} };
		const double x = std::clamp(seconds, knots.front().x, knots.back().x);
		size_t i = 0;
		while (i + 2 < knots.size() && x > knots[i + 1].x)
			i++;
		// Monotone cubic interpolation (Fritsch and Carlson 1980, with harmonic mean slopes)
		auto Secant = [&](const size_t k) { return (knots[k + 1].y - knots[k].y) / (knots[k + 1].x - knots[k].x); };
		auto Slope = [&](const size_t k)
		{
			if (k == 0)
				return Secant(0);
			if (k + 1 == knots.size())
				return Secant(k - 1);
			return 2.0 / (1.0 / Secant(k - 1) + 1.0 / Secant(k));
		};
		const double h = knots[i + 1].x - knots[i].x;
		const double t = (x - knots[i].x) / h;
		const double t2 = t * t, t3 = t2 * t;
		return (2.0 * t3 - 3.0 * t2 + 1.0) * knots[i].y + (t3 - 2.0 * t2 + t) * h * Slope(i) + (3.0 * t2 - 2.0 * t3) * knots[i + 1].y +
			   (t3 - t2) * h * Slope(i + 1);
	}

	TidalOrbitPoint TidalOrbit(const TidalParameters& p, const double share, const double time)
	{
		// From the nearest point (moving across the line to it), by the universal Kepler equation,
		// which holds for ellipses, parabolas and hyperbolas alike
		const double rp = p.pericentre;
		const double alpha = share / p.boundOrbit; // 1 / the semi-major axis
		TidalOrbitPoint point;
		double t = time;
		if (alpha > 1e-9)
		{
			const double a = 1.0 / alpha;
			const double period = 2.0 * PI * std::sqrt(a * a * a / GM);
			point.turns = std::max(time / period, 0.0);
			t = std::remainder(time, period);
		}
		const double root = std::sqrt(GM);
		// Solved for |t| (the orbit is the same either side of its nearest point), by Newton's method
		// kept within a range that is halved where it would leave it
		const double target = root * std::abs(t);
		auto Kepler = [&](const double x)
		{
			const double z = alpha * x * x;
			return (1.0 - alpha * rp) * x * x * x * StumpffS(z) + rp * x;
		};
		double low = 0.0, high = 1.0;
		const double most = alpha > 1e-9 ? PI / std::sqrt(alpha) : 1e6;
		while (Kepler(high) < target && high < most)
			high = std::min(2.0 * high, most);
		double chi = 0.5 * (low + high);
		for (int i = 0; i < 40; i++)
		{
			const double error = Kepler(chi) - target;
			(error < 0.0 ? low : high) = chi;
			if (std::abs(error) < 1e-10 * (1.0 + target))
				break;
			// (Its slope is the distance from the black hole)
			const double chiZ = alpha * chi * chi;
			const double slope = chi * chi * StumpffC(chiZ) + rp * (1.0 - chiZ * StumpffC(chiZ));
			const double step = chi - error / std::max(slope, 1e-9);
			chi = step > low && step < high ? step : 0.5 * (low + high);
		}
		const double x = std::copysign(chi, t);
		const double z = alpha * x * x;
		const double c = StumpffC(z), s = StumpffS(z);
		const double f = 1.0 - x * x / rp * c;
		const double g = t - x * x * x / root * s;
		const double speed = std::sqrt(std::max(GM * (2.0 / rp - alpha), 0.0));
		const glm::dvec2 position(f * rp, g * speed);

		// General relativity turns the orbit on by 3 pi / (its semi-latus rectum) each time round,
		// nearly all of it close to its nearest point
		const double precession = 3.0 * PI / (rp * (2.0 - alpha * rp));
		const double nearest = std::round(point.turns);
		const double turned = nearest < 0.5 ? 0.0 : precession * (nearest - 1.0 + Smooth(-0.05, 0.05, point.turns - nearest));
		const double angle = turned + glm::radians((double)p.orbitAngle);
		const double cosine = std::cos(angle), sine = std::sin(angle);
		point.position = { cosine * position.x - sine * position.y, sine * position.x + cosine * position.y };
		return point;
	}

	TidalState GetTidalState(const TidalParameters& p, const double seconds)
	{
		TidalState state;
		const double time = TidalTime(p, seconds);
		const double back = FallbackTime(p);
		state.fade = (float)(Smooth(0.0, 1.5, seconds) * (1.0 - Smooth(TIDAL_STORY_LENGTH - TIDAL_FADE, TIDAL_STORY_LENGTH - 0.3, seconds)));

		// The star, until it is drawn out too far to call one
		const glm::dvec2 centre = TidalOrbit(p, 0.0, time).position;
		const double r = glm::length(centre);
		const double torn = time < 0.0 ? 1.0 - Smooth(0.55 * p.tidalRadius, 1.1 * p.tidalRadius, r) : 1.0;
		if (torn < 1.0)
		{
			state.star = glm::vec3((float)centre.x, 0.0f, (float)centre.y);
			// (Its outer layers go first)
			state.starRadius = p.starRadius * (float)(1.0 - 0.8 * torn);
			// Drawn out towards the black hole, and swung on along its orbit
			const glm::dvec2 ahead = TidalOrbit(p, 0.0, time + 1.0).position - centre;
			const glm::dvec2 axis = glm::normalize(glm::mix(-centre / r, glm::normalize(ahead), 0.35 + 0.65 * torn));
			state.starAxis = glm::vec3((float)axis.x, 0.0f, (float)axis.y);
			state.starStretch = 1.0f + 0.25f * (float)std::pow(p.tidalRadius / r, 3.0) + 0.6f * (float)torn;
		}

		// Its gas, once the tide starts to draw it out
		state.streamDensity = (float)Smooth(0.0, 0.5, torn);
		if (state.streamDensity > 0.0f)
		{
			struct Sample
			{
				glm::dvec2 position;
				double share, turns, length;
			};
			std::vector<Sample> samples;
			samples.reserve(SAMPLES);
			const double lag = Lag(p, time);
			// From the most tightly bound (which leads) to the fastest escaping
			auto At = [&](const double share) { return TidalOrbit(p, time < 0.0 ? 0.0 : share, time + share * lag); };
			double share = 1.0, step = 0.005;
			TidalOrbitPoint point = At(share);
			for (size_t i = 0; i < SAMPLES && share > -1.0; i++)
			{
				if (i > 0)
				{
					// The next: about a fixed angle on round the black hole, however fast the gas passes it
					double next = std::max(share - step, -1.0);
					TidalOrbitPoint ahead = At(next);
					const double furthest = 0.12 * glm::length(point.position) + 0.05;
					while (step > 1e-6 && glm::distance(ahead.position, point.position) > furthest)
					{
						step *= 0.5;
						next = std::max(share - step, -1.0);
						ahead = At(next);
					}
					if (glm::distance(ahead.position, point.position) < 0.4 * furthest)
						step = std::min(step * 1.7, 0.05);
					share = next;
					point = ahead;
				}
				if (point.turns > SETTLED)
					continue;
				const double distance = glm::length(point.position);
				if (distance > REACH)
				{
					// What has gone out of view, and all that is further still
					if (!samples.empty())
						break;
					continue;
				}
				double length = 0.0;
				if (!samples.empty())
				{
					// Its length, weighted to give the bends close in more of the points
					length = samples.back().length + glm::distance(point.position, samples.back().position) * (1.0 + 50.0 / (distance + 4.0));
				}
				samples.push_back({ point.position, share, point.turns, length });
			}
			if (samples.size() < 2 || samples.back().length <= 0.0)
			{
				state.streamDensity = 0.0f;
			}
			else
			{
				size_t j = 0;
				state.returned = 0;
				for (size_t i = 0; i < STREAM_POINTS; i++)
				{
					const double along = samples.back().length * (double)i / (double)(STREAM_POINTS - 1);
					while (j + 2 < samples.size() && samples[j + 1].length < along)
						j++;
					const Sample &a = samples[j], &b = samples[j + 1];
					const double t = std::clamp((along - a.length) / std::max(b.length - a.length, 1e-9), 0.0, 1.0);
					const glm::dvec2 position = glm::mix(a.position, b.position, t);
					const double share = glm::mix(a.share, b.share, t), turns = glm::mix(a.turns, b.turns, t);
					const double distance = glm::length(position);
					if (turns > 1.0)
						state.returned = i;

					// Its width: the star's, tapering to its ends; then narrowing, as its own gravity
					// holds it in, but widening with distance; and puffed up once it has struck itself
					const double ends = std::sqrt(std::max(1.0 - share * share, 0.0));
					const double released = Smooth(-10.0, 180.0, time);
					const double free = 0.2 + 0.38 * std::sqrt(distance / p.tidalRadius);
					double width = p.starRadius * glm::mix(0.9, free, released) * glm::mix(std::max(ends, 0.08), 0.35 + 0.65 * ends, released);
					const double struck = Smooth(1.02, 1.3, turns);
					width *= 1.0 + 1.6 * struck;
					// Thinner as it is drawn out, and as it settles into the disc or leaves the view
					double density = glm::mix(1.0, 0.8, released) * (1.0 - 0.75 * struck) * (1.0 - Smooth(1.35, SETTLED, turns)) * (1.0 - Smooth(0.7 * REACH, REACH, distance));
					// (The ends fade rather than being cut off)
					density *= Smooth(0.0, 0.03, (double)i / (double)(STREAM_POINTS - 1)) * Smooth(0.0, 0.03, 1.0 - (double)i / (double)(STREAM_POINTS - 1));
					density *= 1.0 - Smooth(4.0 * back, 7.0 * back, time);
					// Cooling as it goes out, squeezed and heated as it comes back in, and hottest where
					// it strikes itself
					const double nearness = std::pow(p.pericentre / std::max(distance, 0.5 * p.pericentre), 0.6);
					const double heat = glm::mix(1.0, 0.5 + 0.75 * nearness, released) * (1.0 + 0.35 * struck);
					state.stream[i] = glm::vec4((float)position.x, 0.0f, (float)position.y, (float)std::max(width, 0.05));
					state.gas[i] = glm::vec4((float)density, (float)heat, (float)(share * 26.0), 0.0f);
				}
			}
		}

		// The disc builds up as the gas comes back round, flares, and fades as what is still falling back does
		const double age = time / back;
		state.disc = (float)Smooth(1.02, 1.9, age);
		state.flare = (float)(Smooth(1.05, 1.6, age) * std::pow(std::max(age, 1.6) / 1.6, -5.0 / 3.0));
		return state;
	}
}
