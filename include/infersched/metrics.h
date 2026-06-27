#pragma once

#include <algorithm>
#include <cstdint>
#include <iomanip>
#include <ostream>
#include <vector>

#include "infersched/request.h"

namespace infersched {

// 指标采集器：吞吐、延迟分位数、超时率、抢占次数、批大小与 KV 利用率。
class Metrics {
public:
    void on_submit() noexcept { ++submitted_; }
    void on_preempt() noexcept { ++preemptions_; }

    void on_first_schedule(const Request& r, Tick now) {
        waits_.push_back(now - r.arrival);
    }

    void on_finish(const Request& r, Tick now) {
        ++finished_;
        latencies_.push_back(now - r.arrival);
        output_tokens_ += r.generated_tokens;
    }

    void on_timeout(const Request& /*r*/, Tick /*now*/) noexcept { ++timed_out_; }

    void add_tokens(std::size_t n) noexcept { decoded_tokens_ += n; }

    void sample_cache(double utilization) noexcept {
        cache_util_sum_ += utilization;
        cache_util_peak_ = std::max(cache_util_peak_, utilization);
        ++cache_samples_;
    }

    void sample_batch(std::size_t running) noexcept {
        batch_sum_ += running;
        batch_peak_ = std::max<std::size_t>(batch_peak_, running);
        ++batch_samples_;
    }

    void report(std::ostream& os, Tick total_ticks) const {
        os << "\n================ InferSched 仿真报告 ================\n";
        os << "总时长(tick)        : " << total_ticks << '\n';
        os << "提交请求            : " << submitted_ << '\n';
        os << "完成 / 超时         : " << finished_ << " / " << timed_out_;
        if (submitted_ > 0) {
            os << "  (完成率 " << percent(finished_, submitted_) << "%)";
        }
        os << '\n';
        os << "抢占次数            : " << preemptions_ << '\n';

        os << "\n-- 延迟（完成请求，单位 tick）--\n";
        os << "  端到端 P50 / P99  : " << pct(latencies_, 50) << " / " << pct(latencies_, 99) << '\n';
        os << "  排队等待 P50/P99  : " << pct(waits_, 50) << " / " << pct(waits_, 99) << '\n';

        os << "\n-- 吞吐与资源 --\n";
        if (total_ticks > 0) {
            os << "  解码吞吐          : " << std::fixed << std::setprecision(2)
               << static_cast<double>(decoded_tokens_) / total_ticks << " token/tick\n";
        }
        os << "  平均 / 峰值批大小 : " << std::fixed << std::setprecision(2) << avg(batch_sum_, batch_samples_)
           << " / " << batch_peak_ << '\n';
        os << "  平均 / 峰值 KV 利用率: " << std::fixed << std::setprecision(1)
           << avg(cache_util_sum_, cache_samples_) * 100 << "% / " << cache_util_peak_ * 100 << "%\n";
        os << "====================================================\n";
    }

private:
    static double percent(std::uint64_t a, std::uint64_t b) {
        return b == 0 ? 0.0 : 100.0 * static_cast<double>(a) / static_cast<double>(b);
    }

    static double avg(double sum, std::uint64_t n) { return n == 0 ? 0.0 : sum / static_cast<double>(n); }
    static double avg(std::size_t sum, std::uint64_t n) {
        return n == 0 ? 0.0 : static_cast<double>(sum) / static_cast<double>(n);
    }

    // 最近秩（nearest-rank）分位数：p ∈ [0,100]。
    static Tick pct(std::vector<Tick> v, double p) {
        if (v.empty()) {
            return 0;
        }
        std::sort(v.begin(), v.end());
        const auto idx = static_cast<std::size_t>(p / 100.0 * static_cast<double>(v.size() - 1) + 0.5);
        return v[std::min(idx, v.size() - 1)];
    }

    std::uint64_t submitted_{0};
    std::uint64_t finished_{0};
    std::uint64_t timed_out_{0};
    std::uint64_t preemptions_{0};
    std::uint64_t decoded_tokens_{0};
    std::uint64_t output_tokens_{0};

    std::vector<Tick> latencies_;
    std::vector<Tick> waits_;

    double cache_util_sum_{0.0};
    double cache_util_peak_{0.0};
    std::uint64_t cache_samples_{0};

    std::size_t batch_sum_{0};
    std::size_t batch_peak_{0};
    std::uint64_t batch_samples_{0};
};

}  // namespace infersched
