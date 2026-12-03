#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>

namespace sound
{
// The producer and consumer own separate cursors. Neither waits for the other.
template <typename Item, std::uint32_t capacity>
class Ring
{
public:
    static_assert(capacity > 0 && (capacity & (capacity - 1)) == 0);
    static_assert(std::atomic<std::uint32_t>::is_always_lock_free);

    template <typename Fill>
    std::uint32_t write(std::uint32_t requested, Fill fill)
    {
        const auto first = writeHead.load(std::memory_order_relaxed);
        const auto used = first - readHead.load(std::memory_order_acquire);
        const auto size = std::min(requested, capacity - used);
        for (std::uint32_t i = 0; i < size; ++i)
            fill(items[(first + i) & (capacity - 1)], i);
        writeHead.store(first + size, std::memory_order_release);
        return size;
    }

    template <typename Read>
    std::uint32_t read(std::uint32_t requested, Read consume)
    {
        const auto first = readHead.load(std::memory_order_relaxed);
        const auto size = std::min(requested, writeHead.load(std::memory_order_acquire) - first);
        for (std::uint32_t i = 0; i < size; ++i)
            consume(items[(first + i) & (capacity - 1)], i);
        readHead.store(first + size, std::memory_order_release);
        return size;
    }

private:
    std::array<Item, capacity> items{};
    alignas(64) std::atomic<std::uint32_t> writeHead{};
    alignas(64) std::atomic<std::uint32_t> readHead{};
};
}
