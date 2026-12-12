#include <catch2/catch_test_macros.hpp>

#include "samplex/core/Cue.h"

using namespace samplex::core;

namespace
{
    constexpr AssetId asset { 1 };
    constexpr SamplePosition len = 48'000 * 10;
}

TEST_CASE ("cues get unique, stable, never reused ids", "[cue]")
{
    CueCollection c;
    const auto a = c.addCue (asset, 0, 100, len);
    const auto b = c.addCue (asset, 0, 100, len);
    REQUIRE (a.has_value());
    REQUIRE (b.has_value());
    CHECK_FALSE (*a == *b);

    REQUIRE (c.removeCue (*b));
    const auto d = c.addCue (asset, 0, 100, len);
    REQUIRE (d.has_value());
    CHECK_FALSE (*d == *b);
}

TEST_CASE ("cues may overlap and share start positions", "[cue]")
{
    CueCollection c;
    const auto a = c.addCue (asset, 1000, 5000, len);
    const auto b = c.addCue (asset, 1000, 2000, len);
    const auto d = c.addCue (asset, 3000, 9000, len);
    REQUIRE ((a && b && d));

    const auto at1500 = c.cuesAt (1500);
    CHECK (at1500.size() == 2);
    const auto at4000 = c.cuesAt (4000);
    CHECK (at4000.size() == 2);
}

TEST_CASE ("editing one cue never changes its neighbours", "[cue]")
{
    CueCollection c;
    const auto a = c.addCue (asset, 0, 1000, len);
    const auto b = c.addCue (asset, 1000, 2000, len);
    REQUIRE ((a && b));

    REQUIRE (c.setRange (*a, 0, 1500, len));
    CHECK (c.find (*a)->range == SourceRange { 0, 1500 });
    CHECK (c.find (*b)->range == SourceRange { 1000, 2000 });
}

TEST_CASE ("locked cues cannot be moved or removed", "[cue]")
{
    CueCollection c;
    const auto a = c.addCue (asset, 0, 1000, len);
    REQUIRE (a);
    REQUIRE (c.setLocked (*a, true));
    CHECK_FALSE (c.setRange (*a, 10, 20, len));
    CHECK_FALSE (c.removeCue (*a));
    CHECK (c.find (*a)->range == SourceRange { 0, 1000 });
}

TEST_CASE ("invalid cues are rejected", "[cue]")
{
    CueCollection c;
    CHECK_FALSE (c.addCue (AssetId {}, 0, 100, len).has_value());
    CHECK_FALSE (c.addCue (asset, 100, 100, len).has_value());
    CHECK (c.size() == 0);

    const auto a = c.addCue (asset, 0, 100, len);
    REQUIRE (a);
    CHECK_FALSE (c.setRange (*a, len + 10, len + 20, len));
    CHECK (c.find (*a)->range == SourceRange { 0, 100 });
}
