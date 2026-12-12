#include <catch2/catch_test_macros.hpp>

#include "samplex/core/SpscQueue.h"

#include <thread>

using namespace samplex::core;

TEST_CASE ("SPSC queue keeps order and reports full", "[queue]")
{
    SpscQueue<int, 4> q;
    for (int i = 0; i < 4; ++i)
        REQUIRE (q.push (i));
    CHECK_FALSE (q.push (99));

    int v = -1;
    for (int i = 0; i < 4; ++i)
    {
        REQUIRE (q.pop (v));
        CHECK (v == i);
    }
    CHECK_FALSE (q.pop (v));
}

TEST_CASE ("SPSC queue transfers every item between two threads", "[queue][threads]")
{
    SpscQueue<std::uint64_t, 256> q;
    constexpr std::uint64_t count = 200'000;

    std::thread producer ([&q]
    {
        for (std::uint64_t i = 1; i <= count;)
            if (q.push (i))
                ++i;
    });

    std::uint64_t expected = 1, v = 0;
    while (expected <= count)
        if (q.pop (v))
        {
            REQUIRE (v == expected);
            ++expected;
        }

    producer.join();
}
