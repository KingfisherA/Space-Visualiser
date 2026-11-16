#include <cstdio>
#include <cstdlib>
#include <string_view>

#include "Test.hpp"

// Runs the tests (those with an argument in their names, if any are given)
int main(int argc, char** argv)
{
	int run = 0, failed = 0;
	for (const SV::Tests::TestCase& test : SV::Tests::GetTests())
	{
		bool wanted = argc < 2;
		for (int i = 1; i < argc; i++)
			wanted |= std::string_view(test.name).find(argv[i]) != std::string_view::npos;
		if (!wanted)
			continue;

		SV::Tests::Failures() = 0;
		test.run();
		run++;
		if (SV::Tests::Failures() > 0)
			failed++;
		std::printf("%s %s\n", SV::Tests::Failures() > 0 ? "FAIL" : "ok  ", test.name);
	}
	std::printf("%d tests, %d failed\n", run, failed);
	return failed == 0 && run > 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
