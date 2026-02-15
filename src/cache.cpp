#include <calc/cache.h>

namespace calc {

std::optional<CalcValue> Cache::find(const Request& request) const
{
    const CacheKey key = CacheKey::from_request(request);
    const auto it = storage_.find(key);
    if (it == storage_.end()) {
        return std::nullopt;
    }
    return it->second;
}

void Cache::insert(const Request& request, CalcValue value)
{
    const CacheKey key = CacheKey::from_request(request);
    storage_.insert_or_assign(key, std::move(value));
}

void Cache::clear() noexcept
{
    storage_.clear();
}

std::size_t Cache::size() const noexcept
{
    return storage_.size();
}

} // namespace calc
