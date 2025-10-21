#include "rtc_engine_wrapper.h"
#include "app_data_manager.h"
#include "util/util.h"
#include <functional>
#include <memory>
#include <ctime>
#include <cstdio>
#include "rtc/bytertc_advance.h"
#include "TokenGenerator/TokenGenerator.h"

#define AUDIO_SAMPLE_RATE 48000
#define AUDIO_CHANNELs 2

RTCVideoEngineWrapper::RTCVideoEngineWrapper(){
	m_threadLoop = std::make_unique<ThreadLoop>();
	m_lastImageSaveTime = std::chrono::steady_clock::now();
}

RTCVideoEngineWrapper::~RTCVideoEngineWrapper() {
	if (m_pVideoEngine != nullptr) {
		destory();
	}
}

int RTCVideoEngineWrapper::RTCVideoEngineWrapper::init() 
{
	auto chVersion = bytertc::IRTCEngine::getSDKVersion();
	std::string strVersion = chVersion ? chVersion : "";
	LOG_INFO("sdk version:" << strVersion);
	auto appDataIns = AppDataManager::instance()->getAppData();
	std::string param;
	if (appDataIns->rtc_env == 2) {
		param = "{\n"
			"    \"rtc.video_encoder\":{\n"
			"        \"codec_name\":\"auto\",\n"
			"        \"codec_mode\":\"hardware\"\n"
			"    },\n"
			"    \"config_hosts\":[\n"
			"        \"rtc-test.bytedance.com\"\n"
			"    ],\n"
			"    \"access_hosts\":[\n"
			"        \"rtc-access-test.bytedance.com\"\n"
			"    ]\n"
			"}";
	}
	else {
		param = "{\n"
			"    \"rtc.video_encoder\":{\n"
			"        \"codec_name\":\"auto\",\n"
			"        \"codec_mode\":\"hardware\"\n"
			"    }\n"
			"}";
	}
	bytertc::EngineConfig config;
	config.app_id = appDataIns->app_id.c_str();
	config.parameters = param.c_str();
	
	m_pVideoEngine = bytertc::IRTCEngine::createRTCEngine(config, this);
	if (m_pVideoEngine == nullptr) {
		LOG_INFO("create rtc video failed!");
		return -1;
	}

	initVideoDevice();

	auto nRet = initAudioConfig();
	if (nRet) {
		return nRet;
	}

	// 注册音频数据观察者，启用音频数据回调
	m_pVideoEngine->registerAudioFrameObserver(this);
	LOG_INFO("音频数据观察者注册成功");
	
	// 创建远端音频保存文件
	initRemoteAudioFile();
	
	// 启用远端音频数据回调（只关注远端音频接收）
	bytertc::AudioFormat audioFormat;
	audioFormat.sample_rate = bytertc::kAudioSampleRateAuto;  // 自动采样率
	audioFormat.channel = bytertc::kAudioChannelAuto;         // 自动声道
	
	// 启用远端用户音频数据回调（最重要的，用于接收远端音频）
	int ret = m_pVideoEngine->enableAudioFrameCallback(bytertc::AudioFrameCallbackMethod::kRemoteUser, audioFormat);
	if (ret == 0) {
		LOG_INFO("远端用户音频数据回调启用成功");
	} else {
		LOG_ERROR("远端用户音频数据回调启用失败，错误码: " << ret);
	}
	
	// 启用播放音频数据回调（远端所有用户混音后的音频）
	ret = m_pVideoEngine->enableAudioFrameCallback(bytertc::AudioFrameCallbackMethod::kPlayback, audioFormat);
	if (ret == 0) {
		LOG_INFO("播放音频数据回调启用成功");
	} else {
		LOG_ERROR("播放音频数据回调启用失败，错误码: " << ret);
	}
	
	// 注意：不启用 kRecord 回调，避免本地麦克风数据的持续打印

	nRet = initVideoConfig();
	if (nRet) {
		return nRet;
	}
	if ((appDataIns->enable_external_audio) 
		|| (appDataIns->enable_video && appDataIns->enable_external_video)) {
		m_threadLoop->do_loop();
	}
	return 0;
}

int RTCVideoEngineWrapper::joinRoom() 
{
	if (m_pVideoEngine == nullptr) {
		LOG_WARN("rtc video engine is null");
		return -1;
	}

	auto appDataIns = AppDataManager::instance()->getAppData();
	if (m_pRtcRoom == nullptr) {
		m_pRtcRoom = m_pVideoEngine->createRTCRoom(appDataIns->room_id.c_str());
		m_pRtcRoom->setRTCRoomEventHandler(this);
	}
	if (m_pRtcRoom == nullptr) {
		LOG_WARN("create rtc room failed!");
		return -2;
	}

	bytertc::UserInfo user;
	user.uid = appDataIns->user_id.c_str();
	bytertc::RTCRoomConfig roomConfig;
	roomConfig.stream_id = nullptr;
	roomConfig.is_auto_subscribe_audio = true;
	roomConfig.is_auto_subscribe_video = true;

	std::string token = TokenGenerator::generate(
		appDataIns->app_id, appDataIns->app_key, 
		appDataIns->room_id, appDataIns->user_id
	);

	int nRet = m_pRtcRoom->joinRoom(token.c_str(), user, true, roomConfig);
	if (nRet != 0) {
		LOG_WARN("create rtc room failed!" << nRet);
		return nRet;
	}
	m_pRtcRoom->publishStreamVideo(true);
	m_pRtcRoom->publishStreamAudio(true);
	return nRet;
}

int RTCVideoEngineWrapper::destory() 
{
	LOG_INFO("");
	std::lock_guard<std::mutex> locker(m_exitMutex);
	m_threadLoop->cancel_loop();
	if (m_pVideoEngine == nullptr) {
		LOG_WARN("rtc video engine is null");
		return -1;
	}
	if (m_pRtcRoom) {
		m_pRtcRoom->leaveRoom();
		m_pRtcRoom->destroy();
		m_pRtcRoom = nullptr;
	}
	
	// 关闭远端音频文件
	closeRemoteAudioFile();
	
	// 禁用音频数据回调并取消注册音频数据观察者
	if (m_pVideoEngine) {
		// 禁用远端音频数据回调
		m_pVideoEngine->disableAudioFrameCallback(bytertc::AudioFrameCallbackMethod::kRemoteUser);
		m_pVideoEngine->disableAudioFrameCallback(bytertc::AudioFrameCallbackMethod::kPlayback);
		LOG_INFO("音频数据回调禁用成功");
		
		// 取消注册音频数据观察者
		m_pVideoEngine->registerAudioFrameObserver(nullptr);
		LOG_INFO("音频数据观察者取消注册成功");
	}
	
	bytertc::IRTCEngine::destroyRTCEngine();
	m_pVideoEngine = nullptr;
	return 0;
}


int RTCVideoEngineWrapper::initVideoDevice() 
{
	LOG_INFO("");
	auto appDataIns = AppDataManager::instance()->getAppData();
	auto releaseFunc = [](bytertc::IVideoDeviceCollection*col) {
		if (col) {
			col->release();
		}
	};
	auto videoDevManger = m_pVideoEngine->getVideoDeviceManager();
	std::unique_ptr<bytertc::IVideoDeviceCollection, decltype(releaseFunc)>
		captureDevs(videoDevManger->enumerateVideoCaptureDevices(), releaseFunc);
	auto nCount = captureDevs->getCount();
	bool bConfigDeviceValid = false;
	std::string configDeviceId;
	std::string configDeviceName;
	LOG_INFO("video device count=" << nCount);
	for (int i = 0; i < nCount; i++) {
		char deviceId[bytertc::MAX_DEVICE_ID_LENGTH] = { 0 };
		char deviceName[bytertc::MAX_DEVICE_ID_LENGTH] = { 0 };
		auto nRet = captureDevs->getDevice(i, deviceName, deviceId);
		if (nRet != 0) {
			LOG_WARN("enum video device failed! index :" << i);
			return nRet;
		}
		LOG_INFO("enum video device: index:" << i <<" id:["<<deviceId<<"] name:[" <<deviceName<<"]");
		if (appDataIns->video_device_index == i) {
			bConfigDeviceValid = true;
			configDeviceId = deviceId;
			configDeviceName = deviceName;
		}
	}

	if (bConfigDeviceValid) {

		int nRet = videoDevManger->setVideoCaptureDevice(configDeviceId.c_str());
		if (nRet == 0) {
			LOG_INFO("set video capture device success! index:" << appDataIns->video_device_index << "id:[" << configDeviceId << "] name: [" << configDeviceName << "]");
		}
		else {
			LOG_WARN("set video capture device failed! index:" << appDataIns->video_device_index << "id:[" << configDeviceId << "] name: [" << configDeviceName << "]");
		}
		return nRet;
	}
	else {
		LOG_WARN("video device index is invalid! index:" << appDataIns->video_device_index);
	}
	return 0;
}

int RTCVideoEngineWrapper::initAudioConfig() 
{
	LOG_INFO("");
	auto appDataIns = AppDataManager::instance()->getAppData();

	if (appDataIns->enable_external_audio) {
		LOG_INFO("start external audio capture");
		m_vecAudioPCMData = bytertc::readFile(appDataIns->audio_file.c_str());
		if (m_vecAudioPCMData.size() == 0) {
			LOG_INFO("audio file invalid! file path:"<<appDataIns->audio_file);
			return -1;
		}
		int n10msAudioFrameSize = AUDIO_SAMPLE_RATE * 0.01 * AUDIO_CHANNELs * sizeof(int16_t);

		m_nTotalAudioFrames = m_vecAudioPCMData.size() / n10msAudioFrameSize;
		m_nCurrentAudioFrameIndex = 0;
		m_pVideoEngine->setAudioSourceType(bytertc::AudioSourceType::kAudioSourceTypeExternal);
		m_threadLoop->addTimer(10, std::bind(&RTCVideoEngineWrapper::pushExternalAudioFrame, this),false);
	}
	return 0;
}

int RTCVideoEngineWrapper::initVideoConfig()
{
	LOG_INFO("");
	auto appDataIns = AppDataManager::instance()->getAppData();
	if (!appDataIns->enable_video) {
		LOG_INFO("enable video: " << appDataIns->enable_video);
		return 0;
	}

	if (appDataIns->enable_external_video) {
		LOG_INFO("start custom video capture");
		m_vecVideoYUVData = bytertc::readFile(appDataIns->video_file.c_str());
		if (m_vecVideoYUVData.size() == 0) {
			LOG_INFO("video file invalid! file path:" << appDataIns->video_file);
			return -1;
		}
		auto fileName = bytertc::getFileName(appDataIns->video_file);
		auto splitParts = bytertc::splitString(fileName, "X");
		if (splitParts.size() < 4) {
			LOG_INFO("yuv video file name is not correct!. name:" << fileName);
			return -2;
		}
		
		m_customCaptureConfig = std::make_unique<StuVideoCaptureConfig>();
		m_customCaptureConfig->width = bytertc::safeStrToInt(splitParts[0]);
		m_customCaptureConfig->height =  bytertc::safeStrToInt(splitParts[1]);
		m_customCaptureConfig->fps =  bytertc::safeStrToInt(splitParts[2]);
		if (m_customCaptureConfig->width <= 0 ||
			m_customCaptureConfig->height <= 0
			|| m_customCaptureConfig->fps <= 0) {
			LOG_INFO("custom video capture config is not correct! width:" << m_customCaptureConfig->width
			<<" height:"<<m_customCaptureConfig->width << " fps: "<<m_customCaptureConfig->fps);
			return -3;
		}
		m_nCurrentVideoFrameIndex = 0;
		int nFrameSize = m_customCaptureConfig->width*m_customCaptureConfig->height * 3 / 2;
		m_nTotalVideoFrames = m_vecVideoYUVData.size() / nFrameSize;

		m_pVideoEngine->setVideoSourceType(bytertc::VideoSourceType::kVideoSourceTypeExternal);
		m_threadLoop->addTimer(1000.0f/m_customCaptureConfig->fps, std::bind(&RTCVideoEngineWrapper::pushExternalVideoFrame, this), false);
	}
	else {
		if (appDataIns->video_capture_config) {
			bytertc::VideoCaptureConfig captureConfig;
			captureConfig.capture_preference = bytertc::VideoCaptureConfig::CapturePreference::kManual;
			captureConfig.width = appDataIns->video_capture_config->width;
			captureConfig.height = appDataIns->video_capture_config->height;
			captureConfig.frame_rate = appDataIns->video_capture_config->fps;
			LOG_INFO("set video capture config width:" << captureConfig.width << " height:" << captureConfig.height << " fps:" << captureConfig.frame_rate);
			m_pVideoEngine->setVideoCaptureConfig(captureConfig);
		}
		else {
			LOG_WARN("video capture config is null!");
		}

		LOG_INFO("start inner video capture");
		m_pVideoEngine->startVideoCapture();
	}

	if (appDataIns->video_encoder_config) 
	{
		bytertc::VideoEncoderConfig encoderConfig;
		encoderConfig.width = appDataIns->video_encoder_config->width;
		encoderConfig.height = appDataIns->video_encoder_config->height;
		encoderConfig.frame_rate = appDataIns->video_encoder_config->fps;
		encoderConfig.max_bitrate = appDataIns->video_encoder_config->max_bitrate;
		LOG_INFO("set video encoder width:" << encoderConfig.width << " height:" << encoderConfig.height
			<< " fps:" << encoderConfig.frame_rate << " max bitrate:" << encoderConfig.max_bitrate);
		m_pVideoEngine->setVideoEncoderConfig(encoderConfig);
	}
	else {
		LOG_WARN("video encoder config is null!");
	}

	return 0;
}

void RTCVideoEngineWrapper::pushExternalVideoFrame() 
{
	int nFrameSize = m_customCaptureConfig->width*m_customCaptureConfig->height * 3 / 2;
	auto buffer = m_vecVideoYUVData.data() + nFrameSize * m_nCurrentVideoFrameIndex;

	bytertc::VideoFrameData builder;
	builder.width = m_customCaptureConfig->width;
	builder.height = m_customCaptureConfig->height;
	int square = builder.width*builder.height;
	builder.plane_data[0] = buffer;
	builder.plane_data[1] = buffer + square;
	builder.plane_data[2] = buffer + square * 5 / 4;
	builder.plane_stride[0] = builder.width;
	builder.plane_stride[1] = builder.width >> 1;
	builder.plane_stride[2] = builder.width >> 1;
	//builder.memory_deleter = nullptr;
	builder.pixel_format = bytertc::kVideoPixelFormatI420;
	builder.rotation = bytertc::kVideoRotation0;
	builder.timestamp_us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
	//builder.color_space = bytertc::kColorSpaceYCbCrBT601LimitedRange;

	auto curTime = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
	//std::string cur_time_str = std::to_string(curTime);
	//uint32_t seiSize = (cur_time_str.length() + 1) * sizeof(uint8_t);
	//
	//std::unique_ptr<uint8_t[]> seiData(new uint8_t[seiSize]);
	//memcpy(seiData.get(), cur_time_str.c_str(), cur_time_str.length());
	//builder.extra_data = seiData.get();
	//builder.extra_data_size = seiSize;

	//bytertc::IVideoFrame* pFrame = bytertc::IRTCEngne::BuildVideoFrame(builder);
	int nRet = m_pVideoEngine->pushExternalVideoFrame(builder);
	if (nRet) {
		LOG_ERROR("push external video frame error! ret: " << nRet);
	}

	++m_nCurrentVideoFrameIndex;
	m_nCurrentVideoFrameIndex %= m_nTotalVideoFrames;
}

void RTCVideoEngineWrapper::pushExternalAudioFrame() 
{
	bytertc::AudioFrameBuilder builder;
	int n10msAudioFrameSize = AUDIO_SAMPLE_RATE * 0.01 * AUDIO_CHANNELs * sizeof(int16_t);
	builder.data = m_vecAudioPCMData.data() + n10msAudioFrameSize * m_nCurrentAudioFrameIndex;
	builder.data_size = n10msAudioFrameSize;
	builder.sample_rate = static_cast<bytertc::AudioSampleRate>(AUDIO_SAMPLE_RATE);
	builder.channel = static_cast<bytertc::AudioChannel>(AUDIO_CHANNELs);
	builder.timestamp_us = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();

	auto frame = bytertc::buildAudioFrame(builder);
	int nRet = m_pVideoEngine->pushExternalAudioFrame(frame);
	if (nRet) {
		LOG_ERROR("push external audio frame error! ret: " << nRet);
	}
	++m_nCurrentAudioFrameIndex;
	m_nCurrentAudioFrameIndex %= m_nTotalAudioFrames;
}

void RTCVideoEngineWrapper::onRoomStateChanged(const char * room_id, const char * uid, int state, const char * extra_info)
{
	std::string roomId = room_id ? room_id : "";
	std::string userId = uid ? uid : "";
	std::string extraInfo = extra_info ? extra_info : "";
	LOG_INFO("[callback] roomid: " << room_id << " userid: " << userId << " state: " << state << " extra_info: " << extraInfo);
}

void RTCVideoEngineWrapper::onWarning(int warn)
{
	LOG_INFO("[callback] warn:" << warn);
}

void RTCVideoEngineWrapper::onError(int err)
{
	LOG_INFO("[callback] err:" << err);
}

void RTCVideoEngineWrapper::onLeaveRoom(const bytertc::RtcRoomStats & stats)
{
	LOG_INFO("[callback]");
}

void RTCVideoEngineWrapper::onRoomStats(const bytertc::RtcRoomStats & stats)
{
	//LOG_INFO("[callback]");
}

void RTCVideoEngineWrapper::onUserJoined(const bytertc::UserInfo & userInfo)
{
	std::string userId = userInfo.uid ? userInfo.uid : "";
	LOG_INFO("[callback] userid: " << userId );
}

void RTCVideoEngineWrapper::onUserLeave(const char * uid, bytertc::UserOfflineReason reason)
{
	std::string userId = uid ? uid : "";
	LOG_INFO("[callback] userid: " << userId << " reason: " <<reason);
}

void RTCVideoEngineWrapper::onUserPublishStreamVideo(const char* stream_id, const bytertc::StreamInfo& stream_info, bool is_publish) {
	std::string streamId = stream_id ? stream_id : "";
	std::string roomId = stream_info.room_id ? stream_info.room_id : "";
	std::string userId = stream_info.user_id ? stream_info.user_id : "";
	LOG_INFO("[callback] streamId: " << streamId << " userid:" << userId << " room_id:" << roomId << " is_publish: " << is_publish);
	
	// 当用户发布视频流时，设置远端视频渲染器
	if (is_publish && stream_id) {
		bytertc::RemoteVideoSinkConfig config;
		config.pixel_format = bytertc::kVideoPixelFormatI420;  // 使用 I420 格式
		
		int ret = m_pVideoEngine->setRemoteVideoSink(stream_id, this, config);
		if (ret == 0) {
			LOG_INFO("[视频设置] 成功为流 " << streamId << " (用户 " << userId << ") 设置远端视频渲染器");
		} else {
			LOG_ERROR("[视频设置] 为流 " << streamId << " (用户 " << userId << ") 设置远端视频渲染器失败，错误码: " << ret);
		}
	}
}

void RTCVideoEngineWrapper::onUserPublishStreamAudio(const char* stream_id, const bytertc::StreamInfo& stream_info, bool is_publish) {
    std::string streamId = stream_id ? stream_id : "";
	std::string roomId = stream_info.room_id ? stream_info.room_id : "";
	std::string userId = stream_info.user_id ? stream_info.user_id : "";
	LOG_INFO("[callback] streamId: " << streamId << "userid:" << userId << "room_id:" << roomId << " is_publish: " << is_publish);
}

// void RTCVideoEngineWrapper::onUserPublishScreenVideo(const char* room_id, const char* uid, bool is_publish) {
// 	std::string roomId = room_id ? room_id : "";
// 	std::string userId = uid ? uid : "";
// 	LOG_INFO("[callback] userid: " << userId << "room_id:" << roomId << " is_publish: " << is_publish);
// }

// void RTCVideoEngineWrapper::onUserPublishScreenAudio(const char* room_id, const char* uid, bool is_publish) {
// 	std::string roomId = room_id ? room_id : "";
// 	std::string userId = uid ? uid : "";
// 	LOG_INFO("[callback] userid: " << userId << "room_id:" << roomId << " is_publish: " << is_publish);
// }

void RTCVideoEngineWrapper::onUserPublishScreen(const char * uid, bytertc::MediaStreamType type)
{
	std::string userId = uid ? uid : "";
	LOG_INFO("[callback] uid: " << userId << " type: " << type);
}

void RTCVideoEngineWrapper::onUserUnpublishScreen(const char * uid, bytertc::MediaStreamType type, bytertc::StreamRemoveReason reason)
{
	std::string userId = uid ? uid : "";
	LOG_INFO("[callback] uid: " << userId << " type: " << type << " reason: " << reason);
}

void RTCVideoEngineWrapper::onStreamRemove(const bytertc::MediaStreamInfo & bs, bytertc::StreamRemoveReason reason)
{
	LOG_INFO("[callback]");
}

void RTCVideoEngineWrapper::onStreamAdd(const bytertc::MediaStreamInfo & stream)
{
	LOG_INFO("[callback]");
}

void RTCVideoEngineWrapper::onStreamPublishSuccess(const char * user_id, bool is_screen)
{
	LOG_INFO("[callback]");
}

void RTCVideoEngineWrapper::onRoomMessageReceived(const char * uid, const char * message)
{
	LOG_INFO("[callback]");
}

void RTCVideoEngineWrapper::onRoomBinaryMessageReceived(const char * uid, int size, const uint8_t * message)
{
	LOG_INFO("[callback]");
}

void RTCVideoEngineWrapper::onUserMessageReceived(const char * uid, const char * message)
{
	LOG_INFO("[callback]");
}

void RTCVideoEngineWrapper::onUserBinaryMessageReceived(const char * uid, int size, const uint8_t * message)
{
	LOG_INFO("[callback]");
}

void RTCVideoEngineWrapper::onRoomMessageSendResult(int64_t msgid, int error)
{
	LOG_INFO("[callback]");
}

void RTCVideoEngineWrapper::onUserMessageSendResult(int64_t message_id, int error)
{
	LOG_INFO("[callback]");
}

void RTCVideoEngineWrapper::onConnectionStateChanged(bytertc::ConnectionState state)
{
	LOG_INFO("[callback] state: "<<state);
}

void RTCVideoEngineWrapper::onPerformanceAlarms(const char* stream_id, const bytertc::StreamInfo& stream_info, bytertc::PerformanceAlarmMode mode,
            bytertc::PerformanceAlarmReason reason, const bytertc::SourceWantedData& data)
{
	LOG_INFO("[callback]");
}


void RTCVideoEngineWrapper::onAudioDeviceStateChanged(const char* device_id, bytertc::RTCAudioDeviceType device_type,
            bytertc::MediaDeviceState device_state, bytertc::MediaDeviceError device_error)
{
	LOG_INFO("[callback] device_id: "<< device_id << " device_type: "<< device_type << "  device_state:" << device_state << ", device_error:" << device_error);
}

void RTCVideoEngineWrapper::onVideoDeviceStateChanged(const char* device_id, bytertc::RTCVideoDeviceType device_type,
            bytertc::MediaDeviceState device_state, bytertc::MediaDeviceError device_error)
{
	LOG_INFO("[callback] device_id: "<< device_id << " device_type: "<< device_type << "  device_state:" << device_state << ", device_error:" << device_error);
}

void RTCVideoEngineWrapper::onRemoteAudioStateChanged(const char* stream_id, const bytertc::StreamInfo& stream_info, bytertc::RemoteAudioState state, bytertc::RemoteAudioStateChangeReason reason)
{
	std::string streamId = stream_id ? stream_id : "";
	std::string roomId = stream_info.room_id ? stream_info.room_id : "";
	std::string userId = stream_info.user_id ? stream_info.user_id : "";
	LOG_INFO("[callback] streamId: "<<streamId << " roomId: "<< roomId << " userId: "<< userId<<" index: "<<stream_info.stream_index << " state: "<<state <<" reason: " << reason);
}

// IAudioFrameObserver 音频数据回调实现
void RTCVideoEngineWrapper::onRecordAudioFrameOriginal(const bytertc::IAudioFrame& audio_frame)
{
	LOG_INFO("[音频回调] 收到原始录制音频数据 - 采样率: " << audio_frame.sampleRate() 
		<< ", 声道数: " << audio_frame.channel() 
		<< ", 数据大小: " << audio_frame.dataSize() << " bytes");
}

void RTCVideoEngineWrapper::onRecordAudioFrame(const bytertc::IAudioFrame& audio_frame)
{
	// 本地录制音频数据回调 - 减少日志频率，每100次打印一次
	static int record_count = 0;
	record_count++;
	if (record_count % 100 == 0) {
		LOG_INFO("[音频回调] 收到录制音频数据 (第" << record_count << "次) - 采样率: " << audio_frame.sampleRate() 
			<< ", 声道数: " << audio_frame.channel() 
			<< ", 数据大小: " << audio_frame.dataSize() << " bytes");
	}
}

void RTCVideoEngineWrapper::onPlaybackAudioFrame(const bytertc::IAudioFrame& audio_frame)
{
	LOG_INFO("[音频回调] 收到播放音频数据 - 采样率: " << audio_frame.sampleRate() 
		<< ", 声道数: " << audio_frame.channel() 
		<< ", 数据大小: " << audio_frame.dataSize() << " bytes");
}

void RTCVideoEngineWrapper::onRemoteUserAudioFrame(const char* stream_id, const bytertc::StreamInfo& stream_info, const bytertc::IAudioFrame& audio_frame)
{
	std::string streamId = stream_id ? stream_id : "";
	std::string roomId = stream_info.room_id ? stream_info.room_id : "";
	std::string userId = stream_info.user_id ? stream_info.user_id : "";
	
	LOG_INFO("[音频回调] 收到远端用户音频数据 - 用户ID: " << userId 
		<< ", 房间ID: " << roomId 
		<< ", 流ID: " << streamId
		<< ", 采样率: " << audio_frame.sampleRate() 
		<< ", 声道数: " << audio_frame.channel() 
		<< ", 数据大小: " << audio_frame.dataSize() << " bytes");
	
	// 将远端音频数据保存到文件
	if (m_pRemoteAudioFile && audio_frame.data() && audio_frame.dataSize() > 0) {
		size_t written = fwrite(audio_frame.data(), 1, audio_frame.dataSize(), m_pRemoteAudioFile);
		if (written == audio_frame.dataSize()) {
			LOG_INFO("[音频保存] 成功写入 " << written << " 字节远端音频数据到文件");
		} else {
			LOG_ERROR("[音频保存] 写入远端音频数据失败，期望: " << audio_frame.dataSize() << " 字节，实际: " << written << " 字节");
		}
		fflush(m_pRemoteAudioFile); // 立即刷新到磁盘
	}
}

void RTCVideoEngineWrapper::onMixedAudioFrame(const bytertc::IAudioFrame& audio_frame)
{
	LOG_INFO("[音频回调] 收到混音后音频数据 - 采样率: " << audio_frame.sampleRate() 
		<< ", 声道数: " << audio_frame.channel() 
		<< ", 数据大小: " << audio_frame.dataSize() << " bytes");
}

void RTCVideoEngineWrapper::onCaptureMixedAudioFrame(const bytertc::IAudioFrame& audio_frame)
{
	LOG_INFO("[音频回调] 收到采集混音后音频数据 - 采样率: " << audio_frame.sampleRate() 
		<< ", 声道数: " << audio_frame.channel() 
		<< ", 数据大小: " << audio_frame.dataSize() << " bytes");
}

void RTCVideoEngineWrapper::onFirstLocalVideoFrameCaptured(bytertc::IVideoSource* video_source, const bytertc::VideoFrameInfo& info)
{
	LOG_INFO("[callback] width: "<<info.width <<" height: "<<info.height );
}

void RTCVideoEngineWrapper::onLocalVideoSizeChanged(bytertc::IVideoSource* video_source, const bytertc::VideoFrameInfo& info)
{
	LOG_INFO("[callback] width: "<<info.width <<" height: "<<info.height );
}

void RTCVideoEngineWrapper::onRemoteVideoSizeChanged(const char* stream_id, const bytertc::StreamInfo& stream_info, const bytertc::VideoFrameInfo& info)
{
	std::string streamId = stream_id ? stream_id : "";
	std::string roomId = stream_info.room_id ? stream_info.room_id : "";
	std::string userId = stream_info.user_id ? stream_info.user_id : "";
	LOG_INFO("[callback] streamId: "<<streamId << " roomId: "<< roomId << " userId: "<< userId << " index: " << stream_info.stream_index << " width: " << info.width << " height: " <<  info.height);
}

void RTCVideoEngineWrapper::onFirstRemoteVideoFrameRendered(const char* stream_id, const bytertc::StreamInfo& stream_info, const bytertc::VideoFrameInfo& info)
{
	std::string streamId = stream_id ? stream_id : "";
	std::string roomId = stream_info.room_id ? stream_info.room_id : "";
	std::string userId = stream_info.user_id ? stream_info.user_id : "";
	LOG_INFO("[callback] streamId: "<<streamId << " roomId: "<< roomId << " userId: "<< userId << " index: " << stream_info.stream_index << " width: " << info.width << " height: " << info.height);
}

void RTCVideoEngineWrapper::onFirstRemoteVideoFrameDecoded(const char* stream_id, const bytertc::StreamInfo& stream_info, const bytertc::VideoFrameInfo& info)
{
	std::string streamId = stream_id ? stream_id : "";
	std::string roomId = stream_info.room_id ? stream_info.room_id : "";
	std::string userId = stream_info.user_id ? stream_info.user_id : "";
	LOG_INFO("[callback] streamId: "<<streamId << " roomId: "<< roomId << " userId: "<< userId << " index: " << stream_info.stream_index << " width: " << info.width << " height: " << info.height);
}


void RTCVideoEngineWrapper::initRemoteAudioFile()
{
	// 创建远端音频保存文件，使用时间戳命名
	time_t now = time(0);
	struct tm* timeinfo = localtime(&now);
	char filename[256];
	snprintf(filename, sizeof(filename), "remote_audio_%04d%02d%02d_%02d%02d%02d.pcm",
		timeinfo->tm_year + 1900, timeinfo->tm_mon + 1, timeinfo->tm_mday,
		timeinfo->tm_hour, timeinfo->tm_min, timeinfo->tm_sec);
	
	m_pRemoteAudioFile = fopen(filename, "wb");
	if (m_pRemoteAudioFile) {
		LOG_INFO("远端音频文件创建成功: " << filename);
	} else {
		LOG_ERROR("远端音频文件创建失败: " << filename);
	}
}

void RTCVideoEngineWrapper::closeRemoteAudioFile()
{
	if (m_pRemoteAudioFile) {
		fclose(m_pRemoteAudioFile);
		m_pRemoteAudioFile = nullptr;
		LOG_INFO("远端音频文件已关闭");
	}
}

// IVideoSink 接口实现
bool RTCVideoEngineWrapper::onFrame(bytertc::IVideoFrame* video_frame)
{
	if (!video_frame) {
		return false;
	}
	
	// 更新最新的视频帧
	m_pLatestVideoFrame = video_frame;
	
	// 检查是否需要保存图片（每10秒一次）
	auto now = std::chrono::steady_clock::now();
	auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - m_lastImageSaveTime).count();
	
	if (elapsed >= 10) {
		LOG_INFO("[视频保存] 触发定时保存, elapsed=" << elapsed << " 秒, format=" << video_frame->pixelFormat() 
			<< ", planes=" << video_frame->numberOfPlanes() << ", size=" << video_frame->width() << "x" << video_frame->height());
		saveVideoFrameAsImage(video_frame);
		m_lastImageSaveTime = now;
	}
	
	return true;
}

int RTCVideoEngineWrapper::getRenderElapse()
{
	return 0; // 返回渲染耗时，这里简单返回0
}

void RTCVideoEngineWrapper::release()
{
	// 释放资源，这里不需要特殊处理
}

void RTCVideoEngineWrapper::saveVideoFrameAsImage(bytertc::IVideoFrame* video_frame)
{
	if (!video_frame) {
		return;
	}

	// 校验像素格式与平面数，仅处理 I420
	auto pixel_format = video_frame->pixelFormat();
	int planes = video_frame->numberOfPlanes();
	if (pixel_format != bytertc::kVideoPixelFormatI420) {
		LOG_WARN("[视频保存] 非 I420 像素格式, 跳过保存. format=" << pixel_format);
		return;
	}
	if (planes < 3) {
		LOG_WARN("[视频保存] 平面数不足, 期望>=3, 实际=" << planes);
		return;
	}

	// 创建图片文件名（使用时间戳）
	time_t now = time(0);
	struct tm* timeinfo = localtime(&now);
	char filename[256];
	snprintf(filename, sizeof(filename), "remote_video_%04d%02d%02d_%02d%02d%02d.yuv",
		timeinfo->tm_year + 1900, timeinfo->tm_mon + 1, timeinfo->tm_mday,
		timeinfo->tm_hour, timeinfo->tm_min, timeinfo->tm_sec);
	
	FILE* file = fopen(filename, "wb");
	if (!file) {
		LOG_ERROR("无法创建视频图片文件: " << filename);
		return;
	}
	
	// 获取视频帧信息
	int width = video_frame->width();
	int height = video_frame->height();
	int y_stride = video_frame->planeStride(0);
	int u_stride = video_frame->planeStride(1);
	int v_stride = video_frame->planeStride(2);
	int64_t ts_us = video_frame->timestampUs();

	LOG_INFO("[视频保存] 保存远端视频帧 - 文件: " << filename
		<< ", 尺寸: " << width << "x" << height
		<< ", format=I420, planes=" << planes
		<< ", stride(Y: " << y_stride << ", U: " << u_stride << ", V: " << v_stride << ")"
		<< ", ts_us=" << ts_us);

	// 逐行写入，避免 stride 造成的行尾填充影响
	const uint8_t* y_data = video_frame->planeData(0);
	const uint8_t* u_data = video_frame->planeData(1);
	const uint8_t* v_data = video_frame->planeData(2);
	if (!y_data || !u_data || !v_data) {
		LOG_ERROR("[视频保存] 平面数据为空, 取消写入");
		fclose(file);
		return;
	}

	// Y 平面
	size_t total_written = 0;
	for (int r = 0; r < height; ++r) {
		const uint8_t* row = y_data + r * y_stride;
		total_written += fwrite(row, 1, width, file);
	}

	// U/V 平面（4:2:0）
	int uv_width = (width + 1) / 2;
	int uv_height = (height + 1) / 2;
	for (int r = 0; r < uv_height; ++r) {
		const uint8_t* row = u_data + r * u_stride;
		total_written += fwrite(row, 1, uv_width, file);
	}
	for (int r = 0; r < uv_height; ++r) {
		const uint8_t* row = v_data + r * v_stride;
		total_written += fwrite(row, 1, uv_width, file);
	}

	fclose(file);
	LOG_INFO("[视频保存] 写入完成: " << total_written << " 字节 -> " << filename);
}

RTCVideoEngineWrapper *RTCVideoEngineWrapper::instance()
{
	static RTCVideoEngineWrapper ins;
	return &ins;
}

