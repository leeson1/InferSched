#pragma once

#include <concepts>

#include "infersched/request.h"

namespace infersched {

// 时钟概念（静多态约束）：能读取当前 tick、能向前推进。
// engine 以模板参数注入时钟，后续可替换为真实 wall-clock 时钟而无需改动逻辑。
template <class C>
concept ClockLike = requires(C clock, const C const_clock) {
    { const_clock.now() } -> std::convertible_to<Tick>;
    { clock.advance(Tick{}) } -> std::same_as<void>;
};

// 逻辑时钟：以离散 tick 步进。可复现、可测试，是仿真器的默认时钟。
class LogicalClock {
public:
    [[nodiscard]] Tick now() const noexcept { return now_; }
    void advance(Tick delta = 1) noexcept { now_ += delta; }

private:
    Tick now_{0};
};

static_assert(ClockLike<LogicalClock>);

}  // namespace infersched
