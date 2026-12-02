#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <unordered_map>

namespace nosso::hle {

struct SvcContext {
    std::array<uint64_t, 31> x{};
    std::array<uint64_t, 32> fp{};
    uint64_t pc{0};
    uint64_t sp{0};
    bool n{false};
    bool z{false};
    bool c{false};
    bool v{false};
};

enum class SvcResult : uint8_t {
    Handled,
    NotImplemented,
    InvalidCall
};

class SvcDispatcher final {
public:
    using Handler = std::function<SvcResult(SvcContext&)>;

    bool registerHandler(uint32_t svcId, Handler handler);
    bool unregisterHandler(uint32_t svcId);
    SvcResult dispatch(uint32_t svcId, SvcContext& context) const;
    size_t handlerCount() const noexcept;
    void clear() noexcept;

private:
    std::unordered_map<uint32_t, Handler> handlers_;
};

} // namespace nosso::hle
