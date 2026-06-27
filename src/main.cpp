#include <cmath>
#include <cstdint>
#include <iostream>
#include <random>
#include <vector>

#include "infersched/infersched.h"

namespace {

using namespace infersched;

// 一条「未来到达」的请求：到达 tick + 请求本体。
struct Arrival {
    Tick at;
    Request request;
};

// 生成可复现的合成负载：泊松式到达 + 随机优先级 / 长度 / SLA。
std::vector<Arrival> make_workload(std::size_t count, unsigned seed) {
    std::mt19937 rng(seed);
    std::uniform_int_distribution<int> prio(0, 3);
    std::uniform_int_distribution<int> prompt_len(8, 96);
    std::uniform_int_distribution<int> output_len(16, 160);
    std::exponential_distribution<double> gap(0.4);  // 平均到达间隔 ≈ 2.5 tick

    std::vector<Arrival> work;
    work.reserve(count);
    Tick at = 0;
    for (RequestId id = 1; id <= count; ++id) {
        at += static_cast<Tick>(std::ceil(gap(rng)));

        Request r;
        r.id = id;
        r.priority = static_cast<Priority>(prio(rng));
        r.prompt_tokens = static_cast<std::uint32_t>(prompt_len(rng));
        r.max_output_tokens = static_cast<std::uint32_t>(output_len(rng));
        // SLA：约给到「输出长度的数倍 + 固定基线」的预算，制造一定超时压力。
        const Tick budget = static_cast<Tick>(r.max_output_tokens) * 4 + 80;
        r.deadline = at + budget;

        work.push_back(Arrival{at, r});
    }
    return work;
}

// 用某个引擎跑完整个负载直到收敛或触顶。
template <class Engine>
void run(Engine& engine, std::vector<Arrival> workload, const char* label) {
    constexpr Tick kMaxTicks = 1'000'000;
    std::size_t next = 0;
    while ((next < workload.size() || engine.has_work()) && engine.now() < kMaxTicks) {
        while (next < workload.size() && workload[next].at <= engine.now()) {
            engine.submit(workload[next].request);
            ++next;
        }
        engine.tick();
    }
    std::cout << "\n### 策略: " << label;
    engine.metrics().report(std::cout, engine.now());
}

}  // namespace

int main() {
    using namespace infersched;

    // 故意让 KV Cache 成为瓶颈（batch 上限放宽、block 数收紧），
    // 从而触发优先级抢占 / 换出路径。
    const EngineConfig cfg{
        .max_batch_size = 32,
        .kv_total_blocks = 96,
        .tokens_per_block = 16,
    };
    constexpr std::size_t kRequests = 200;
    constexpr unsigned kSeed = 42;

    // 同一份负载喂给不同调度策略，直观对比（静多态：编译期实例化不同引擎）。
    {
        Engine<FifoPolicy> engine(cfg);
        run(engine, make_workload(kRequests, kSeed), "FIFO 先到先服务");
    }
    {
        Engine<PriorityPolicy> engine(cfg);
        run(engine, make_workload(kRequests, kSeed), "Priority 优先级优先");
    }
    {
        Engine<EarliestDeadlinePolicy> engine(cfg);
        run(engine, make_workload(kRequests, kSeed), "EDF 最早截止优先");
    }

    return 0;
}
