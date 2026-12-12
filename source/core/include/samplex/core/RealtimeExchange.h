#pragma once

#include <atomic>
#include <memory>
#include <vector>

namespace samplex::core
{

/** Hands a shared object from the message thread to the audio thread without locks
    or allocation on the audio thread, and frees retired objects only on the message thread.

    Audio thread:   auto* obj = exchange.acquire(); ... use obj ...; exchange.release();
    Message thread: exchange.publish (newObject); exchange.collectGarbage();

    Safety argument: the audio thread announces the pointer it is about to use in `inUse`
    and then re-checks `current`. The message thread only frees an object that is neither
    `current` nor announced in `inUse`. All atomics use sequentially consistent ordering,
    so an object that passed both checks can no longer be picked up by the audio thread. */
template <typename T>
class RealtimeExchange
{
public:
    RealtimeExchange() = default;
    RealtimeExchange (const RealtimeExchange&) = delete;
    RealtimeExchange& operator= (const RealtimeExchange&) = delete;

    ~RealtimeExchange() = default; // owner must stop the audio thread first

    // Audio thread ------------------------------------------------------------
    [[nodiscard]] T* acquire() noexcept
    {
        for (;;)
        {
            T* p = current.load();
            inUse.store (p);

            if (current.load() == p)
                return p;
        }
    }

    void release() noexcept { inUse.store (nullptr); }

    // Message thread ----------------------------------------------------------
    void publish (std::shared_ptr<T> object)
    {
        T* raw = object.get();

        if (object != nullptr)
            owned.push_back (std::move (object));

        current.store (raw);
        collectGarbage();
    }

    /** Frees objects the audio thread can no longer see. Call regularly (e.g. from a timer). */
    void collectGarbage()
    {
        T* cur = current.load();
        T* used = inUse.load();

        std::erase_if (owned, [cur, used] (const std::shared_ptr<T>& o)
        {
            return o.get() != cur && o.get() != used;
        });
    }

    /** Message-thread view of the current object. */
    [[nodiscard]] std::shared_ptr<T> getCurrent() const
    {
        T* cur = current.load();

        for (const auto& o : owned)
            if (o.get() == cur)
                return o;

        return nullptr;
    }

    [[nodiscard]] size_t numOwned() const noexcept { return owned.size(); }

private:
    std::atomic<T*> current { nullptr };
    std::atomic<T*> inUse { nullptr };
    std::vector<std::shared_ptr<T>> owned; // message thread only
};

} // namespace samplex::core
