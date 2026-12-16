#include "Profiler.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "Dahlia/Graphics/CommandList.h"
#include "Dahlia/Platform/GPUContext.h"

namespace SV
{
	namespace
	{
		// The moving averages' weight on each new frame (about a second at 60 fps)
		constexpr double AVERAGE_WEIGHT = 1.0 / 60.0;
	}

	Profiler& GetProfiler()
	{
		static Profiler profiler;
		return profiler;
	}

	void Profiler::SetEnabled(const bool on)
	{
		if (on == enabled)
			return;
		enabled = on;
		// (The application turns the GPU's timing on while this is, each frame)
		Reset();
	}

	void Profiler::Reset()
	{
		gpu.clear();
		cpu.clear();
		gpuFrame = Stat{ "GPU frame" };
		cpuFrame = Stat{ "Frame" };
	}

	void Profiler::Add(Stat& stat, const double milliseconds)
	{
		if (!std::isfinite(milliseconds))
			return;
		stat.average = stat.recent.empty() ? milliseconds : stat.average + (milliseconds - stat.average) * AVERAGE_WEIGHT;
		if (stat.recent.size() < HISTORY)
			stat.recent.push_back(milliseconds);
		else
			stat.recent[stat.next] = milliseconds;
		stat.next = (stat.next + 1) % HISTORY;
		stat.worst = *std::max_element(stat.recent.begin(), stat.recent.end());
	}

	Profiler::Stat& Profiler::Find(std::vector<Stat>& stats, const std::string& name)
	{
		for (Stat& stat : stats)
			if (stat.name == name)
				return stat;
		stats.push_back(Stat{ name });
		return stats.back();
	}

	void Profiler::BeginFrame(const double frameMilliseconds)
	{
		if (!enabled)
			return;
		Add(cpuFrame, frameMilliseconds);
		const DH::GPUTimings timings = DH::GPUContext::Get()->GetGPUTimings();
		if (timings.frame == lastGpuFrame)
			return;
		lastGpuFrame = timings.frame;
		Add(gpuFrame, timings.frameMilliseconds);
		// A region timed more than once in a frame counts once, with all of its time
		std::vector<std::pair<std::string, double>> totals;
		for (const auto& [name, milliseconds] : timings.regions)
		{
			auto it = std::find_if(totals.begin(), totals.end(), [&](const auto& total) { return total.first == name; });
			if (it == totals.end())
				totals.emplace_back(name, std::isfinite(milliseconds) ? milliseconds : 0.0);
			else if (std::isfinite(milliseconds))
				it->second += milliseconds;
		}
		for (const auto& [name, milliseconds] : totals)
			Add(Find(gpu, name), milliseconds);
		// Regions not drawn this frame took no time
		for (Stat& stat : gpu)
		{
			if (std::none_of(totals.begin(), totals.end(), [&](const auto& total) { return total.first == stat.name; }))
				Add(stat, 0.0);
		}
	}

	void Profiler::AddCpu(const char* name, const double milliseconds)
	{
		if (enabled)
			Add(Find(cpu, name), milliseconds);
	}

	std::vector<float> Profiler::GetFrameTimes() const
	{
		std::vector<float> times;
		const std::vector<double>& recent = cpuFrame.recent;
		for (size_t i = 0; i < recent.size(); i++)
			times.push_back((float)recent[(cpuFrame.next + i) % recent.size()]);
		return times;
	}

	double Profiler::GetOnePercentLow() const
	{
		if (cpuFrame.recent.empty())
			return 0.0;
		std::vector<double> sorted = cpuFrame.recent;
		std::sort(sorted.begin(), sorted.end(), std::greater<>());
		const size_t count = std::max<size_t>(1, sorted.size() / 100);
		double total = 0.0;
		for (size_t i = 0; i < count; i++)
			total += sorted[i];
		return 1000.0 / (total / (double)count);
	}

	std::string Profiler::ToCsv() const
	{
		std::string csv = "kind,name,average ms,worst ms\n";
		auto Line = [&](const char* kind, const Stat& stat)
		{
			char line[256];
			std::snprintf(line, sizeof(line), "%s,%s,%.3f,%.3f\n", kind, stat.name.c_str(), stat.average, stat.worst);
			csv += line;
		};
		Line("cpu", cpuFrame);
		// (Nothing from the GPU when it isn't timed)
		if (!gpuFrame.recent.empty())
			Line("gpu", gpuFrame);
		for (const Stat& stat : gpu)
			Line("gpu", stat);
		for (const Stat& stat : cpu)
			Line("cpu", stat);
		return csv;
	}

	GpuScope::GpuScope(DH::CommandList& cmdIn, const char* name)
		: cmd(cmdIn)
	{
		cmd.BeginTimer(name);
	}

	GpuScope::~GpuScope()
	{
		cmd.EndTimer();
	}

	CpuScope::~CpuScope()
	{
		Profiler& profiler = GetProfiler();
		if (profiler.IsEnabled())
			profiler.AddCpu(name, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count());
	}
}
