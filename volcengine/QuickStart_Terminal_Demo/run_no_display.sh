#!/bin/bash
# 无显示模式运行 - 仅修复库路径问题

# 使用说明
show_usage() {
    echo "用法: $0 [可执行文件名称]"
    echo ""
    echo "可选的可执行文件："
    echo "  rtccli          - 原始 RTC 客户端程序（默认）"
    echo "  demo_rtc_client - 使用 RTCClient 封装类的示例程序"
    echo ""
    echo "示例："
    echo "  $0                    # 运行默认的 rtccli"
    echo "  $0 rtccli            # 运行 rtccli"
    echo "  $0 demo_rtc_client   # 运行 demo_rtc_client"
    echo ""
}

# 解析参数
BIN_NAME="${1:-rtccli}"  # 默认运行 rtccli

# 如果是帮助参数
if [ "$1" == "-h" ] || [ "$1" == "--help" ]; then
    show_usage
    exit 0
fi

echo "=== 无显示模式运行 RTC 应用 ==="
echo "将要运行的程序: $BIN_NAME"
echo ""

# 进入 build 目录
if [ ! -d "build" ]; then
    echo "❌ 错误: build 目录不存在，请先编译项目"
    exit 1
fi

cd build

# 检查可执行文件是否存在
if [ ! -f "./$BIN_NAME" ]; then
    echo "❌ 错误: 可执行文件 '$BIN_NAME' 不存在"
    echo ""
    echo "可用的可执行文件："
    ls -1 rtccli demo_rtc_client 2>/dev/null || echo "  (没有找到可执行文件)"
    echo ""
    show_usage
    exit 1
fi

# 设置包含 GCC 12 库的完整路径
export LD_LIBRARY_PATH="/opt/compiler/gcc-12/lib64:/usr/lib64:/lib64"

echo "设置库路径:"
echo "  LD_LIBRARY_PATH=$LD_LIBRARY_PATH"

echo ""
#echo "检查关键库依赖:"
#if ldd ./$BIN_NAME | grep -E "(not found)"; then
#    echo "❌ 发现缺失的库，请检查安装"
#    exit 1
#else
#    echo "✅ 所有库依赖都已满足"
#fi

echo ""
echo "启动应用程序（无图形界面模式）..."
echo "注意：如果应用程序需要图形界面，可能会报错"
echo ""

# 运行指定的应用程序，传递所有额外参数
shift  # 移除第一个参数（可执行文件名）
./$BIN_NAME "$@"
