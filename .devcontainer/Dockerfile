FROM ubuntu:24.04

# 这份 Dockerfile 是项目工具链与开发依赖的唯一来源：
# - VS Code Dev Containers 直接构建它；
# - Earthfile 的 +deps 目标通过 FROM DOCKERFILE 复用它。
ARG DEBIAN_FRONTEND=noninteractive

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        ca-certificates \
        clangd \
        clang-tidy \
        g++ \
        gdb \
        git \
        libboost-all-dev \
        make \
    && rm -rf /var/lib/apt/lists/*

ENV CC=gcc
ENV CXX=g++
