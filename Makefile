# ============================================================
# InferSched 构建入口
#
# 两类目标，互不混淆：
#   1) 宿主机目标（all/build/lint/test/docker...）：薄封装，转交 earthly，
#      实际在容器内完成，宿主机无需安装 g++ / boost。
#   2) 容器内目标（compile/compile-test）：由 Earthfile 的 RUN 调用，
#      宿主机一般不直接使用。
# ============================================================

# 默认目标：本机直接敲 `make` 即触发容器化构建。
.DEFAULT_GOAL := build

# ---------------- 宿主机目标（earthly 薄封装）----------------
.PHONY: all build lint test docker pre-commit clean

# 全流程：编译 + lint + 单测（提交前自检）
all pre-commit:
	earthly +all

build:
	earthly +build

lint:
	earthly +lint

test:
	earthly +test

docker:
	earthly +docker

clean:
	rm -f $(TARGET) $(TEST_TARGET)

# ---------------- 容器内目标（编译规则）----------------
# 注意：这些规则只在容器里由 Earthfile 调用，绝不要设为默认目标，
#       否则容器内会反向递归调用 earthly。
CXX      ?= g++
CXXFLAGS ?= -std=c++20 -O2 -Wall -Wextra -Iinclude
LDLIBS   ?= -lpthread

TARGET      := inferSched
TEST_TARGET := inferSched_test
SRCS        := src/main.cpp
TEST_SRCS   := tests/test_main.cpp

.PHONY: compile compile-test

# 编译主程序
compile: $(TARGET)

$(TARGET): $(SRCS)
	$(CXX) $(CXXFLAGS) -o $@ $(SRCS) $(LDLIBS)

# 编译并运行单元测试
compile-test: $(TEST_TARGET)
	./$(TEST_TARGET)

$(TEST_TARGET): $(TEST_SRCS)
	$(CXX) $(CXXFLAGS) -o $@ $(TEST_SRCS) $(LDLIBS)
