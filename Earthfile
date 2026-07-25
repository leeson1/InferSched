VERSION 0.8

# 未显式选择构建环境的编排目标使用此基础镜像。
FROM ubuntu:24.04

# 编译工具链与开发依赖只在 .devcontainer/Dockerfile 中维护。
# Earthly 与 VS Code Dev Containers 因此使用完全相同的 Ubuntu、GCC、Boost 和 clang 工具。
deps:
    FROM DOCKERFILE -f .devcontainer/Dockerfile .
    WORKDIR /app
    # 只拷贝构建所需，最大化利用缓存。
    COPY Makefile .
    COPY include include
    COPY src src
    COPY tests tests

# 全流程：编译 + lint + 单测。
all:
    BUILD +build
    BUILD +lint
    BUILD +test

# 编译主程序，产物拷回宿主机 ./inferSched。
build:
    FROM +deps
    RUN make compile
    SAVE ARTIFACT inferSched AS LOCAL inferSched

# 静态检查（clang-tidy）。默认不以 warning 失败构建，仅报告问题。
lint:
    FROM +deps
    RUN clang-tidy src/main.cpp tests/test_main.cpp -- -std=c++20 -Iinclude

# 编译并运行单元测试。
test:
    FROM +deps
    RUN make compile-test

# 在容器内编译并运行仿真，直接打印调度报告（macOS 宿主机无法直接运行 Linux 产物）。
run:
    FROM +deps
    RUN make compile && ./inferSched

# 可选：把可执行文件打进一个精简运行镜像。
docker:
    FROM ubuntu:24.04
    COPY +build/inferSched /usr/local/bin/inferSched
    ENTRYPOINT ["/usr/local/bin/inferSched"]
    SAVE IMAGE infersched:latest
