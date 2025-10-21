#!/bin/bash
# 无显示模式运行 - 仅修复库路径问题

echo "=== 无显示模式运行 RTC 应用 ==="

# 进入 build 目录
cd build

# 设置包含 GCC 12 库的完整路径
export LD_LIBRARY_PATH="/opt/compiler/gcc-12/lib64:/usr/lib64:/lib64"

echo "设置库路径:"
echo "  LD_LIBRARY_PATH=$LD_LIBRARY_PATH"

echo ""
#echo "检查关键库依赖:"
#if ldd ./rtccli | grep -E "(not found)"; then
#    echo "❌ 发现缺失的库，请检查安装"
#    exit 1
#else
#    echo "✅ 所有库依赖都已满足"
#fi

echo ""
echo "启动应用程序（无图形界面模式）..."
echo "注意：如果应用程序需要图形界面，可能会报错"
echo ""

# 直接运行应用程序
./rtccli
