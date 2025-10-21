#!/bin/bash
# 简化的构建脚本 - 直接使用 GCC 12

echo "=== 使用 GCC 12 进行简化构建 ==="

# 清理之前的构建
echo "清理之前的构建..."
rm -rf build

# 验证 GCC 12 可用性
echo "验证 GCC 12..."
if /opt/compiler/gcc-12/bin/gcc --version >/dev/null 2>&1; then
    echo "✅ GCC 12 可用"
    echo "版本: $(/opt/compiler/gcc-12/bin/gcc --version | head -1)"
else
    echo "❌ GCC 12 不可用"
    exit 1
fi

if /opt/compiler/gcc-12/bin/g++ --version >/dev/null 2>&1; then
    echo "✅ G++ 12 可用"
    echo "版本: $(/opt/compiler/gcc-12/bin/g++ --version | head -1)"
else
    echo "❌ G++ 12 不可用"
    exit 1
fi

# 不设置任何可能导致段错误的环境变量
# 让 GCC 12 使用其默认配置

echo ""
echo "开始构建..."
echo "步骤1: 运行 cmake..."
if cmake3 -B build; then
    echo "✅ cmake 配置成功"
else
    echo "❌ cmake 配置失败"
    exit 1
fi

echo ""
echo "步骤2: 编译..."
if cmake3 --build build; then
    echo "✅ 编译成功"
    echo ""
    echo "生成的文件:"
    ls -la build/rtccli 2>/dev/null || echo "可执行文件未找到"
else
    echo "❌ 编译失败"
    exit 1
fi

echo ""
echo "=== 构建完成 ==="
