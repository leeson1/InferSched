// 轻量单元测试：不引入外部框架，仅用断言宏，便于在容器里 make compile-test 直接跑。
#include <cstdlib>
#include <iostream>

#include "infersched/infersched.h"

namespace {

int g_failures = 0;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            std::cerr << "FAIL: " << #cond << " @ " << __FILE__ << ':'    \
                      << __LINE__ << '\n';                                \
            ++g_failures;                                                 \
        }                                                                 \
    } while (0)

using namespace infersched;

Request make(RequestId id, Priority p, Tick arrival, Tick deadline,
             std::uint32_t prompt = 16, std::uint32_t out = 16) {
    Request r;
    r.id = id;
    r.priority = p;
    r.arrival = arrival;
    r.deadline = deadline;
    r.prompt_tokens = prompt;
    r.max_output_tokens = out;
    return r;
}

void test_kv_cache() {
    KVCacheManager kv(10, 16);
    CHECK(kv.blocks_needed(0) == 0);
    CHECK(kv.blocks_needed(1) == 1);
    CHECK(kv.blocks_needed(16) == 1);
    CHECK(kv.blocks_needed(17) == 2);
    CHECK(kv.allocate(4));
    CHECK(kv.used() == 4);
    CHECK(!kv.allocate(7));   // 只剩 6，分配失败且不改变状态
    CHECK(kv.free_blocks() == 6);
    kv.release(4);
    CHECK(kv.used() == 0);
    kv.release(99);           // 上界保护
    CHECK(kv.free_blocks() == 10);
}

void test_priority_queue_order() {
    RequestQueue<PriorityPolicy> q;
    q.push(make(1, Priority::Low, 0, 1000));
    q.push(make(2, Priority::Critical, 5, 1000));
    q.push(make(3, Priority::Normal, 1, 1000));
    CHECK(q.size() == 3);
    CHECK(q.pop_best().id == 2);  // Critical 最先
    CHECK(q.pop_best().id == 3);  // Normal 次之
    CHECK(q.pop_best().id == 1);  // Low 最后
    CHECK(q.empty());
}

void test_fifo_queue_order() {
    RequestQueue<FifoPolicy> q;
    q.push(make(1, Priority::Low, 30, 1000));
    q.push(make(2, Priority::Critical, 10, 1000));  // 高优先级但更晚？不，更早
    q.push(make(3, Priority::Normal, 20, 1000));
    CHECK(q.pop_best().id == 2);  // arrival=10 最早
    CHECK(q.pop_best().id == 3);  // arrival=20
    CHECK(q.pop_best().id == 1);  // arrival=30
}

void test_queue_expire() {
    RequestQueue<FifoPolicy> q;
    q.push(make(1, Priority::Normal, 0, 5));
    q.push(make(2, Priority::Normal, 0, 100));
    int expired = 0;
    q.expire(10, [&](Request&& r) {
        ++expired;
        CHECK(r.id == 1);
        CHECK(r.state == RequestState::TimedOut);
    });
    CHECK(expired == 1);
    CHECK(q.size() == 1);
    CHECK(q.peek_best().id == 2);
}

void test_engine_completes_all() {
    // 资源充裕、deadline 宽松：所有请求都应正常完成，无超时。
    EngineConfig cfg{.max_batch_size = 8, .kv_total_blocks = 1024, .tokens_per_block = 16};
    Engine<PriorityPolicy> engine(cfg);
    for (RequestId id = 1; id <= 20; ++id) {
        engine.submit(make(id, Priority::Normal, 0, 100000, 16, 8));
    }
    Tick guard = 0;
    while (engine.has_work() && guard++ < 100000) {
        engine.tick();
    }
    CHECK(!engine.has_work());
}

}  // namespace

int main() {
    test_kv_cache();
    test_priority_queue_order();
    test_fifo_queue_order();
    test_queue_expire();
    test_engine_completes_all();

    if (g_failures == 0) {
        std::cout << "All tests passed.\n";
        return EXIT_SUCCESS;
    }
    std::cerr << g_failures << " check(s) failed.\n";
    return EXIT_FAILURE;
}
