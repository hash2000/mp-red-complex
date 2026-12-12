#pragma once

#include <cmath>
#include <sstream>
#include <string>
#include <vector>

namespace itest {

using TestFn = void (*)();

struct Case {
	std::string name;
	TestFn function;
};

std::vector<Case>& allCases();

struct Registrar {
	Registrar(const char* name, TestFn function);
};

void reportFailure(const char* file, int line, const std::string& message);

int runAll(int argc, char** argv);

template <typename T>
std::string describe(const T& value) {
	std::ostringstream stream;
	stream << value;
	return stream.str();
}

inline std::string describe(const std::string& value) {
	return value;
}

inline std::string describe(bool value) {
	return value ? "true" : "false";
}

} // namespace itest

#define ITEST_CASE(name) \
	static void name(); \
	static const ::itest::Registrar itest_registrar_##name{#name, &name}; \
	static void name()

#define ITEST_CHECK(condition) \
	do { \
		if (!(condition)) { \
			::itest::reportFailure(__FILE__, __LINE__, "CHECK failed: " #condition); \
		} \
	} while (false)

#define ITEST_CHECK_EQ(actual, expected) \
	do { \
		const auto& itest_actual = (actual); \
		const auto& itest_expected = (expected); \
		if (!(itest_actual == itest_expected)) { \
			::itest::reportFailure( \
				__FILE__, \
				__LINE__, \
				std::string{"CHECK_EQ failed: " #actual " == " #expected \
					"\n    actual:   "} + ::itest::describe(itest_actual) \
					+ "\n    expected: " + ::itest::describe(itest_expected)); \
		} \
	} while (false)

#define ITEST_CHECK_NEAR(actual, expected, epsilon) \
	do { \
		const double itest_actual = static_cast<double>(actual); \
		const double itest_expected = static_cast<double>(expected); \
		if (std::fabs(itest_actual - itest_expected) > static_cast<double>(epsilon)) { \
			::itest::reportFailure( \
				__FILE__, \
				__LINE__, \
				std::string{"CHECK_NEAR failed: " #actual " ~= " #expected \
					"\n    actual:   "} + ::itest::describe(itest_actual) \
					+ "\n    expected: " + ::itest::describe(itest_expected)); \
		} \
	} while (false)
