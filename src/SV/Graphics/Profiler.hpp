#pragma once
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace DH
{
	class CommandList;
}

namespace SV
{
	// Where each frame's time goes: the GPU's (from Dahlia's timer regions, a few frames late) and the
	// CPU's (scopes timed here), each averaged over the last second or so with its worst, and the
	// frame times for a graph and the 1% lows. Only while it is on: GPU timing costs a little.
	class Profiler
	{
	public:
		struct Stat
		{
			Stat() = default;
			explicit Stat(std::string nameIn) : name(std::move(nameIn)) {}

			std::string name;
			double average = 0.0; // Milliseconds, a moving average
			double worst = 0.0;   // The longest in the last HISTORY frames
			std::vector<double> recent;
			size_t next = 0;
		};

		static constexpr size_t HISTORY = 240;

		void SetEnabled(bool enabled);
		[[nodiscard]] bool IsEnabled() const { return enabled; }

		// At the start of each frame: the time since the last (ms), and the GPU's latest results
		void BeginFrame(double frameMilliseconds);
		void AddCpu(const char* name, double milliseconds);

		[[nodiscard]] const std::vector<Stat>& GetGpu() const { return gpu; }
		[[nodiscard]] const std::vector<Stat>& GetCpu() const { return cpu; }
		[[nodiscard]] const Stat& GetGpuFrame() const { return gpuFrame; }
		[[nodiscard]] const Stat& GetCpuFrame() const { return cpuFrame; }
		// The frame times (ms), oldest first
		[[nodiscard]] std::vector<float> GetFrameTimes() const;
		// The frame rate of the slowest 1% of frames
		[[nodiscard]] double GetOnePercentLow() const;
		// All of it as CSV lines: "kind,name,average ms,worst ms"
		[[nodiscard]] std::string ToCsv() const;
		void Reset();

	private:
		static void Add(Stat& stat, double milliseconds);
		static Stat& Find(std::vector<Stat>& stats, const std::string& name);

		bool enabled = false;
		uint64_t lastGpuFrame = 0;
		std::vector<Stat> gpu, cpu;
		Stat gpuFrame{ "GPU frame" }, cpuFrame{ "Frame" };
	};

	[[nodiscard]] Profiler& GetProfiler();

	// Times the GPU's work recorded in its scope (outside render passes, not nested)
	class GpuScope
	{
	public:
		GpuScope(DH::CommandList& cmd, const char* name);
		~GpuScope();
		GpuScope(const GpuScope&) = delete;
		GpuScope& operator=(const GpuScope&) = delete;

	private:
		DH::CommandList& cmd;
	};

	// Times the CPU's work in its scope
	class CpuScope
	{
	public:
		explicit CpuScope(const char* name) : name(name), start(std::chrono::steady_clock::now()) {}
		~CpuScope();
		CpuScope(const CpuScope&) = delete;
		CpuScope& operator=(const CpuScope&) = delete;

	private:
		const char* name;
		std::chrono::steady_clock::time_point start;
	};
}
