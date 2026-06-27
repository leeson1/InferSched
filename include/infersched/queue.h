#pragma once

#include <algorithm>
#include <utility>
#include <vector>

#include "infersched/policy.h"
#include "infersched/request.h"

namespace infersched {

// 优先级等待队列。排序由模板参数 Policy 在编译期决定（静多态）。
//
// 内部维护一个按「偏好升序」排列的 vector：最该被调度的请求放在尾部，
// 因此 peek/pop 为 O(1)，插入为 O(n)（二分定位 + 移动）。对于调度器这种
// 队列规模有限的场景足够；若需更高吞吐可整体替换为 d-ary heap，对外接口不变。
template <SchedulingPolicy Policy>
class RequestQueue {
public:
    [[nodiscard]] bool empty() const noexcept { return reqs_.empty(); }
    [[nodiscard]] std::size_t size() const noexcept { return reqs_.size(); }

    // 入队，维持有序不变量。
    void push(Request r) {
        const auto pos = std::upper_bound(reqs_.begin(), reqs_.end(), r, less);
        reqs_.insert(pos, std::move(r));
    }

    // 查看最该被调度的请求（调用前需保证非空）。
    [[nodiscard]] const Request& peek_best() const noexcept { return reqs_.back(); }

    // 取出最该被调度的请求。
    Request pop_best() {
        Request r = std::move(reqs_.back());
        reqs_.pop_back();
        return r;
    }

    // 清理所有已超过 deadline 的等待请求，逐个交给 sink 处理（计入超时指标）。
    // 返回被清理的数量。保持剩余元素的有序性。
    template <class Sink>
    std::size_t expire(Tick now, Sink&& sink) {
        std::size_t expired = 0;
        std::vector<Request> kept;
        kept.reserve(reqs_.size());
        for (auto& r : reqs_) {
            if (r.deadline <= now) {
                r.state = RequestState::TimedOut;
                sink(std::move(r));
                ++expired;
            } else {
                kept.push_back(std::move(r));
            }
        }
        reqs_.swap(kept);
        return expired;
    }

private:
    // 「a 偏好低于 b」⇔ b 比 a 更应被调度。用于升序插入，使最优者落在尾部。
    static bool less(const Request& a, const Request& b) noexcept {
        return Policy::prefer(b, a);
    }

    std::vector<Request> reqs_;
};

}  // namespace infersched
