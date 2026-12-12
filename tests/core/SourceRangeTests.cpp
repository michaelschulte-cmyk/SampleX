#include <catch2/catch_test_macros.hpp>

#include "samplex/core/SourceRange.h"

using namespace samplex::core;

TEST_CASE ("makeValidRange accepts a normal range unchanged", "[range]")
{
    const auto r = makeValidRange (100, 200, 1000);
    REQUIRE (r.has_value());
    CHECK (r->start == 100);
    CHECK (r->end == 200);
    CHECK (r->length() == 100);
}

TEST_CASE ("makeValidRange clamps negative and out-of-range positions", "[range]")
{
    const auto r = makeValidRange (-50, 5000, 1000);
    REQUIRE (r.has_value());
    CHECK (r->start == 0);
    CHECK (r->end == 1000);
}

TEST_CASE ("makeValidRange swaps inverted positions", "[range]")
{
    const auto r = makeValidRange (300, 100, 1000);
    REQUIRE (r.has_value());
    CHECK (*r == SourceRange { 100, 300 });
}

TEST_CASE ("makeValidRange rejects empty ranges and empty sources", "[range]")
{
    CHECK_FALSE (makeValidRange (100, 100, 1000).has_value());
    CHECK_FALSE (makeValidRange (2000, 3000, 1000).has_value());
    CHECK_FALSE (makeValidRange (0, 10, 0).has_value());
}

TEST_CASE ("makeValidRange works beyond 32-bit sample positions", "[range]")
{
    const SamplePosition big = 6'000'000'000LL; // ~37 h at 44.1 kHz
    const auto r = makeValidRange (big - 10, big, big);
    REQUIRE (r.has_value());
    CHECK (r->length() == 10);
}

TEST_CASE ("overlaps and contains use half-open ranges", "[range]")
{
    const SourceRange a { 0, 100 };
    CHECK (a.overlaps ({ 50, 150 }));
    CHECK_FALSE (a.overlaps ({ 100, 200 }));
    CHECK (a.contains (0));
    CHECK_FALSE (a.contains (100));
}

TEST_CASE ("moveClamped keeps the length and stays inside the source", "[range]")
{
    CHECK (moveClamped ({ 100, 200 }, 50, 1000) == SourceRange { 150, 250 });
    CHECK (moveClamped ({ 100, 200 }, -500, 1000) == SourceRange { 0, 100 });
    CHECK (moveClamped ({ 100, 200 }, 5000, 1000) == SourceRange { 900, 1000 });
}
