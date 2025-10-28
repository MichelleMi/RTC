# RTCClient 封装使用说明

## 概述

`RTCClient` 是对 VolcEngine RTC SDK（`RTCVideoEngineWrapper`）的高层封装，提供了更加简洁易用的 API 接口，完全隔离了 bytertc 的内部实现细节。

### 主要特点

✅ **完全隔离 SDK 依赖** - 对外不暴露任何 bytertc 类型  
✅ **函数式回调** - 使用 `std::function` 替代接口回调，更灵活  
✅ **简洁的 API** - 提供清晰直观的接口设计  
✅ **完整功能支持** - 支持音视频推流和接收

---

## 项目结构

```
src/
├── rtc_client.h           # RTCClient 封装类头文件（对外接口）
├── rtc_client.cc          # RTCClient 封装类实现
├── demo_rtc_client.cc     # 使用示例程序
├── rtc_engine_wrapper.h   # 原始 SDK 封装（内部使用）
└── rtc_engine_wrapper.cc  # 原始 SDK 封装实现（内部使用）
```

---

## 编译

### 编译所有目标（包括 demo）

```bash
mkdir build && cd build
cmake ..
make
```

这将生成两个可执行文件：
- `rtccli` - 原始的可执行文件
- `demo_rtc_client` - RTCClient 封装的示例程序

### 仅编译 demo

```bash
cd build
make demo_rtc_client
```

---

## 快速开始

### 1. 基本使用流程

```cpp
#include "rtc_client.h"
using namespace rtcclient;

int main() {
    // 1. 创建实例
    auto client = std::make_unique<RTCClient>();
    
    // 2. 初始化
    client->initialize("your_app_id", "your_app_key", false);
    
    // 3. 设置回调
    client->setOnRemoteAudioFrame([](const std::string& user_id, 
                                      const AudioFrameData& frame) {
        // 处理远端音频
        printf("收到音频: %d bytes\n", frame.data_size);
    });
    
    // 4. 加入房间
    client->joinRoom("room_id", "user_id");
    
    // 5. 启用远端音频接收
    client->enableRemoteAudioCallback();
    
    // ... 你的业务逻辑 ...
    
    // 6. 退出房间
    client->leaveRoom();
    client->destroy();
    
    return 0;
}
```

### 2. 推送本地音频

```cpp
// 启用外部音频源
client->enableExternalAudioSource();

// 发布音频流
client->publishAudio(true);

// 推送音频帧（在循环中调用）
const int sample_rate = 48000;
const int channels = 2;
const int frame_duration_ms = 10;
const int frame_size = sample_rate * 0.01 * channels * sizeof(int16_t);

uint8_t pcm_data[frame_size];
// ... 填充 pcm_data ...

client->pushAudioFrame(pcm_data, frame_size, sample_rate, channels);
```

### 3. 推送本地视频

```cpp
// 启用外部视频源
client->enableExternalVideoSource();

// 发布视频流
client->publishVideo(true);

// 推送视频帧（I420 格式）
const int width = 1280;
const int height = 720;
const int y_size = width * height;
const int u_size = y_size / 4;
const int v_size = y_size / 4;

uint8_t* y_plane = ...; // Y 平面数据
uint8_t* u_plane = ...; // U 平面数据
uint8_t* v_plane = ...; // V 平面数据

client->pushVideoFrame(
    y_plane, u_plane, v_plane,
    width, height,
    width,      // y_stride
    width / 2,  // u_stride
    width / 2,  // v_stride
    0           // rotation
);
```

### 4. 接收远端音视频

```cpp
// 设置音频回调
client->setOnRemoteAudioFrame([](const std::string& user_id, 
                                  const AudioFrameData& audio_frame) {
    // 处理音频数据
    // audio_frame.data - PCM 数据
    // audio_frame.data_size - 数据大小
    // audio_frame.sample_rate - 采样率
    // audio_frame.channels - 声道数
    
    // 示例：保存到文件
    // std::ofstream file("audio.pcm", std::ios::binary | std::ios::app);
    // file.write((char*)audio_frame.data, audio_frame.data_size);
});

// 设置视频回调
client->setOnRemoteVideoFrame([](const std::string& user_id, 
                                  const VideoFrameData& video_frame) {
    // 处理视频数据（I420 格式）
    // video_frame.y_plane - Y 平面
    // video_frame.u_plane - U 平面
    // video_frame.v_plane - V 平面
    // video_frame.width - 宽度
    // video_frame.height - 高度
    
    // 示例：渲染或保存
    // renderVideoFrame(video_frame);
});

// 启用远端音频接收
client->enableRemoteAudioCallback();

// 启用远端视频接收（可指定用户 ID，空字符串表示所有用户）
client->enableRemoteVideoCallback("");
```

---

## 完整 API 参考

### 初始化与销毁

#### `int initialize(app_id, app_key, use_test_env)`
初始化 RTC 引擎
- **参数**：
  - `app_id`: 应用 ID
  - `app_key`: 应用密钥
  - `use_test_env`: 是否使用测试环境（默认 false）
- **返回值**：0 成功，其他失败

#### `int destroy()`
销毁 RTC 引擎，释放所有资源

---

### 房间管理

#### `int joinRoom(room_id, user_id, auto_subscribe_audio, auto_subscribe_video)`
加入房间
- **参数**：
  - `room_id`: 房间 ID
  - `user_id`: 用户 ID
  - `auto_subscribe_audio`: 是否自动订阅音频（默认 true）
  - `auto_subscribe_video`: 是否自动订阅视频（默认 false）
- **返回值**：0 成功，其他失败

#### `int leaveRoom()`
离开房间

---

### 音频推流

#### `int enableExternalAudioSource()`
启用外部音频源（推送前必须调用）

#### `int pushAudioFrame(pcm_data, data_size, sample_rate, channels)`
推送 PCM 音频帧
- **参数**：
  - `pcm_data`: PCM 数据指针
  - `data_size`: 数据大小（字节）
  - `sample_rate`: 采样率（如 48000）
  - `channels`: 声道数（1=单声道，2=立体声）
- **返回值**：0 成功，其他失败

#### `int publishAudio(bool publish)`
开始/停止发布音频流

---

### 视频推流

#### `int enableExternalVideoSource()`
启用外部视频源（推送前必须调用）

#### `int pushVideoFrame(...)`
推送 I420 格式视频帧
- **参数**：
  - `y_plane`, `u_plane`, `v_plane`: YUV 平面数据
  - `width`, `height`: 分辨率
  - `y_stride`, `u_stride`, `v_stride`: 各平面步长
  - `rotation`: 旋转角度（0, 90, 180, 270）
- **返回值**：0 成功，其他失败

#### `int publishVideo(bool publish)`
开始/停止发布视频流

---

### 远端音视频接收

#### `int enableRemoteAudioCallback()`
启用远端音频数据回调

#### `int enableRemoteVideoCallback(user_id)`
启用远端视频数据回调
- **参数**：
  - `user_id`: 远端用户 ID（空字符串表示所有用户）

---

### 回调设置

所有回调都使用 `std::function`，可以传入 lambda 表达式、函数指针或可调用对象。

#### `setOnRoomStateChanged(callback)`
房间状态变化回调
```cpp
void(const std::string& room_id, 
     const std::string& user_id, 
     RoomState state)
```

#### `setOnUserJoined(callback)`
用户加入房间回调
```cpp
void(const UserInfo& user_info)
```

#### `setOnUserLeave(callback)`
用户离开房间回调
```cpp
void(const std::string& user_id, int reason)
```

#### `setOnRemoteAudioFrame(callback)`
远端音频数据回调
```cpp
void(const std::string& user_id, 
     const AudioFrameData& audio_frame)
```

#### `setOnRemoteVideoFrame(callback)`
远端视频数据回调
```cpp
void(const std::string& user_id, 
     const VideoFrameData& video_frame)
```

#### `setOnUserPublishAudio(callback)`
远端用户发布/停止音频流回调
```cpp
void(const std::string& user_id, bool is_publishing)
```

#### `setOnUserPublishVideo(callback)`
远端用户发布/停止视频流回调
```cpp
void(const std::string& user_id, bool is_publishing)
```

#### `setOnError(callback)`
错误回调
```cpp
void(int error_code, const std::string& error_message)
```

---

## 数据结构

### AudioFrameData
音频帧数据
```cpp
struct AudioFrameData {
    const uint8_t* data;        // PCM 数据指针
    int data_size;              // 数据大小（字节）
    int sample_rate;            // 采样率
    int channels;               // 声道数
    int64_t timestamp_us;       // 时间戳（微秒）
};
```

### VideoFrameData
视频帧数据（I420 格式）
```cpp
struct VideoFrameData {
    const uint8_t* y_plane;     // Y 平面数据
    const uint8_t* u_plane;     // U 平面数据
    const uint8_t* v_plane;     // V 平面数据
    int y_stride;               // Y 平面步长
    int u_stride;               // U 平面步长
    int v_stride;               // V 平面步长
    int width;                  // 视频宽度
    int height;                 // 视频高度
    int rotation;               // 旋转角度
    int64_t timestamp_us;       // 时间戳（微秒）
};
```

### UserInfo
用户信息
```cpp
struct UserInfo {
    std::string user_id;        // 用户 ID
    std::string room_id;        // 房间 ID
};
```

### RoomState
房间状态枚举
```cpp
enum class RoomState {
    DISCONNECTED = 0,    // 未连接
    CONNECTING = 1,      // 连接中
    CONNECTED = 2,       // 已连接
    RECONNECTING = 3,    // 重连中
    DISCONNECTING = 4,   // 断开连接中
    FAILED = 5          // 连接失败
};
```

---

## 运行 Demo

### 配置
在运行 demo 前，需要修改 `demo_rtc_client.cc` 中的配置：

```cpp
struct DemoConfig {
    std::string app_id = "your_app_id";      // 替换为你的 App ID
    std::string app_key = "your_app_key";    // 替换为你的 App Key
    std::string room_id = "test_room";       // 房间 ID
    std::string user_id = "demo_user";       // 用户 ID
    // ... 其他配置
};
```

### 运行

```bash
cd build
./demo_rtc_client
```

### 退出
- 按 `ESC` 或 `q` 键退出
- 或使用 `Ctrl+C`

---

## 示例场景

### 场景 1：纯接收端（监听房间）
```cpp
auto client = std::make_unique<RTCClient>();
client->initialize(app_id, app_key);

// 设置回调处理远端音视频
client->setOnRemoteAudioFrame(handleAudio);
client->setOnRemoteVideoFrame(handleVideo);

// 加入房间
client->joinRoom(room_id, user_id);

// 启用接收
client->enableRemoteAudioCallback();
client->enableRemoteVideoCallback();

// 等待...
```

### 场景 2：纯推流端
```cpp
auto client = std::make_unique<RTCClient>();
client->initialize(app_id, app_key);
client->joinRoom(room_id, user_id);

// 启用外部源
client->enableExternalAudioSource();
client->enableExternalVideoSource();

// 发布流
client->publishAudio(true);
client->publishVideo(true);

// 循环推送音视频帧
while (running) {
    client->pushAudioFrame(...);
    client->pushVideoFrame(...);
}
```

### 场景 3：双向通信
```cpp
auto client = std::make_unique<RTCClient>();
client->initialize(app_id, app_key);

// 设置接收回调
client->setOnRemoteAudioFrame(handleRemoteAudio);
client->setOnRemoteVideoFrame(handleRemoteVideo);

client->joinRoom(room_id, user_id);

// 启用接收
client->enableRemoteAudioCallback();
client->enableRemoteVideoCallback();

// 启用推送
client->enableExternalAudioSource();
client->enableExternalVideoSource();
client->publishAudio(true);
client->publishVideo(true);

// 同时推送和接收
while (running) {
    client->pushAudioFrame(...);
    client->pushVideoFrame(...);
    // 接收通过回调处理
}
```

---

## 注意事项

1. **线程安全**：回调函数在 SDK 线程中执行，如果需要更新 UI 或执行耗时操作，请使用消息队列或线程池
2. **音频推送频率**：建议 10ms 推送一帧（100 fps）
3. **视频推送频率**：根据实际帧率推送，如 15fps = 66.7ms 一帧
4. **资源释放**：务必在程序退出前调用 `leaveRoom()` 和 `destroy()`
5. **错误处理**：建议设置 `setOnError` 回调来处理错误
6. **配置文件**：Demo 使用硬编码配置，实际项目应从配置文件或命令行读取

---

## 与原始 SDK 的对比

| 特性 | RTCVideoEngineWrapper | RTCClient（新封装） |
|------|----------------------|-------------------|
| 接口复杂度 | 高（需了解 bytertc 类型） | 低（简洁易用） |
| 回调方式 | 继承接口类 | std::function |
| SDK 依赖暴露 | 是 | 否 |
| 学习成本 | 高 | 低 |
| 灵活性 | 高 | 中 |
| 推荐场景 | 需要细粒度控制 | 快速开发、简单集成 |

---

## 常见问题

### Q: 如何获取 App ID 和 App Key？
A: 登录火山引擎控制台，在 RTC 应用管理中创建应用获取。

### Q: 音频采样率支持哪些？
A: 推荐使用 48000Hz，SDK 也支持 16000、32000、44100 等。

### Q: 视频格式只支持 I420 吗？
A: 当前封装仅支持 I420，如需其他格式可扩展 `pushVideoFrame` 接口。

### Q: 如何调试回调是否被正确调用？
A: 在回调函数中添加日志输出，或使用断点调试。

### Q: 如何处理网络断线重连？
A: 监听 `onRoomStateChanged` 回调，根据状态变化执行重连逻辑。

---

## 技术支持

如有问题或建议，请联系项目维护者或参考：
- [VolcEngine RTC 官方文档](https://www.volcengine.com/docs/6348/69865)
- 项目 Issue 跟踪系统

---

**版本**: 1.0  
**最后更新**: 2025-10-28

