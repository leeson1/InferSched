#pragma once

#include <algorithm>
#include <cstdint>

namespace infersched {

// KV Cache 资源管理器（PagedAttention 风格的 block 记账）。
//
// 以「block」为最小分配单元，每个 block 容纳固定数量 token 的 KV。
// 这里只做数量记账（够用于调度仿真），不持有真实显存；接口保留了升级为
// 真实 block-id 池的空间（allocate/release 可改为返回/接收 block 列表）。
class KVCacheManager {
public:
    KVCacheManager(std::uint32_t total_blocks, std::uint32_t tokens_per_block) noexcept
        : total_{total_blocks},
          tokens_per_block_{tokens_per_block == 0 ? 1 : tokens_per_block},
          free_{total_blocks} {}

    // 容纳 token_count 个 token 所需的 block 数（向上取整）。
    [[nodiscard]] std::uint32_t blocks_needed(std::uint32_t token_count) const noexcept {
        return (token_count + tokens_per_block_ - 1) / tokens_per_block_;
    }

    [[nodiscard]] bool can_allocate(std::uint32_t blocks) const noexcept {
        return blocks <= free_;
    }

    // 尝试分配 blocks 个 block，资源不足返回 false（不改变状态）。
    [[nodiscard]] bool allocate(std::uint32_t blocks) noexcept {
        if (blocks > free_) {
            return false;
        }
        free_ -= blocks;
        return true;
    }

    // 归还 blocks 个 block，做上界保护防止记账漂移。
    void release(std::uint32_t blocks) noexcept {
        free_ = std::min(total_, free_ + blocks);
    }

    [[nodiscard]] std::uint32_t total() const noexcept { return total_; }
    [[nodiscard]] std::uint32_t used() const noexcept { return total_ - free_; }
    [[nodiscard]] std::uint32_t free_blocks() const noexcept { return free_; }
    [[nodiscard]] std::uint32_t tokens_per_block() const noexcept { return tokens_per_block_; }

    [[nodiscard]] double utilization() const noexcept {
        return total_ == 0 ? 0.0 : static_cast<double>(used()) / total_;
    }

private:
    std::uint32_t total_;
    std::uint32_t tokens_per_block_;
    std::uint32_t free_;
};

}  // namespace infersched
