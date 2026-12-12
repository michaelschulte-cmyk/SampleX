#include <catch2/catch_test_macros.hpp>

#include "samplex/core/RealtimeExchange.h"

#include <atomic>
#include <thread>

using namespace samplex::core;

namespace
{
    struct Tracked
    {
        explicit Tracked (int v, std::atomic<int>& alive) : value (v), aliveCount (alive) { ++aliveCount; }
        ~Tracked() { value = -1; --aliveCount; }
        int value;
        std::atomic<int>& aliveCount;
    };
}

TEST_CASE ("exchange keeps the current object and frees retired ones", "[exchange]")
{
    std::atomic<int> alive { 0 };
    RealtimeExchange<Tracked> ex;
    CHECK (ex.acquire() == nullptr);
    ex.release();

    ex.publish (std::make_shared<Tracked> (1, alive));
    ex.publish (std::make_shared<Tracked> (2, alive));
    CHECK (alive == 1);
    CHECK (ex.getCurrent()->value == 2);

    auto* p = ex.acquire();
    ex.publish (std::make_shared<Tracked> (3, alive));
    CHECK (alive == 2);     // object 2 is still in use by the "audio thread"
    CHECK (p->value == 2);
    ex.release();
    ex.collectGarbage();
    CHECK (alive == 1);
}

TEST_CASE ("exchange never frees an object while the audio thread uses it (stress)", "[exchange][stress]")
{
    std::atomic<int> alive { 0 };
    std::atomic<bool> running { true };
    std::atomic<bool> corrupted { false };
    RealtimeExchange<Tracked> ex;
    ex.publish (std::make_shared<Tracked> (0, alive));

    std::thread audio ([&]
    {
        while (running.load())
        {
            auto* p = ex.acquire();
            if (p != nullptr)
                for (int i = 0; i < 50; ++i)
                    if (p->value < 0)
                        corrupted = true;
            ex.release();
        }
    });

    for (int i = 1; i < 20'000; ++i)
    {
        ex.publish (std::make_shared<Tracked> (i, alive));
        if (i % 7 == 0)
            ex.collectGarbage();
    }

    running = false;
    audio.join();
    ex.collectGarbage();

    CHECK_FALSE (corrupted.load());
    CHECK (alive.load() == 1);
}
