/**
 * RTCClient 使用示例
 * 
 * 本示例展示如何使用 RTCClient 封装类进行以下操作：
 * 1. 初始化 RTC 引擎
 * 2. 加入房间
 * 3. 推送本地音频和视频到远端
 * 4. 接收远端用户的音频和视频
 * 5. 自动保存远端音频到本地 PCM 文件
 * 6. 接收远端用户的视频流
 * 7. 退出房间
 * 
 * 输出文件：
 * - remote_audio_[用户ID].pcm - 远端用户的音频流（PCM格式）
 * 
 * 编译：请参考 CMakeLists.txt 中的 demo_rtc_client 目标
 * 运行：./demo_rtc_client
 */

#include "rtc_client.h"
#include "app_data_manager.h"
#include "util/util.h"
#include "util/thread_loop.h"
#include <iostream>
#include <fstream>
#include <vector>
#include <map>
#include <signal.h>
#include <atomic>
#include <thread>
#include <chrono>

using namespace rtcclient;

// ============================================================================
// 全局变量
// ============================================================================

std::atomic<bool> g_exit_flag(false);
std::unique_ptr<RTCClient> g_rtc_client;

// 音频推送线程控制
std::unique_ptr<ThreadLoop> g_audio_thread;
std::vector<uint8_t> g_audio_pcm_data;
int g_audio_frame_index = 0;
int g_total_audio_frames = 0;

// 视频推送线程控制
std::unique_ptr<ThreadLoop> g_video_thread;
std::vector<uint8_t> g_video_yuv_data;
int g_video_frame_index = 0;
int g_total_video_frames = 0;
int g_video_width = 1280;
int g_video_height = 720;
int g_video_fps = 15;

// ============================================================================
// 配置参数（从 config.json 文件加载）
// ============================================================================

struct DemoConfig {
    std::string app_id;
    std::string app_key;
    std::string room_id;
    std::string user_id;
    bool use_test_env = false;
    
    // 音频配置
    bool enable_audio = true;
    bool enable_external_audio = false;
    std::string audio_file;
    int audio_sample_rate = 48000;
    int audio_channels = 2;
    
    // 视频配置
    bool enable_video = true;
    bool enable_external_video = false;
    std::string video_file;
    int video_width = 1280;
    int video_height = 720;
    int video_fps = 30;
};

DemoConfig g_config;

// ============================================================================
// 配置加载
// ============================================================================

bool loadConfigFromFile(const std::string& config_file = "config.json") {
    LOG_INFO("加载配置文件: " << config_file);
    
    auto appDataManager = AppDataManager::instance();
    if (!appDataManager->load(config_file)) {
        LOG_ERROR("配置文件加载失败: " << config_file);
        return false;
    }
    
    auto appData = appDataManager->getAppData();
    if (!appData) {
        LOG_ERROR("获取配置数据失败");
        return false;
    }
    
    // 基本配置
    g_config.app_id = appData->app_id;
    g_config.app_key = appData->app_key;
    g_config.room_id = appData->room_id;
    g_config.user_id = appData->user_id;
    g_config.use_test_env = (appData->rtc_env != 0);
    
    // 音频配置
    g_config.enable_external_audio = appData->enable_external_audio;
    g_config.audio_file = appData->audio_file;
    
    // 视频配置
    g_config.enable_video = appData->enable_video;
    g_config.enable_external_video = appData->enable_external_video;
    g_config.video_file = appData->video_file;
    
    // 视频参数
    if (appData->video_capture_config) {
        g_config.video_width = appData->video_capture_config->width;
        g_config.video_height = appData->video_capture_config->height;
        g_config.video_fps = appData->video_capture_config->fps;
    }
    
    LOG_INFO("配置加载成功:");
    LOG_INFO("  App ID: " << g_config.app_id);
    LOG_INFO("  Room ID: " << g_config.room_id);
    LOG_INFO("  User ID: " << g_config.user_id);
    LOG_INFO("  外部音频: " << (g_config.enable_external_audio ? "启用" : "禁用"));
    LOG_INFO("  外部视频: " << (g_config.enable_external_video ? "启用" : "禁用"));
    
    return true;
}

// ============================================================================
// 信号处理
// ============================================================================

void signalHandler(int signal) {
    if (g_exit_flag) {
        LOG_WARN("Already exiting, signal: " << signal);
        return;
    }
    
    LOG_INFO("Received exit signal: " << signal);
    g_exit_flag = true;
    
    // 注意：不要在信号处理函数中直接清理资源！
    // 这会导致与工作线程的竞态条件，引发段错误。
    // 只设置退出标志，让主线程检测到后执行正常的清理流程。
}

void registerSignals() {
    signal(SIGINT, signalHandler);
    signal(SIGTERM, signalHandler);
#ifndef WIN32
    signal(SIGTSTP, signalHandler);
    signal(SIGQUIT, signalHandler);
#endif
}

// ============================================================================
// 回调函数实现
// ============================================================================

void onRoomStateChanged(const std::string& room_id, const std::string& user_id, RoomState state) {
    LOG_INFO("【回调】房间状态变化 - 房间: " << room_id 
             << ", 用户: " << user_id 
             << ", 状态: " << static_cast<int>(state));
}

void onUserJoined(const UserInfo& user_info) {
    LOG_INFO("【回调】用户加入 - 用户ID: " << user_info.user_id 
             << ", 房间ID: " << user_info.room_id);
}

void onUserLeave(const std::string& user_id, int reason) {
    LOG_INFO("【回调】用户离开 - 用户ID: " << user_id 
             << ", 原因: " << reason);
}

void onRemoteAudioFrame(const std::string& user_id, const AudioFrameData& audio_frame) {
    static int audio_count = 0;
    static std::map<std::string, std::ofstream> audio_files;
    static std::map<std::string, int64_t> audio_total_bytes;
    
    audio_count++;
    
    // 每 100 帧打印一次（避免日志过多）
    if (audio_count % 100 == 0) {
        LOG_INFO("【回调】收到远端音频 - 用户ID: " << user_id 
                 << ", 采样率: " << audio_frame.sample_rate
                 << ", 声道数: " << audio_frame.channels
                 << ", 数据大小: " << audio_frame.data_size << " bytes"
                 << " (第 " << audio_count << " 帧)");
    }
    
    // ========================================================================
    // 保存远端音频到本地文件
    // ========================================================================
    // 为每个用户创建独立的音频文件
    if (audio_files.find(user_id) == audio_files.end()) {
        std::string filename = "remote_audio_" + user_id + ".pcm";
        audio_files[user_id].open(filename, std::ios::binary | std::ios::app);
        audio_total_bytes[user_id] = 0;
        
        if (audio_files[user_id].is_open()) {
            LOG_INFO("开始保存远端音频到文件: " << filename);
        } else {
            LOG_ERROR("无法创建音频文件: " << filename);
        }
    }
    
    // 写入音频数据
    if (audio_files[user_id].is_open()) {
        audio_files[user_id].write(
            reinterpret_cast<const char*>(audio_frame.data), 
            audio_frame.data_size
        );
        audio_total_bytes[user_id] += audio_frame.data_size;
        
        // 每1000帧刷新一次到磁盘（约10秒，假设10ms一帧）
        if (audio_count % 1000 == 0) {
            audio_files[user_id].flush();
        }
        
        // 每保存 10MB 数据打印一次
        if (audio_total_bytes[user_id] % (10 * 1024 * 1024) < audio_frame.data_size) {
            LOG_INFO("已保存音频 " << audio_total_bytes[user_id] / (1024 * 1024) 
                     << " MB (用户: " << user_id << ")");
        }
    }
}

void onRemoteVideoFrame(const std::string& user_id, const VideoFrameData& video_frame) {
    // 视频帧接收回调 - 仅用于调试
    static int video_count = 0;
    video_count++;
    
    // 每 30 帧打印一次
    if (video_count % 30 == 0) {
        LOG_INFO("【回调】收到远端视频 - 用户ID: " << user_id 
                 << ", 分辨率: " << video_frame.width << "x" << video_frame.height
                 << ", 旋转: " << video_frame.rotation << "°"
                 << " (第 " << video_count << " 帧)");
    }
}

void onUserPublishAudio(const std::string& user_id, bool is_publishing) {
    LOG_INFO("【回调】用户" << (is_publishing ? "开始" : "停止") 
             << "发布音频 - 用户ID: " << user_id);
}

void onUserPublishVideo(const std::string& user_id, bool is_publishing) {
    LOG_INFO("【回调】用户" << (is_publishing ? "开始" : "停止") 
             << "发布视频 - 用户ID: " << user_id);
}

void onError(int error_code, const std::string& error_message) {
    LOG_ERROR("【回调】发生错误 - 错误码: " << error_code 
              << ", 错误信息: " << error_message);
}

// ============================================================================
// 音频推送
// ============================================================================

void pushAudioFrameTask() {
    const int frame_duration_ms = 10; // 10ms 一帧
    const int frame_size = g_config.audio_sample_rate * 0.01 * g_config.audio_channels * sizeof(int16_t);
    
    if (g_audio_frame_index >= g_total_audio_frames) {
        g_audio_frame_index = 0; // 循环播放
    }
    
    const uint8_t* frame_data = g_audio_pcm_data.data() + frame_size * g_audio_frame_index;
    
    int ret = g_rtc_client->pushAudioFrame(
        frame_data, 
        frame_size,
        g_config.audio_sample_rate,
        g_config.audio_channels
    );
    
    if (ret != 0) {
        LOG_ERROR("推送音频帧失败，错误码: " << ret);
    }
    
    g_audio_frame_index++;
}

// ============================================================================
// 视频推送
// ============================================================================

void pushVideoFrameTask() {
    const int frame_size = g_video_width * g_video_height * 3 / 2; // I420 格式
    
    if (g_video_frame_index >= g_total_video_frames) {
        g_video_frame_index = 0; // 循环播放
    }
    
    const uint8_t* frame_data = g_video_yuv_data.data() + frame_size * g_video_frame_index;
    const uint8_t* y_plane = frame_data;
    const uint8_t* u_plane = frame_data + g_video_width * g_video_height;
    const uint8_t* v_plane = u_plane + (g_video_width * g_video_height / 4);
    
    int ret = g_rtc_client->pushVideoFrame(
        y_plane, u_plane, v_plane,
        g_video_width, g_video_height,
        g_video_width,           // y_stride
        g_video_width / 2,       // u_stride
        g_video_width / 2,       // v_stride
        0                        // rotation
    );
    
    if (ret != 0) {
        LOG_ERROR("推送视频帧失败，错误码: " << ret);
    }
    
    g_video_frame_index++;
}

// ============================================================================
// 加载音视频文件
// ============================================================================

bool loadAudioFile() {
    if (!g_config.enable_external_audio) {
        return true;
    }
    
    LOG_INFO("加载音频文件: " << g_config.audio_file);
    g_audio_pcm_data = bytertc::readFile(g_config.audio_file.c_str());
    
    if (g_audio_pcm_data.empty()) {
        LOG_ERROR("音频文件加载失败或为空");
        return false;
    }
    
    const int frame_size = g_config.audio_sample_rate * 0.01 * g_config.audio_channels * sizeof(int16_t);
    g_total_audio_frames = g_audio_pcm_data.size() / frame_size;
    
    LOG_INFO("音频文件加载成功 - 总帧数: " << g_total_audio_frames 
             << ", 总大小: " << g_audio_pcm_data.size() << " bytes");
    return true;
}

bool loadVideoFile() {
    if (!g_config.enable_external_video) {
        return true;
    }
    
    // 从配置更新视频参数
    g_video_width = g_config.video_width;
    g_video_height = g_config.video_height;
    g_video_fps = g_config.video_fps;
    
    LOG_INFO("加载视频文件: " << g_config.video_file);
    g_video_yuv_data = bytertc::readFile(g_config.video_file.c_str());
    
    if (g_video_yuv_data.empty()) {
        LOG_ERROR("视频文件加载失败或为空");
        return false;
    }
    
    const int frame_size = g_video_width * g_video_height * 3 / 2;
    g_total_video_frames = g_video_yuv_data.size() / frame_size;
    
    LOG_INFO("视频文件加载成功 - 分辨率: " << g_video_width << "x" << g_video_height
             << ", FPS: " << g_video_fps
             << ", 总帧数: " << g_total_video_frames
             << ", 总大小: " << g_video_yuv_data.size() << " bytes");
    return true;
}

// ============================================================================
// 主函数
// ============================================================================

int main(int argc, char* argv[]) {
    LOG_INFO("=============================================================");
    LOG_INFO("RTCClient Demo 启动");
    LOG_INFO("=============================================================");
    
    // 注册信号处理
    registerSignals();
    
    // ========================================================================
    // 步骤 1: 加载配置文件
    // ========================================================================
    LOG_INFO("\n[步骤 1] 加载配置文件");
    if (!loadConfigFromFile("config.json")) {
        LOG_ERROR("配置文件加载失败，程序退出");
        return -1;
    }
    
    // ========================================================================
    // 步骤 2: 创建 RTCClient 实例
    // ========================================================================
    LOG_INFO("\n[步骤 2] 创建 RTCClient 实例");
    g_rtc_client = std::make_unique<RTCClient>();
    
    // ========================================================================
    // 步骤 3: 初始化 RTC 引擎
    // ========================================================================
    LOG_INFO("\n[步骤 3] 初始化 RTC 引擎");
    int ret = g_rtc_client->initialize(g_config.app_id, g_config.app_key, g_config.use_test_env);
    if (ret != 0) {
        LOG_ERROR("RTC 引擎初始化失败，错误码: " << ret);
        return -1;
    }
    LOG_INFO("RTC 引擎初始化成功，SDK 版本: " << g_rtc_client->getSDKVersion());
    
    // ========================================================================
    // 步骤 4: 设置回调函数
    // ========================================================================
    LOG_INFO("\n[步骤 4] 设置回调函数");
    g_rtc_client->setOnRoomStateChanged(onRoomStateChanged);
    g_rtc_client->setOnUserJoined(onUserJoined);
    g_rtc_client->setOnUserLeave(onUserLeave);
    g_rtc_client->setOnRemoteAudioFrame(onRemoteAudioFrame);
    g_rtc_client->setOnRemoteVideoFrame(onRemoteVideoFrame);
    g_rtc_client->setOnUserPublishAudio(onUserPublishAudio);
    g_rtc_client->setOnUserPublishVideo(onUserPublishVideo);
    g_rtc_client->setOnError(onError);
    LOG_INFO("回调函数设置完成");
    
    // ========================================================================
    // 步骤 5: 启用远端音视频接收
    // ========================================================================
    LOG_INFO("\n[步骤 5] 启用远端音视频接收");
    if (g_config.enable_audio) {
        ret = g_rtc_client->enableRemoteAudioCallback();
        if (ret != 0) {
            LOG_ERROR("启用远端音频接收失败，错误码: " << ret);
        } else {
            LOG_INFO("远端音频接收已启用");
        }
    }
    
    if (g_config.enable_video) {
        ret = g_rtc_client->enableRemoteVideoCallback();
        if (ret != 0) {
            LOG_ERROR("启用远端视频接收失败，错误码: " << ret);
        } else {
            LOG_INFO("远端视频接收已启用");
        }
    }
    
    // ========================================================================
    // 步骤 6: 加入房间
    // ========================================================================
    LOG_INFO("\n[步骤 6] 加入房间");
    ret = g_rtc_client->joinRoom(g_config.room_id, g_config.user_id, true, false);
    if (ret != 0) {
        LOG_ERROR("加入房间失败，错误码: " << ret);
        return -2;
    }
    LOG_INFO("成功加入房间: " << g_config.room_id << ", 用户ID: " << g_config.user_id);
    
    // 等待加入房间完成
    std::this_thread::sleep_for(std::chrono::seconds(2));
    
    // ========================================================================
    // 步骤 7: 配置并推送音频流
    // ========================================================================
    if (g_config.enable_audio && g_config.enable_external_audio) {
        LOG_INFO("\n[步骤 7] 配置外部音频源");
        
        // 加载音频文件
        if (!loadAudioFile()) {
            LOG_ERROR("音频文件加载失败");
            return -3;
        }
        
        // 启用外部音频源
        ret = g_rtc_client->enableExternalAudioSource();
        if (ret != 0) {
            LOG_ERROR("启用外部音频源失败，错误码: " << ret);
            return -4;
        }
        
        // 开始推送音频
        ret = g_rtc_client->publishAudio(true);
        if (ret != 0) {
            LOG_ERROR("发布音频流失败，错误码: " << ret);
            return -5;
        }
        
        // 启动音频推送线程
        g_audio_thread = std::make_unique<ThreadLoop>();
        g_audio_thread->addTimer(10, pushAudioFrameTask, false); // 10ms 推送一次
        g_audio_thread->do_loop();
        
        LOG_INFO("音频推送已启动");
    }
    
    // ========================================================================
    // 步骤 8: 配置并推送视频流
    // ========================================================================
    if (g_config.enable_video && g_config.enable_external_video) {
        LOG_INFO("\n[步骤 8] 配置外部视频源");
        
        // 加载视频文件
        if (!loadVideoFile()) {
            LOG_ERROR("视频文件加载失败");
            return -6;
        }
        
        // 启用外部视频源
        ret = g_rtc_client->enableExternalVideoSource();
        if (ret != 0) {
            LOG_ERROR("启用外部视频源失败，错误码: " << ret);
            return -7;
        }
        
        // 开始推送视频
        ret = g_rtc_client->publishVideo(true);
        if (ret != 0) {
            LOG_ERROR("发布视频流失败，错误码: " << ret);
            return -8;
        }
        
        // 启动视频推送线程
        g_video_thread = std::make_unique<ThreadLoop>();
        g_video_thread->addTimer(1000.0 / g_video_fps, pushVideoFrameTask, false); // 根据帧率推送
        g_video_thread->do_loop();
        
        LOG_INFO("视频推送已启动");
    }
    
    // ========================================================================
    // 步骤 9: 等待用户退出
    // ========================================================================
    LOG_INFO("\n=============================================================");
    LOG_INFO("Demo 运行中...");
    LOG_INFO("按 ESC 或 'q' 键退出，或使用 Ctrl+C");
    LOG_INFO("=============================================================\n");
    
    int ch;
    while ((ch = std::getchar()) != EOF && !g_exit_flag) {
        if (ch == 27 || ch == 'q' || ch == 'Q') { // ESC 或 q
            LOG_INFO("收到退出命令");
            break;
        }
    }
    
    // ========================================================================
    // 步骤 10: 清理资源
    // ========================================================================
    LOG_INFO("\n[步骤 10] 清理资源");
    
    // 停止音视频推送线程
    if (g_audio_thread) {
        g_audio_thread->cancel_loop();
        g_audio_thread.reset();
        LOG_INFO("音频推送线程已停止");
    }
    
    if (g_video_thread) {
        g_video_thread->cancel_loop();
        g_video_thread.reset();
        LOG_INFO("视频推送线程已停止");
    }
    
    // 停止发布流
    if (g_config.enable_audio) {
        g_rtc_client->publishAudio(false);
        LOG_INFO("已停止发布音频流");
    }
    
    if (g_config.enable_video) {
        g_rtc_client->publishVideo(false);
        LOG_INFO("已停止发布视频流");
    }
    
    // 离开房间
    g_rtc_client->leaveRoom();
    LOG_INFO("已离开房间");
    
    // 销毁引擎
    g_rtc_client->destroy();
    g_rtc_client.reset();
    LOG_INFO("RTC 引擎已销毁");
    
    LOG_INFO("\n=============================================================");
    LOG_INFO("RTCClient Demo 正常退出");
    LOG_INFO("=============================================================");
    
    return 0;
}

