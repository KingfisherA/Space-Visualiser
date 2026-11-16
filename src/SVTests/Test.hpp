#pragma once
// A small test harness: TEST(Name) { ... } defines a test, CHECK and CHECK_NEAR report failures
// (with the file and line) without stopping it.
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <vector>

namespace SV::Tests
{
	struct TestCase
	{
		const char* name;
		std::function<void()> run;
	};

	inline std::vector<TestCase>& GetTests()
	{
		static std::vector<TestCase> tests;
		return tests;
	}

	// Failed checks of the test that is running
	inline int& Failures()
	{
		static int failures = 0;
		return failures;
	}

	struct Registrar
	{
		Registrar(const char* name, std::function<void()> run) { GetTests().push_back({ name, std::move(run) }); }
	};

	inline void Fail(const char* file, const int line, const std::string& message)
	{
		Failures()++;
		std::printf("    %s:%d: %s\n", file, line, message.c_str());
	}
}

#define TEST(Name) \
	static void Name(); \
	static const SV::Tests::Registrar Name##Registrar(#Name, Name); \
	static void Name()

#define CHECK(condition) \
	do { if (!(condition)) SV::Tests::Fail(__FILE__, __LINE__, "CHECK(" #condition ") failed"); } while (false)

// |actual - expected| <= tolerance
#define CHECK_NEAR(actual, expected, tolerance) \
	do { \
		const double checkActual = (double)(actual), checkExpected = (double)(expected); \
		if (!(std::abs(checkActual - checkExpected) <= (double)(tolerance))) \
			SV::Tests::Fail(__FILE__, __LINE__, "CHECK_NEAR(" #actual ", " #expected ", " #tolerance ") failed: " + \
				std::to_string(checkActual) + " is not within " + std::to_string((double)(tolerance)) + " of " + std::to_string(checkExpected)); \
	} while (false)
