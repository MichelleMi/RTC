#pragma once

#include <string>
#include <functional>
#include <memory>
#include <cstdint>

// ============================================================================
// RTCClient - 完全隔离 VolcEngine RTC SDK 的封装层
// 所有对外接口都不暴露 bytertc 的任何类型
// ============================================================================

// 前向声明，隐藏内部实现
class RTCVideoEngineWrapper;

namespace rtcclient {

// ============================================================================
// 数据结构定义
// ============================================================================

// 音频帧数据结构
struct AudioFrameData {
    const uint8_t* data;          // PCM 数据指针
    int data_size;                // 数据大小（字节）
    int sample_rate;              // 采样率 (如 48000)
    int channels;                 // 声道数 (1=单声道, 2=立体声)
    int64_t timestamp_us;         // 时间戳（微秒）
    
    AudioFrameData() 
        : data(nullptr), data_size(0), sample_rate(0), 
          channels(0), timestamp_us(0) {}
};

// 视频帧数据结构（I420 格式）
struct VideoFrameData {
    const uint8_t* y_plane;       // Y 平面数据
    const uint8_t* u_plane;       // U 平面数据
    const uint8_t* v_plane;       // V 平面数据
    int y_stride;                 // Y 平面步长
    int u_stride;                 // U 平面步长
    int v_stride;                 // V 平面步长
    int width;                    // 视频宽度
    int height;                   // 视频高度
    int rotation;                 // 旋转角度 (0, 90, 180, 270)
    int64_t timestamp_us;         // 时间戳（微秒）
    
    VideoFrameData() 
        : y_plane(nullptr), u_plane(nullptr), v_plane(nullptr),
          y_stride(0), u_stride(0), v_stride(0),
          width(0), height(0), rotation(0), timestamp_us(0) {}
};

// 用户信息
struct UserInfo {
    std::string user_id;          // 用户 ID
    std::string room_id;          // 房间 ID
    
    UserInfo() = default;
    UserInfo(const std::string& uid, const std::string& rid)
        : user_id(uid), room_id(rid) {}
};

// 房间状态
enum class RoomState {
    DISCONNECTED = 0,             // 未连接
    CONNECTING = 1,               // 连接中
    CONNECTED = 2,                // 已连接
    RECONNECTING = 3,             // 重连中
    DISCONNECTING = 4,            // 断开连接中
    FAILED = 5                    // 连接失败
};

// ============================================================================
// 回调函数类型定义 (使用 std::function 而不是接口)
// ============================================================================

// 房间状态变化回调
// 参数: room_id, user_id, state
using OnRoomStateChangedCallback = std::function<void(
    const std::string& room_id, 
    const std::string& user_id, 
    RoomState state
)>;

// 用户加入房间回调
// 参数: user_info
using OnUserJoinedCallback = std::function<void(const UserInfo& user_info)>;

// 用户离开房间回调
// 参数: user_id, reason
using OnUserLeaveCallback = std::function<void(
    const std::string& user_id, 
    int reason
)>;

// 远端音频数据回调
// 参数: user_id, audio_frame
using OnRemoteAudioFrameCallback = std::function<void(
    const std::string& user_id,
    const AudioFrameData& audio_frame
)>;

// 远端视频数据回调
// 参数: user_id, video_frame
using OnRemoteVideoFrameCallback = std::function<void(
    const std::string& user_id,
    const VideoFrameData& video_frame
)>;

// 远端用户开始/停止发布音频流回调
// 参数: user_id, is_publishing
using OnUserPublishAudioCallback = std::function<void(
    const std::string& user_id,
    bool is_publishing
)>;

// 远端用户开始/停止发布视频流回调
// 参数: user_id, is_publishing
using OnUserPublishVideoCallback = std::function<void(
    const std::string& user_id,
    bool is_publishing
)>;

// 错误回调
// 参数: error_code, error_message
using OnErrorCallback = std::function<void(int error_code, const std::string& error_message)>;

// ============================================================================
// RTCClient 类 - 主封装类
// ============================================================================

class RTCClient {
public:
    RTCClient();
    ~RTCClient();

    // 禁止拷贝
    RTCClient(const RTCClient&) = delete;
    RTCClient& operator=(const RTCClient&) = delete;

    // ========================================================================
    // 初始化与销毁
    // ========================================================================
    
    /**
     * 初始化 RTC 引擎
     * @param app_id 应用 ID
     * @param app_key 应用密钥
     * @param use_test_env 是否使用测试环境 (true: 测试环境, false: 正式环境)
     * @return 0: 成功, 其他: 失败
     */
    int initialize(const std::string& app_id, 
                   const std::string& app_key,
                   bool use_test_env = false);
    
    /**
     * 销毁 RTC 引擎，释放所有资源
     * @return 0: 成功, 其他: 失败
     */
    int destroy();

    // ========================================================================
    // 房间管理
    // ========================================================================
    
    /**
     * 加入房间
     * @param room_id 房间 ID
     * @param user_id 用户 ID
     * @param auto_subscribe_audio 是否自动订阅音频 (默认 true)
     * @param auto_subscribe_video 是否自动订阅视频 (默认 false)
     * @return 0: 成功, 其他: 失败
     */
    int joinRoom(const std::string& room_id,
                 const std::string& user_id,
                 bool auto_subscribe_audio = true,
                 bool auto_subscribe_video = false);
    
    /**
     * 离开房间
     * @return 0: 成功, 其他: 失败
     */
    int leaveRoom();

    // ========================================================================
    // 音频推流
    // ========================================================================
    
    /**
     * 启用外部音频源
     * 启用后需要通过 pushAudioFrame 推送音频数据
     * @return 0: 成功, 其他: 失败
     */
    int enableExternalAudioSource();
    
    /**
     * 推送外部音频帧数据
     * @param pcm_data PCM 音频数据
     * @param data_size 数据大小（字节）
     * @param sample_rate 采样率 (如 48000)
     * @param channels 声道数 (1=单声道, 2=立体声)
     * @return 0: 成功, 其他: 失败
     */
    int pushAudioFrame(const uint8_t* pcm_data,
                       int data_size,
                       int sample_rate,
                       int channels);
    
    /**
     * 开始/停止发布音频流
     * @param publish true: 发布, false: 停止发布
     * @return 0: 成功, 其他: 失败
     */
    int publishAudio(bool publish);

    // ========================================================================
    // 视频推流
    // ========================================================================
    
    /**
     * 启用外部视频源
     * 启用后需要通过 pushVideoFrame 推送视频数据
     * @return 0: 成功, 其他: 失败
     */
    int enableExternalVideoSource();
    
    /**
     * 推送外部视频帧数据 (I420 格式)
     * @param y_plane Y 平面数据
     * @param u_plane U 平面数据
     * @param v_plane V 平面数据
     * @param width 视频宽度
     * @param height 视频高度
     * @param y_stride Y 平面步长 (通常等于 width)
     * @param u_stride U 平面步长 (通常等于 width/2)
     * @param v_stride V 平面步长 (通常等于 width/2)
     * @param rotation 旋转角度 (0, 90, 180, 270)
     * @return 0: 成功, 其他: 失败
     */
    int pushVideoFrame(const uint8_t* y_plane,
                       const uint8_t* u_plane,
                       const uint8_t* v_plane,
                       int width,
                       int height,
                       int y_stride,
                       int u_stride,
                       int v_stride,
                       int rotation = 0);
    
    /**
     * 开始/停止发布视频流
     * @param publish true: 发布, false: 停止发布
     * @return 0: 成功, 其他: 失败
     */
    int publishVideo(bool publish);

    // ========================================================================
    // 远端音视频接收配置
    // ========================================================================
    
    /**
     * 启用远端音频数据接收回调
     * 启用后会通过 OnRemoteAudioFrameCallback 回调接收远端音频
     * @return 0: 成功, 其他: 失败
     */
    int enableRemoteAudioCallback();
    
    /**
     * 启用远端视频数据接收回调
     * 启用后会通过 OnRemoteVideoFrameCallback 回调接收远端视频
     * @param user_id 远端用户 ID (空字符串表示所有用户)
     * @return 0: 成功, 其他: 失败
     */
    int enableRemoteVideoCallback(const std::string& user_id = "");

    // ========================================================================
    // 回调设置
    // ========================================================================
    
    void setOnRoomStateChanged(OnRoomStateChangedCallback callback);
    void setOnUserJoined(OnUserJoinedCallback callback);
    void setOnUserLeave(OnUserLeaveCallback callback);
    void setOnRemoteAudioFrame(OnRemoteAudioFrameCallback callback);
    void setOnRemoteVideoFrame(OnRemoteVideoFrameCallback callback);
    void setOnUserPublishAudio(OnUserPublishAudioCallback callback);
    void setOnUserPublishVideo(OnUserPublishVideoCallback callback);
    void setOnError(OnErrorCallback callback);

    // ========================================================================
    // 辅助功能
    // ========================================================================
    
    /**
     * 获取 SDK 版本
     * @return SDK 版本字符串
     */
    std::string getSDKVersion() const;
    
    /**
     * 设置日志级别
     * @param level 0: Verbose, 1: Info, 2: Warning, 3: Error, 4: Fatal
     */
    void setLogLevel(int level);

private:
    class Impl;
    std::unique_ptr<Impl> impl_;  // 使用 Pimpl 模式隐藏实现细节
};

} // namespace rtcclient
