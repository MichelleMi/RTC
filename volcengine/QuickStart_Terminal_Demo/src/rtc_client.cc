#include "rtc_client.h"
#include "rtc_engine_wrapper.h"
#include "app_data_manager.h"
#include "util/util.h"
#include "rtc/bytertc_advance.h"
#include "TokenGenerator/TokenGenerator.h"
#include <chrono>
#include <mutex>
#include <map>

namespace rtcclient {

// ============================================================================
// RTCClient::Impl - 内部实现类（隐藏 bytertc 依赖）
// ============================================================================

class RTCClient::Impl : public bytertc::IRTCEngineEventHandler,
                        public bytertc::IRTCRoomEventHandler,
                        public bytertc::IAudioFrameObserver,
                        public bytertc::IVideoSink {
public:
    Impl() 
        : engine_(nullptr)
        , room_(nullptr)
        , is_initialized_(false)
        , is_in_room_(false)
    {}

    ~Impl() {
        cleanup();
    }

    // 初始化
    int initialize(const std::string& app_id, const std::string& app_key, bool use_test_env) {
        if (is_initialized_) {
            LOG_WARN("RTCClient already initialized");
            return -1;
        }

        app_id_ = app_id;
        app_key_ = app_key;

        // 构建配置参数
        std::string param;
        if (use_test_env) {
            param = R"({
                "rtc.video_encoder":{
                    "codec_name":"auto",
                    "codec_mode":"hardware"
                },
                "config_hosts":[
                    "rtc-test.bytedance.com"
                ],
                "access_hosts":[
                    "rtc-access-test.bytedance.com"
                ]
            })";
        } else {
            param = R"({
                "rtc.video_encoder":{
                    "codec_name":"auto",
                    "codec_mode":"hardware"
                }
            })";
        }

        // 创建引擎
        bytertc::EngineConfig config;
        config.app_id = app_id_.c_str();
        config.parameters = param.c_str();
        
        engine_ = bytertc::IRTCEngine::createRTCEngine(config, this);
        if (!engine_) {
            LOG_ERROR("Failed to create RTC engine");
            return -2;
        }

        LOG_INFO("RTCClient initialized successfully. SDK version: " << engine_->getSDKVersion());
        is_initialized_ = true;
        return 0;
    }

    // 加入房间
    int joinRoom(const std::string& room_id, const std::string& user_id,
                 bool auto_subscribe_audio, bool auto_subscribe_video) {
        if (!is_initialized_ || !engine_) {
            LOG_ERROR("RTCClient not initialized");
            return -1;
        }

        if (is_in_room_) {
            LOG_WARN("Already in room");
            return -2;
        }

        room_id_ = room_id;
        user_id_ = user_id;

        // 创建房间
        room_ = engine_->createRTCRoom(room_id_.c_str());
        if (!room_) {
            LOG_ERROR("Failed to create room");
            return -3;
        }

        room_->setRTCRoomEventHandler(this);

        // 生成 token
        std::string token = TokenGenerator::generate(app_id_, app_key_, room_id_, user_id_);

        // 配置房间参数
        bytertc::UserInfo user;
        user.uid = user_id_.c_str();
        
        bytertc::RTCRoomConfig room_config;
        room_config.stream_id = nullptr;
        room_config.is_auto_subscribe_audio = auto_subscribe_audio;
        room_config.is_auto_subscribe_video = auto_subscribe_video;

        // 加入房间
        int ret = room_->joinRoom(token.c_str(), user, true, room_config);
        if (ret != 0) {
            LOG_ERROR("Failed to join room, error code: " << ret);
            room_->destroy();
            room_ = nullptr;
            return ret;
        }

        is_in_room_ = true;
        LOG_INFO("Joined room successfully: " << room_id_ << ", user: " << user_id_);
        return 0;
    }

    // 离开房间
    int leaveRoom() {
        if (!is_in_room_ || !room_) {
            LOG_WARN("Not in room");
            return -1;
        }

        room_->leaveRoom();
        room_->destroy();
        room_ = nullptr;
        is_in_room_ = false;

        LOG_INFO("Left room successfully");
        return 0;
    }

    // 启用外部音频源
    int enableExternalAudioSource() {
        if (!engine_) {
            LOG_ERROR("Engine not initialized");
            return -1;
        }

        int ret = engine_->setAudioSourceType(bytertc::AudioSourceType::kAudioSourceTypeExternal);
        if (ret == 0) {
            LOG_INFO("External audio source enabled");
        } else {
            LOG_ERROR("Failed to enable external audio source, error: " << ret);
        }
        return ret;
    }

    // 推送音频帧
    int pushAudioFrame(const uint8_t* pcm_data, int data_size, int sample_rate, int channels) {
        if (!engine_) {
            LOG_ERROR("Engine not initialized");
            return -1;
        }

        bytertc::AudioFrameBuilder builder;
        // SDK 需要非 const 指针，这里使用 const_cast（数据不会被修改）
        builder.data = const_cast<uint8_t*>(pcm_data);
        builder.data_size = data_size;
        builder.sample_rate = static_cast<bytertc::AudioSampleRate>(sample_rate);
        builder.channel = static_cast<bytertc::AudioChannel>(channels);
        builder.timestamp_us = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();

        auto frame = bytertc::buildAudioFrame(builder);
        int ret = engine_->pushExternalAudioFrame(frame);
        if (ret != 0) {
            LOG_ERROR("Failed to push audio frame, error: " << ret);
        }
        return ret;
    }

    // 发布音频
    int publishAudio(bool publish) {
        if (!room_) {
            LOG_ERROR("Not in room");
            return -1;
        }

        int ret = room_->publishStreamAudio(publish);
        LOG_INFO((publish ? "Publishing" : "Unpublishing") << " audio stream");
        return ret;
    }

    // 启用外部视频源
    int enableExternalVideoSource() {
        if (!engine_) {
            LOG_ERROR("Engine not initialized");
            return -1;
        }

        int ret = engine_->setVideoSourceType(bytertc::VideoSourceType::kVideoSourceTypeExternal);
        if (ret == 0) {
            LOG_INFO("External video source enabled");
        } else {
            LOG_ERROR("Failed to enable external video source, error: " << ret);
        }
        return ret;
    }

    // 推送视频帧
    int pushVideoFrame(const uint8_t* y_plane, const uint8_t* u_plane, const uint8_t* v_plane,
                       int width, int height, int y_stride, int u_stride, int v_stride, int rotation) {
        if (!engine_) {
            LOG_ERROR("Engine not initialized");
            return -1;
        }

        bytertc::VideoFrameData builder;
        builder.width = width;
        builder.height = height;
        // SDK 需要非 const 指针，这里使用 const_cast（数据不会被修改）
        builder.plane_data[0] = const_cast<uint8_t*>(y_plane);
        builder.plane_data[1] = const_cast<uint8_t*>(u_plane);
        builder.plane_data[2] = const_cast<uint8_t*>(v_plane);
        builder.plane_stride[0] = y_stride;
        builder.plane_stride[1] = u_stride;
        builder.plane_stride[2] = v_stride;
        builder.pixel_format = bytertc::kVideoPixelFormatI420;
        builder.rotation = static_cast<bytertc::VideoRotation>(rotation);
        builder.timestamp_us = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now().time_since_epoch()).count();

        int ret = engine_->pushExternalVideoFrame(builder);
        if (ret != 0) {
            LOG_ERROR("Failed to push video frame, error: " << ret);
        }
        return ret;
    }

    // 发布视频
    int publishVideo(bool publish) {
        if (!room_) {
            LOG_ERROR("Not in room");
            return -1;
        }

        int ret = room_->publishStreamVideo(publish);
        LOG_INFO((publish ? "Publishing" : "Unpublishing") << " video stream");
        return ret;
    }

    // 启用远端音频回调
    int enableRemoteAudioCallback() {
        if (!engine_) {
            LOG_ERROR("Engine not initialized");
            return -1;
        }

        // 注册音频帧观察者
        engine_->registerAudioFrameObserver(this);

        // 启用远端用户音频数据回调
        bytertc::AudioFormat audio_format;
        audio_format.sample_rate = bytertc::kAudioSampleRateAuto;
        audio_format.channel = bytertc::kAudioChannelAuto;

        int ret = engine_->enableAudioFrameCallback(
            bytertc::AudioFrameCallbackMethod::kRemoteUser, audio_format);
        
        if (ret == 0) {
            LOG_INFO("Remote audio callback enabled");
        } else {
            LOG_ERROR("Failed to enable remote audio callback, error: " << ret);
        }
        return ret;
    }

    // 启用远端视频回调
    int enableRemoteVideoCallback(const std::string& user_id) {
        if (!engine_) {
            LOG_ERROR("Engine not initialized");
            return -1;
        }

        // 这里需要等待远端用户加入后设置视频接收器
        // 暂时记录下来，在 onUserPublishStreamVideo 回调中设置
        remote_video_user_id_ = user_id;
        LOG_INFO("========================================");
        LOG_INFO("【rtc_client调试】启用远端视频回调");
        LOG_INFO("  目标用户ID: " << (user_id.empty() ? "all (所有用户)" : user_id));
        LOG_INFO("  等待远端用户发布视频流...");
        LOG_INFO("========================================");
        return 0;
    }

    std::string getSDKVersion() const {
        if (!engine_) {
            return "Not initialized";
        }
        const char* version = engine_->getSDKVersion();
        return version ? version : "Unknown";
    }

    void setLogLevel(int level) {
        // SDK 日志级别设置
        // 这里简单实现，实际可以调用 SDK 的日志设置接口
        LOG_INFO("Log level set to: " << level);
    }

    // ========================================================================
    // 回调设置
    // ========================================================================

    void setOnRoomStateChanged(OnRoomStateChangedCallback callback) {
        std::lock_guard<std::mutex> lock(callback_mutex_);
        on_room_state_changed_ = callback;
    }

    void setOnUserJoined(OnUserJoinedCallback callback) {
        std::lock_guard<std::mutex> lock(callback_mutex_);
        on_user_joined_ = callback;
    }

    void setOnUserLeave(OnUserLeaveCallback callback) {
        std::lock_guard<std::mutex> lock(callback_mutex_);
        on_user_leave_ = callback;
    }

    void setOnRemoteAudioFrame(OnRemoteAudioFrameCallback callback) {
        std::lock_guard<std::mutex> lock(callback_mutex_);
        on_remote_audio_frame_ = callback;
    }

    void setOnRemoteVideoFrame(OnRemoteVideoFrameCallback callback) {
        std::lock_guard<std::mutex> lock(callback_mutex_);
        on_remote_video_frame_ = callback;
    }

    void setOnUserPublishAudio(OnUserPublishAudioCallback callback) {
        std::lock_guard<std::mutex> lock(callback_mutex_);
        on_user_publish_audio_ = callback;
    }

    void setOnUserPublishVideo(OnUserPublishVideoCallback callback) {
        std::lock_guard<std::mutex> lock(callback_mutex_);
        on_user_publish_video_ = callback;
    }

    void setOnError(OnErrorCallback callback) {
        std::lock_guard<std::mutex> lock(callback_mutex_);
        on_error_ = callback;
    }

private:
    // ========================================================================
    // IRTCEngineEventHandler 实现
    // ========================================================================

    void onConnectionStateChanged(bytertc::ConnectionState state) override {
        LOG_INFO("Connection state changed: " << static_cast<int>(state));
    }

    void onError(int err) override {
        LOG_ERROR("RTC error: " << err);
        std::lock_guard<std::mutex> lock(callback_mutex_);
        if (on_error_) {
            on_error_(err, "RTC Engine Error");
        }
    }

    void onWarning(int warn) override {
        LOG_WARN("RTC warning: " << warn);
    }
    
    // 远端视频流状态变化回调
    void onRemoteVideoStateChanged(const char* stream_id, const bytertc::StreamInfo& stream_info, 
                                   bytertc::RemoteVideoState state, bytertc::RemoteVideoStateChangeReason reason) override {
        std::string stream_id_str = stream_id ? stream_id : "(null)";
        std::string user_id = stream_info.user_id ? stream_info.user_id : "";
        
        LOG_INFO("========================================");
        LOG_INFO("【rtc_client调试】远端视频流状态变化");
        LOG_INFO("  用户ID: '" << user_id << "'");
        LOG_INFO("  Stream ID: '" << stream_id_str << "'");
        LOG_INFO("  视频状态: " << static_cast<int>(state));
        LOG_INFO("  原因: " << static_cast<int>(reason));
        LOG_INFO("========================================");
    }

    // ========================================================================
    // IRTCRoomEventHandler 实现
    // ========================================================================

    void onRoomStateChanged(const char* room_id, const char* uid, int state, const char* extra_info) override {
        std::string room_id_str = room_id ? room_id : "";
        std::string user_id_str = uid ? uid : "";
        
        LOG_INFO("Room state changed - room: " << room_id_str 
                 << ", user: " << user_id_str << ", state: " << state);

        std::lock_guard<std::mutex> lock(callback_mutex_);
        if (on_room_state_changed_) {
            RoomState rs = static_cast<RoomState>(state);
            on_room_state_changed_(room_id_str, user_id_str, rs);
        }
    }

    void onUserJoined(const bytertc::UserInfo& user_info) override {
        std::string user_id = user_info.uid ? user_info.uid : "";
        LOG_INFO("User joined: " << user_id);

        std::lock_guard<std::mutex> lock(callback_mutex_);
        if (on_user_joined_) {
            UserInfo info(user_id, room_id_);
            on_user_joined_(info);
        }
    }

    void onUserLeave(const char* uid, bytertc::UserOfflineReason reason) override {
        std::string user_id = uid ? uid : "";
        LOG_INFO("User left: " << user_id << ", reason: " << static_cast<int>(reason));

        std::lock_guard<std::mutex> lock(callback_mutex_);
        if (on_user_leave_) {
            on_user_leave_(user_id, static_cast<int>(reason));
        }
    }

    void onUserPublishStreamAudio(const char* stream_id, const bytertc::StreamInfo& stream_info, bool is_publish) override {
        std::string user_id = stream_info.user_id ? stream_info.user_id : "";
        LOG_INFO("User " << user_id << (is_publish ? " started" : " stopped") << " publishing audio");

        std::lock_guard<std::mutex> lock(callback_mutex_);
        if (on_user_publish_audio_) {
            on_user_publish_audio_(user_id, is_publish);
        }
    }

    void onUserPublishStreamVideo(const char* stream_id, const bytertc::StreamInfo& stream_info, bool is_publish) override {
        std::string user_id = stream_info.user_id ? stream_info.user_id : "";
        std::string stream_id_str = stream_id ? stream_id : "(null)";
        
        LOG_INFO("用户" << (is_publish ? "开始" : "停止") << "发布视频 - 用户ID: " << user_id);

        // 如果远端停止发布，直接返回
        if (!is_publish) {
            std::lock_guard<std::mutex> lock(callback_mutex_);
            if (on_user_publish_video_) {
                on_user_publish_video_(user_id, is_publish);
            }
            return;
        }

        // 如果启用了视频回调，设置视频接收器并订阅视频流
        if (is_publish && engine_ && room_) {
            bool should_set_sink = remote_video_user_id_.empty() || remote_video_user_id_ == user_id;
            
            if (should_set_sink) {
                // 步骤 1: 设置视频接收器
                bytertc::RemoteVideoSinkConfig config;
                config.pixel_format = bytertc::kVideoPixelFormatI420;
                config.position = bytertc::kRemoteVideoSinkPositionAfterPostProcess;
                
                int ret = engine_->setRemoteVideoSink(stream_id, this, config);
                if (ret != 0) {
                    LOG_ERROR("设置视频接收器失败，错误码: " << ret);
                }
                
                // 步骤 2: 订阅视频流（关键步骤！）
                ret = room_->subscribeStreamVideo(stream_id, true);
                if (ret != 0) {
                    LOG_ERROR("订阅视频流失败，错误码: " << ret);
                }
            }
        } else {
            if (!is_publish) {
                // 取消订阅
                if (room_ && stream_id) {
                    room_->subscribeStreamVideo(stream_id, false);
                }
            } else if (!engine_) {
                LOG_ERROR("engine_ 为空，无法设置视频接收器！");
            } else if (!room_) {
                LOG_ERROR("room_ 为空，无法订阅视频流！");
            }
        }
        
        std::lock_guard<std::mutex> lock(callback_mutex_);
        if (on_user_publish_video_) {
            on_user_publish_video_(user_id, is_publish);
        }
    }

    void onLeaveRoom(const bytertc::RtcRoomStats& stats) override {
        LOG_INFO("Left room callback");
    }

    void onRoomStats(const bytertc::RtcRoomStats& stats) override {
        // 房间统计信息，按需处理
    }
    
    // 视频订阅状态变化回调
    void onVideoSubscribeStateChanged(const char* stream_id, const bytertc::StreamInfo& stream_info, 
                                      bytertc::SubscribeState state, bytertc::SubscribeStateChangeReason reason) override {
        std::string stream_id_str = stream_id ? stream_id : "(null)";
        std::string user_id = stream_info.user_id ? stream_info.user_id : "";
        
        if (state == bytertc::kSubscribeStateSubscribed) {
            LOG_INFO("视频流订阅成功 - 用户ID: " << user_id);
        } else if (state == bytertc::kSubscribeStateUnsubscribed) {
            LOG_INFO("视频流取消订阅 - 用户ID: " << user_id);
        }
    }

    void onStreamAdd(const bytertc::MediaStreamInfo& stream) override {}
    void onStreamRemove(const bytertc::MediaStreamInfo& stream, bytertc::StreamRemoveReason reason) override {}
    void onStreamPublishSuccess(const char* user_id, bool is_screen) override {}
    void onRoomMessageReceived(const char* uid, const char* message) override {}
    void onRoomBinaryMessageReceived(const char* uid, int size, const uint8_t* message) override {}
    void onUserMessageReceived(const char* uid, const char* message) override {}
    void onUserBinaryMessageReceived(const char* uid, int size, const uint8_t* message) override {}
    void onRoomMessageSendResult(int64_t msgid, int error) override {}
    void onUserMessageSendResult(int64_t message_id, int error) override {}

    // ========================================================================
    // IAudioFrameObserver 实现
    // ========================================================================

    void onRemoteUserAudioFrame(const char* stream_id, const bytertc::StreamInfo& stream_info, 
                                const bytertc::IAudioFrame& audio_frame) override {
        std::string user_id = stream_info.user_id ? stream_info.user_id : "";

        std::lock_guard<std::mutex> lock(callback_mutex_);
        if (on_remote_audio_frame_) {
            AudioFrameData frame;
            frame.data = static_cast<const uint8_t*>(audio_frame.data());
            frame.data_size = audio_frame.dataSize();
            frame.sample_rate = audio_frame.sampleRate();
            frame.channels = audio_frame.channel();
            frame.timestamp_us = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count();

            on_remote_audio_frame_(user_id, frame);
        }
    }

    void onRecordAudioFrame(const bytertc::IAudioFrame& audio_frame) override {}
    void onRecordAudioFrameOriginal(const bytertc::IAudioFrame& audio_frame) override {}
    void onPlaybackAudioFrame(const bytertc::IAudioFrame& audio_frame) override {}
    void onMixedAudioFrame(const bytertc::IAudioFrame& audio_frame) override {}
    void onCaptureMixedAudioFrame(const bytertc::IAudioFrame& audio_frame) override {}

    // ========================================================================
    // IVideoSink 实现
    // ========================================================================

    bool onFrame(bytertc::IVideoFrame* video_frame) override {
        if (!video_frame) {
            return false;
        }

        // 获取用户信息
        std::string user_id = remote_video_user_id_;

        std::lock_guard<std::mutex> lock(callback_mutex_);
        if (on_remote_video_frame_) {
            VideoFrameData frame;
            // 使用 planeData() 获取平面数据
            frame.y_plane = static_cast<const uint8_t*>(video_frame->planeData(0));
            frame.u_plane = static_cast<const uint8_t*>(video_frame->planeData(1));
            frame.v_plane = static_cast<const uint8_t*>(video_frame->planeData(2));
            // 使用 planeStride() 获取步长
            frame.y_stride = video_frame->planeStride(0);
            frame.u_stride = video_frame->planeStride(1);
            frame.v_stride = video_frame->planeStride(2);
            // 获取宽高和旋转角度
            frame.width = video_frame->width();
            frame.height = video_frame->height();
            frame.rotation = static_cast<int>(video_frame->rotation());
            // 使用 timestampUs() 获取时间戳
            frame.timestamp_us = video_frame->timestampUs();

            on_remote_video_frame_(user_id, frame);
        }

        return true;
    }

    int getRenderElapse() override { return 0; }

    // ========================================================================
    // 清理资源
    // ========================================================================

    void cleanup() {
        if (is_in_room_ && room_) {
            room_->leaveRoom();
            room_->destroy();
            room_ = nullptr;
            is_in_room_ = false;
        }

        if (engine_) {
            // 取消音频观察者
            engine_->registerAudioFrameObserver(nullptr);
            engine_->disableAudioFrameCallback(bytertc::AudioFrameCallbackMethod::kRemoteUser);
            
            bytertc::IRTCEngine::destroyRTCEngine();
            engine_ = nullptr;
        }

        is_initialized_ = false;
        LOG_INFO("RTCClient cleaned up");
    }

private:
    // 引擎和房间
    bytertc::IRTCEngine* engine_;
    bytertc::IRTCRoom* room_;
    
    // 状态
    bool is_initialized_;
    bool is_in_room_;
    
    // 配置信息
    std::string app_id_;
    std::string app_key_;
    std::string room_id_;
    std::string user_id_;
    std::string remote_video_user_id_;
    
    // 回调函数
    std::mutex callback_mutex_;
    OnRoomStateChangedCallback on_room_state_changed_;
    OnUserJoinedCallback on_user_joined_;
    OnUserLeaveCallback on_user_leave_;
    OnRemoteAudioFrameCallback on_remote_audio_frame_;
    OnRemoteVideoFrameCallback on_remote_video_frame_;
    OnUserPublishAudioCallback on_user_publish_audio_;
    OnUserPublishVideoCallback on_user_publish_video_;
    OnErrorCallback on_error_;
};

// ============================================================================
// RTCClient 公共接口实现
// ============================================================================

RTCClient::RTCClient() : impl_(std::make_unique<Impl>()) {}

RTCClient::~RTCClient() = default;

int RTCClient::initialize(const std::string& app_id, const std::string& app_key, bool use_test_env) {
    return impl_->initialize(app_id, app_key, use_test_env);
}

int RTCClient::destroy() {
    return impl_->leaveRoom();
}

int RTCClient::joinRoom(const std::string& room_id, const std::string& user_id,
                        bool auto_subscribe_audio, bool auto_subscribe_video) {
    return impl_->joinRoom(room_id, user_id, auto_subscribe_audio, auto_subscribe_video);
}

int RTCClient::leaveRoom() {
    return impl_->leaveRoom();
}

int RTCClient::enableExternalAudioSource() {
    return impl_->enableExternalAudioSource();
}

int RTCClient::pushAudioFrame(const uint8_t* pcm_data, int data_size, int sample_rate, int channels) {
    return impl_->pushAudioFrame(pcm_data, data_size, sample_rate, channels);
}

int RTCClient::publishAudio(bool publish) {
    return impl_->publishAudio(publish);
}

int RTCClient::enableExternalVideoSource() {
    return impl_->enableExternalVideoSource();
}

int RTCClient::pushVideoFrame(const uint8_t* y_plane, const uint8_t* u_plane, const uint8_t* v_plane,
                               int width, int height, int y_stride, int u_stride, int v_stride, int rotation) {
    return impl_->pushVideoFrame(y_plane, u_plane, v_plane, width, height, y_stride, u_stride, v_stride, rotation);
}

int RTCClient::publishVideo(bool publish) {
    return impl_->publishVideo(publish);
}

int RTCClient::enableRemoteAudioCallback() {
    return impl_->enableRemoteAudioCallback();
}

int RTCClient::enableRemoteVideoCallback(const std::string& user_id) {
    return impl_->enableRemoteVideoCallback(user_id);
}

void RTCClient::setOnRoomStateChanged(OnRoomStateChangedCallback callback) {
    impl_->setOnRoomStateChanged(callback);
}

void RTCClient::setOnUserJoined(OnUserJoinedCallback callback) {
    impl_->setOnUserJoined(callback);
}

void RTCClient::setOnUserLeave(OnUserLeaveCallback callback) {
    impl_->setOnUserLeave(callback);
}

void RTCClient::setOnRemoteAudioFrame(OnRemoteAudioFrameCallback callback) {
    impl_->setOnRemoteAudioFrame(callback);
}

void RTCClient::setOnRemoteVideoFrame(OnRemoteVideoFrameCallback callback) {
    impl_->setOnRemoteVideoFrame(callback);
}

void RTCClient::setOnUserPublishAudio(OnUserPublishAudioCallback callback) {
    impl_->setOnUserPublishAudio(callback);
}

void RTCClient::setOnUserPublishVideo(OnUserPublishVideoCallback callback) {
    impl_->setOnUserPublishVideo(callback);
}

void RTCClient::setOnError(OnErrorCallback callback) {
    impl_->setOnError(callback);
}

std::string RTCClient::getSDKVersion() const {
    return impl_->getSDKVersion();
}

void RTCClient::setLogLevel(int level) {
    impl_->setLogLevel(level);
}

} // namespace rtcclient
