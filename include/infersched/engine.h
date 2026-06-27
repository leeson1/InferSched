#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>

#include "infersched/batch.h"
#include "infersched/clock.h"
#include "infersched/kv_cache.h"
#include "infersched/metrics.h"
#include "infersched/policy.h"
#include "infersched/queue.h"
#include "infersched/request.h"

namespace infersched {

// 引擎配置。
struct EngineConfig {
    std::size_t   max_batch_size = 16;   // 并发运行请求数上限（模拟 GPU 批大小）
    std::uint32_t kv_total_blocks = 256;  // KV Cache 总 block 数
    std::uint32_t tokens_per_block = 16;  // 每个 block 容纳的 token 数
};

// 调度引擎：把队列、调度策略、KV Cache、批次执行、指标编排成一个 tick 循环。
//
// 三个维度均为模板参数（静多态）：
//   Sched   —— 等待队列的调度策略
//   Preempt —— 资源紧张时的抢占牺牲策略
//   Clock   —— 时钟实现（默认逻辑时钟）
template <SchedulingPolicy Sched,
          PreemptionPolicy Preempt = DefaultPreemption,
          ClockLike Clock = LogicalClock>
class Engine {
public:
    explicit Engine(EngineConfig cfg)
        : cfg_{cfg}, exec_{cfg.max_batch_size}, kv_{cfg.kv_total_blocks, cfg.tokens_per_block} {}

    [[nodiscard]] Tick now() const noexcept { return clock_.now(); }
    [[nodiscard]] bool has_work() const noexcept { return queue_.size() > 0 || exec_.size() > 0; }
    [[nodiscard]] const Metrics& metrics() const noexcept { return metrics_; }

    // 提交一个请求。到达时间取当前 tick；deadline 由调用方按绝对 tick 设置。
    void submit(Request r) {
        r.arrival = clock_.now();
        r.state = RequestState::Queued;
        metrics_.on_submit();
        queue_.push(std::move(r));
    }

    // 推进一个调度周期，随后时钟 +1。
    void tick() {
        const Tick t = clock_.now();

        // (1) 清理等待队列与运行集合中已超时的请求，回收资源。
        queue_.expire(t, [&](Request&& r) { metrics_.on_timeout(r, t); });
        expire_running(t);

        // (2) 在批大小与 KV 容量允许下，尽量多地把队首请求送入运行（必要时抢占）。
        schedule(t);

        // (3) 推进一个 decode step，处理完成 / 抢占，并统计吞吐。
        const std::size_t produced = exec_.decode_step(
            [&](Request& r) { return grow(r); },
            [&](Request&& r) { release_for(r); metrics_.on_finish(r, t); },
            [&](Request&& r) { requeue_preempted(std::move(r)); });
        metrics_.add_tokens(produced);

        // (4) 采样可观测指标并推进时钟。
        metrics_.sample_cache(kv_.utilization());
        metrics_.sample_batch(exec_.size());
        clock_.advance();
    }

private:
    // 调度阶段：贪心地把最优请求送入运行集合。
    void schedule(Tick t) {
        while (!queue_.empty() && !exec_.full()) {
            Request r = queue_.pop_best();
            const std::uint32_t need = kv_.blocks_needed(r.seq_len());

            // 反复抢占「优先级更低、最该牺牲」的运行请求，直到腾出足够 KV 或无可抢占者。
            while (!kv_.can_allocate(need) && try_evict_for(r, t)) {
            }
            if (!kv_.can_allocate(need)) {
                queue_.push(std::move(r));  // 仍无法满足资源，放回队列，本 tick 停止调度
                break;
            }

            (void)kv_.allocate(need);
            if (!r.started) {
                r.started = true;
                r.first_scheduled = t;
                metrics_.on_first_schedule(r, t);
            }
            exec_.admit(std::move(r));
        }
    }

    // decode 前的扩容钩子：若生成下一个 token 会跨越 block 边界则预留资源。
    // 返回 false 表示资源不足，调用方据此抢占该请求。
    bool grow(Request& r) {
        const std::uint32_t have = kv_.blocks_needed(r.seq_len());
        const std::uint32_t need = kv_.blocks_needed(r.seq_len() + 1);
        const std::uint32_t delta = need - have;
        if (delta == 0) {
            return true;
        }
        return kv_.allocate(delta);
    }

    // 为即将运行的 incoming 腾空间：抢占一个「优先级更低且最该被牺牲」的运行请求。
    // 成功返回 true。只抢占严格低于 incoming 优先级者，避免互相抢占导致 livelock。
    bool try_evict_for(const Request& incoming, Tick /*t*/) {
        auto& run = exec_.running();
        std::size_t victim = run.size();
        for (std::size_t i = 0; i < run.size(); ++i) {
            if (static_cast<int>(run[i].priority) >= static_cast<int>(incoming.priority)) {
                continue;
            }
            if (victim == run.size() || Preempt::more_evictable(run[i], run[victim])) {
                victim = i;
            }
        }
        if (victim == run.size()) {
            return false;
        }
        Request v = std::move(run[victim]);
        run.erase(run.begin() + static_cast<std::ptrdiff_t>(victim));
        requeue_preempted(std::move(v));
        return true;
    }

    // 清理运行集合中已超 deadline 的请求并回收其 KV。
    void expire_running(Tick t) {
        auto& run = exec_.running();
        std::vector<Request> kept;
        kept.reserve(run.size());
        for (auto& r : run) {
            if (r.deadline <= t) {
                r.state = RequestState::TimedOut;
                release_for(r);
                metrics_.on_timeout(r, t);
            } else {
                kept.push_back(std::move(r));
            }
        }
        run.swap(kept);
    }

    // 把被抢占的请求换出：回收 KV、保留已生成进度（模拟 swap-out），退回等待队列。
    void requeue_preempted(Request r) {
        release_for(r);
        r.state = RequestState::Queued;
        metrics_.on_preempt();
        queue_.push(std::move(r));
    }

    // 回收某请求当前占用的全部 KV block。
    void release_for(const Request& r) {
        kv_.release(kv_.blocks_needed(r.seq_len()));
    }

    EngineConfig cfg_;
    Clock clock_{};
    RequestQueue<Sched> queue_{};
    BatchExecutor exec_;
    KVCacheManager kv_;
    Metrics metrics_{};
};

}  // namespace infersched
