#pragma once

#include <concepts>

#include "infersched/request.h"

namespace infersched {

// —— 调度策略概念 ——
// prefer(a, b) == true 表示「等待队列里 a 应比 b 更早被调度」。
// 通过模板参数注入策略 → 编译期多态、零虚函数开销；新增策略只需满足此 concept。
template <class P>
concept SchedulingPolicy = requires(const Request& a, const Request& b) {
    { P::prefer(a, b) } -> std::same_as<bool>;
};

// —— 抢占策略概念 ——
// more_evictable(a, b) == true 表示「资源紧张时 a 比 b 更应被牺牲（换出）」。
template <class P>
concept PreemptionPolicy = requires(const Request& a, const Request& b) {
    { P::more_evictable(a, b) } -> std::same_as<bool>;
};

// ============================================================
// 内置调度策略（均为无状态空类型，prefer 为静态函数）
// ============================================================

// 先到先服务：纯按到达顺序。
struct FifoPolicy {
    static bool prefer(const Request& a, const Request& b) noexcept {
        return a.arrival < b.arrival;
    }
};

// 优先级优先：高优先级抢先，同级回退到 FIFO。
struct PriorityPolicy {
    static bool prefer(const Request& a, const Request& b) noexcept {
        if (a.priority != b.priority) {
            return static_cast<int>(a.priority) > static_cast<int>(b.priority);
        }
        return a.arrival < b.arrival;
    }
};

// 最早截止优先（EDF）：更贴近 SLA 调度，deadline 近者先行。
struct EarliestDeadlinePolicy {
    static bool prefer(const Request& a, const Request& b) noexcept {
        if (a.deadline != b.deadline) {
            return a.deadline < b.deadline;
        }
        return a.arrival < b.arrival;
    }
};

// 默认抢占策略：优先牺牲低优先级；同级则牺牲 deadline 更宽松者。
struct DefaultPreemption {
    static bool more_evictable(const Request& a, const Request& b) noexcept {
        if (a.priority != b.priority) {
            return static_cast<int>(a.priority) < static_cast<int>(b.priority);
        }
        return a.deadline > b.deadline;
    }
};

static_assert(SchedulingPolicy<FifoPolicy>);
static_assert(SchedulingPolicy<PriorityPolicy>);
static_assert(SchedulingPolicy<EarliestDeadlinePolicy>);
static_assert(PreemptionPolicy<DefaultPreemption>);

}  // namespace infersched
