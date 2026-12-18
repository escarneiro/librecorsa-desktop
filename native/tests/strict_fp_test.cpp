#include "core/strict_fp.hpp"

#include <doctest/doctest.h>

#include <string>

TEST_CASE("doubles behave as JavaScript numbers in this build") {
    const char* problem = lcd::strictFpProblem();
    CHECK_MESSAGE(problem == nullptr, std::string(problem ? problem : ""));
}
