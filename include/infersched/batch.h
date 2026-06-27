#pragma once

#include <cstddef>
#include <utility>
#include <vector>

#include "infersched/request.h"

namespace infersched {

// 批次执行器：持有当前正在运行（continuous batching）的请求集合，
// 每个 tick 推进一个 decode step。它不直接管理 KV 资源，而是通过注入的
// 回调把「是否还能为某请求扩容」的决策交给上层 engine，从而保持职责单一。
class BatchExecutor {
public:
    explicit BatchExecutor(std::size_t max_batch_size) noexcept
        : max_batch_size_{max_batch_size} {}

    [[nodiscard]] std::size_t size() const noexcept { return running_.size(); }
    [[nodiscard]] bool full() const noexcept { return running_.size() >= max_batch_size_; }
    [[nodiscard]] std::size_t max_batch_size() const noexcept { return max_batch_size_; }

    // 直接访问运行集合，供 engine 做超时清理 / 抢占选择。
    [[nodiscard]] std::vector<Request>& running() noexcept { return running_; }
    [[nodiscard]] const std::vector<Request>& running() const noexcept { return running_; }

    // 纳入一个请求开始运行。
    void admit(Request r) {
        r.state = RequestState::Running;
        running_.push_back(std::move(r));
    }

    // 推进一个 decode step：每个运行中的请求尝试生成 1 个 token。
    //   grow(req)        —— 生成前调用：若跨越 block 边界需扩容，则尝试预留资源；
    //                       返回 false 表示资源不足，该请求本步被抢占。
    //   on_finish(req)   —— 请求生成完毕时回调（资源回收由上层负责）。
    //   on_preempt(req)  —— 请求因资源不足被抢占时回调。
    // 返回本步成功生成 token 的请求数（用于吞吐统计）。
    template <class GrowFn, class FinishSink, class PreemptSink>
    std::size_t decode_step(GrowFn&& grow, FinishSink&& on_finish, PreemptSink&& on_preempt) {
        std::size_t produced = 0;
        std::vector<Request> kept;
        kept.reserve(running_.size());

        for (auto& r : running_) {
            if (!grow(r)) {
                r.state = RequestState::Preempted;
                on_preempt(std::move(r));
                continue;
            }
            ++r.generated_tokens;
            ++produced;
            if (r.done()) {
                r.state = RequestState::Finished;
                on_finish(std::move(r));
            } else {
                kept.push_back(std::move(r));
            }
        }

        running_.swap(kept);
        return produced;
    }

private:
    std::size_t max_batch_size_;
    std::vector<Request> running_;
};

}  // namespace infersched
