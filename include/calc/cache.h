#pragma once
#ifndef CALC_CACHE_H
#define CALC_CACHE_H

#include <calc/calculator.h>
#include <calc/request.h>

#include <cstddef>
#include <functional>
#include <optional>
#include <unordered_map>
#include <utility>

namespace calc {

struct CacheKey {
    Operation op = Operation::add;
    std::int64_t a = 0;
    std::int64_t b = 0;
    bool has_b = false;

    static CacheKey from_request(const Request& request) noexcept
    {
        CacheKey key {};
        key.op = request.op;
        key.a = request.a;

        if (request.b.has_value()) {
            key.has_b = true;
            key.b = request.b.value();

            if (key.op == Operation::add || key.op == Operation::mul) {
                if (key.b < key.a) {
                    std::swap(key.b, key.a);
                }
            }
        }

        return key;
    }

    bool operator==(const CacheKey& other) const noexcept
    {
        return op == other.op && a == other.a && b == other.b && has_b == other.has_b;
    }
};

struct CacheKeyHash {
    std::size_t operator()(const CacheKey& key) const noexcept
    {
        std::size_t seed = 0;
        seed = combine(seed, static_cast<std::size_t>(key.op));
        seed = combine(seed, std::hash<std::int64_t>()(key.a));
        seed = combine(seed, std::hash<std::int64_t>()(key.b));
        seed = combine(seed, std::hash<bool>()(key.has_b));
        return seed;
    }

private:
    static std::size_t combine(std::size_t seed, std::size_t value) noexcept
    {
        return seed ^ (value + static_cast<std::size_t>(0x9e3779b97f4a7c15ULL) + (seed << 6U) + (seed >> 2U));
    }
};

class Cache {
public:
    std::optional<CalcValue> find(const Request& request) const;
    void insert(const Request& request, CalcValue value);
    void clear() noexcept;
    std::size_t size() const noexcept;

private:
    std::unordered_map<CacheKey, CalcValue, CacheKeyHash> storage_;
};

} // namespace calc

#endif // CALC_CACHE_H
