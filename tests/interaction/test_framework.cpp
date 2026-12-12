#include "test_framework.h"

#include <exception>
#include <iostream>

namespace itest {

namespace {
int g_failures = 0;
}

std::vector<Case>& allCases() {
	static std::vector<Case> cases;
	return cases;
}

Registrar::Registrar(const char* name, TestFn function) {
	allCases().push_back(Case{name, function});
}

void reportFailure(const char* file, int line, const std::string& message) {
	g_failures++;
	std::cerr << "  FAIL " << file << ':' << line << '\n' << "  " << message << '\n';
}

int runAll(int argc, char** argv) {
	const std::string filter = argc > 1 ? argv[1] : std::string{};

	int executed = 0;
	for (const Case& testCase : allCases()) {
		if (!filter.empty() && testCase.name.find(filter) == std::string::npos) {
			continue;
		}

		executed++;
		const int failuresBefore = g_failures;
		std::cout << "[ RUN      ] " << testCase.name << std::endl;

		try {
			testCase.function();
		}
		catch (const std::exception& exception) {
			reportFailure(__FILE__, __LINE__, std::string{"uncaught std::exception: "} + exception.what());
		}
		catch (...) {
			reportFailure(__FILE__, __LINE__, "uncaught unknown exception");
		}

		if (g_failures == failuresBefore) {
			std::cout << "[       OK ] " << testCase.name << std::endl;
		}
		else {
			std::cout << "[  FAILED  ] " << testCase.name << std::endl;
		}
	}

	std::cout << "\n" << executed << " test(s) executed, " << g_failures << " check(s) failed." << std::endl;
	return g_failures == 0 ? 0 : 1;
}

} // namespace itest

int main(int argc, char** argv) {
	return itest::runAll(argc, argv);
}
