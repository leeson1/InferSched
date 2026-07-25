# InferSched

InferSched 是一个用 C++20 实现的迷你 LLM 推理请求调度仿真器。它不执行真实模型推理，而是使用离散逻辑时钟模拟推理服务中的请求排队、continuous batching、SLA 超时、优先级抢占和 KV Cache 资源分配。

项目目标是用较少的代码展示 LLM 推理调度层的核心机制，并支持可复现的策略对比和单元测试。

## 已实现功能

- FIFO、优先级和 EDF（Earliest Deadline First）三种调度策略
- continuous batching：每个 tick 都可以加入或移除请求
- 请求 deadline 检查，排队或执行超时后自动取消
- PagedAttention 风格的 KV Cache block 数量记账
- KV Cache 不足时的请求抢占、资源回收和重新排队
- 逻辑时钟，可复现地模拟请求到达和 token 生成
- 完成率、抢占次数、P50/P99 延迟、吞吐、批大小和 Cache 利用率统计
- 不依赖测试框架的轻量单元测试

## 工作原理

```text
合成请求负载
      │
      ▼
RequestQueue ── 调度策略决定出队顺序
      │
      ▼
    Engine ◀────▶ KVCacheManager
      │
      ▼
BatchExecutor ── 每个 tick 为每个运行请求生成一个 token
      │
      ├── 完成：回收 KV Cache
      ├── 超时：取消并回收 KV Cache
      └── 抢占：保留生成进度，回收资源并重新排队
      │
      ▼
    Metrics
```

一个 tick 的执行顺序：

1. 清理等待队列和运行批次中的超时请求。
2. 按调度策略选择请求，并为其 prompt 分配 KV Cache。
3. 在批大小和 KV Cache 容量允许的范围内填充运行批次。
4. 为批次中的每个请求执行一次 decode step。
5. 请求跨越 block 边界时动态申请新的 KV block。
6. 回收完成、超时或被抢占请求的资源，并采样指标。

这里的一个 decode step 只增加 `generated_tokens`，不执行真实的 prefill、模型计算或 GPU 操作。

## 调度策略

调度策略通过 C++20 concept 和模板参数注入，使用编译期静态多态：

```cpp
Engine<FifoPolicy> fifo(config);
Engine<PriorityPolicy> priority(config);
Engine<EarliestDeadlinePolicy> edf(config);
```

- `FifoPolicy`：到达时间更早的请求优先。
- `PriorityPolicy`：优先级更高的请求优先，同优先级按 FIFO 排序。
- `EarliestDeadlinePolicy`：deadline 更近的请求优先。

自定义策略只需提供：

```cpp
struct CustomPolicy {
    static bool prefer(const Request& a, const Request& b) noexcept {
        // 返回 true 表示 a 应当先于 b 调度。
        return a.arrival < b.arrival;
    }
};
```

## KV Cache 模型

`KVCacheManager` 只记录 block 数量，不分配真实显存。序列占用的 block 数按下面的方式向上取整：

```text
blocks = ceil((prompt_tokens + generated_tokens) / tokens_per_block)
```

请求首次进入运行批次时分配 prompt 所需的全部 block；生成过程中跨越 block 边界时再申请一个 block。请求完成、超时或被抢占时释放当前占用的全部 block。

## 目录结构

```text
InferSched/
├── .devcontainer/
│   ├── Dockerfile      # Earthly 与 VS Code 共用的工具链和依赖
│   └── devcontainer.json
├── include/infersched/
│   ├── request.h       # 请求属性、状态和逻辑时间类型
│   ├── clock.h         # 时钟 concept 与逻辑时钟
│   ├── policy.h        # 调度和抢占策略
│   ├── queue.h         # 策略驱动的有序等待队列
│   ├── kv_cache.h      # KV Cache block 记账
│   ├── batch.h         # continuous batch 执行器
│   ├── metrics.h       # 指标采集与报告
│   ├── engine.h        # 调度主循环
│   └── infersched.h    # 公共聚合头文件
├── src/main.cpp        # 合成负载与策略对比示例
├── tests/test_main.cpp # 单元测试
├── Earthfile           # 容器化构建、测试和 lint
├── Makefile            # 构建入口
└── .clang-tidy         # Clang-Tidy 静态检查配置
```

核心实现位于头文件中，目前没有 HTTP Server 或真实模型执行层。

## VS Code 开发环境

项目提供 Dev Container 配置。VS Code 在容器中运行 C/C++ 扩展，因此补全、跳转、
错误诊断和调试都使用 Ubuntu 24.04、GCC 13、C++20 以及容器内的依赖，不要求宿主机
安装相同版本的编译器或 Boost。

1. 安装并启动 Docker。
2. 使用 VS Code 打开项目。
3. 从命令面板执行 `Dev Containers: Reopen in Container`。

首次打开需要构建开发镜像。进入容器后可使用以下命令快速验证环境：

```bash
make compile
make compile-test
```

`.devcontainer/Dockerfile` 是开发和构建依赖的唯一来源；Earthfile 的 `+deps` 目标
通过 `FROM DOCKERFILE` 直接复用它。以后添加或升级依赖时只需修改这一个 Dockerfile。

## 构建与测试

项目默认通过 Earthly 在 Linux 容器中构建，因此宿主机不需要安装完整的 C++ 工具链：

```bash
make          # 构建 Linux 可执行文件 ./inferSched
make test     # 编译并运行单元测试
make lint     # 运行 Clang-Tidy
make all      # 构建、lint 和测试
make docker   # 构建 infersched:latest 镜像
```

在容器内直接运行仿真：

```bash
earthly +run
```

`make` 生成的是 Linux 可执行文件。在 macOS 上不能直接运行该文件；如需本机构建，可以使用支持 C++20 的编译器：

```bash
c++ -std=c++20 -O2 -Wall -Wextra -Iinclude \
    -o inferSched src/main.cpp -lpthread
./inferSched
```

## 示例负载

`src/main.cpp` 使用固定随机种子生成 200 个请求。请求具有随机优先级、prompt 长度、输出长度和到达间隔，然后分别使用 FIFO、Priority 和 EDF 策略运行，输出类似以下指标：

- 请求完成数、超时数和完成率
- 抢占次数
- 端到端延迟 P50/P99
- 排队等待时间 P50/P99
- decode 吞吐（token/tick）
- 平均和峰值批大小
- 平均和峰值 KV Cache 利用率

## 已知限制

- 当前只进行调度仿真，不执行真实模型、prefill 或 GPU 计算。
- KV Cache 只记录 block 数量，不保存真实 block ID 或 KV 数据。
- 抢占会释放请求的全部 KV block，但只保留 token 生成进度，恢复成本未建模。
- 调度顺序（FIFO/EDF）与抢占资格（优先级）不一致时，重负载下低优先级请求可能持续被抢占而饥饿（行为正确、可结束，但不保证公平）。
- 等待队列基于有序 `std::vector`，弹出最优请求为 O(1)，插入和超时扫描为 O(n)。

## 后续方向

- 引入抗饥饿机制（如等待时长老化 / 抢占配额），完善公平性
- 分离调度优先级与抢占资格，完善策略组合语义
- 模拟 prefill/decode 两阶段执行和不同计算成本
- 使用真实 block ID 管理 KV Cache，并模拟 swap-out/swap-in 成本
- 增加命令行配置、压测输入和结构化指标输出
- 增加 HTTP/gRPC 请求入口和真实推理后端适配层
