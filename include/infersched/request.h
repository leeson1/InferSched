#pragma once

#include <cstdint>

namespace infersched {

// 逻辑时间单位：一个 tick ≈ 一次 decode step（生成一个 token 的时间）。
// 采用逻辑时钟而非 wall-clock，保证仿真可复现、可测试。
using Tick = std::uint64_t;
using RequestId = std::uint64_t;

// 请求优先级，数值越大越优先。用 enum class 防止隐式转换误用。
enum class Priority : std::uint8_t {
    Low = 0,
    Normal = 1,
    High = 2,
    Critical = 3,
};

// 请求在生命周期中的状态。
enum class RequestState : std::uint8_t {
    Queued,     // 在等待队列中
    Running,    // 正在批次中生成 token
    Finished,   // 正常完成
    TimedOut,   // 超过 deadline 被取消
    Preempted,  // 被抢占、已退回等待队列
};

// 一个推理请求。仅含调度所需的元信息（不含真实张量），保持 POD、可平凡拷贝，
// 便于在队列/批次之间按值搬运，避免引用悬挂。
struct Request {
    // —— 提交时确定的属性 ——
    RequestId     id{};
    Priority      priority{Priority::Normal};
    Tick          arrival{};            // 到达时间（由 engine 在 submit 时填）
    Tick          deadline{};           // 绝对截止时间（SLA）
    std::uint32_t prompt_tokens{};      // prefill 长度
    std::uint32_t max_output_tokens{};  // 需要生成的 token 数

    // —— 运行期状态（由 engine 维护）——
    RequestState  state{RequestState::Queued};
    std::uint32_t generated_tokens{};   // 已生成的 token 数
    Tick          first_scheduled{};    // 首次进入 Running 的时间（用于 TTFT/排队等待）
    bool          started{false};       // 是否已被调度过

    // 当前序列长度（prompt + 已生成），决定 KV Cache 占用。
    [[nodiscard]] std::uint32_t seq_len() const noexcept {
        return prompt_tokens + generated_tokens;
    }

    // 是否已生成完所有 token。
    [[nodiscard]] bool done() const noexcept {
        return generated_tokens >= max_output_tokens;
    }
};

}  // namespace infersched
