
cmake_minimum_required(VERSION 3.10.0)

if (${CMAKE_VERSION} VERSION_GREATER "3.13.0")
  cmake_policy(SET CMP0079 NEW)
  set_property(GLOBAL PROPERTY USE_FOLDERS ON)
endif()

# 直接使用 GCC 12 - 简化配置
set(CMAKE_C_COMPILER "/opt/compiler/gcc-12/bin/gcc")
set(CMAKE_CXX_COMPILER "/opt/compiler/gcc-12/bin/g++")

# 设置 GCC 12 的库路径（仅用于链接时查找）
set(GCC12_LIB_PATH "/opt/compiler/gcc-12/lib64")

# Project
project(rtccli)

if(CMAKE_SYSTEM_NAME MATCHES "Linux")
  set(BYTERTC_LINUX 1)
  message("system info:${CMAKE_SYSTEM_PROCESSOR}")
  if(${CMAKE_SYSTEM_PROCESSOR} MATCHES "x86")
    set(SYSTEM_X86 1)
	set(VolcEngineRTC_Lib "VolcEngineRTC_x86")
  else(${CMAKE_SYSTEM_PROCESSOR} MATCHES "x86")
    set(SYSTEM_X86 0)
	set(VolcEngineRTC_Lib "VolcEngineRTC_arm")
  endif(${CMAKE_SYSTEM_PROCESSOR} MATCHES "x86")
elseif(CMAKE_SYSTEM_NAME MATCHES "Windows")
  set(VolcEngineRTC_Lib "VolcEngineRTC")
  if(CMAKE_CL_64)
    set(PLATFORM "x64")  
  else(CMAKE_CL_64)
    set(PLATFORM "Win32")
  endif(CMAKE_CL_64)
elseif(CMAKE_SYSTEM_NAME MATCHES "FreeBSD")
else()
endif(CMAKE_SYSTEM_NAME MATCHES "Linux")

#src
FILE(GLOB SRC_SOURCES_AND_HEADERS "src/*.h" "src/*.cc" "src/*.cpp")
source_group(src FILES ${SRC_SOURCES_AND_HEADERS})
list(APPEND ALL_SOURCES_AND_HEADERS ${SRC_SOURCES_AND_HEADERS})

#src/util
FILE(GLOB UTIL_SOURCES_AND_HEADERS "src/util/*.h" "src/util/*.cc" "src/util/*.cpp")
source_group(src/util FILES ${UTIL_SOURCES_AND_HEADERS})
list(APPEND ALL_SOURCES_AND_HEADERS ${UTIL_SOURCES_AND_HEADERS})

#src/util/json11
FILE(GLOB JSON11_SOURCES_AND_HEADERS "src/util/json11/*.hpp" "src/util/json11/*.cc" "src/util/json11/*.cpp")
source_group(src/util/json11 FILES ${JSON11_SOURCES_AND_HEADERS})
list(APPEND ALL_SOURCES_AND_HEADERS ${JSON11_SOURCES_AND_HEADERS})

#src/TokenGenerator
FILE(GLOB TOKENGENERATOR_SOURCES_AND_HEADERS "src/TokenGenerator/*.h" "src/TokenGenerator/*.cc" "src/TokenGenerator/*.cpp")
source_group(src/TokenGenerator FILES ${TOKENGENERATOR_SOURCES_AND_HEADERS})
list(APPEND ALL_SOURCES_AND_HEADERS ${TOKENGENERATOR_SOURCES_AND_HEADERS})

# 调试信息：显示所有源文件
message(STATUS "SRC files: ${SRC_SOURCES_AND_HEADERS}")
message(STATUS "UTIL files: ${UTIL_SOURCES_AND_HEADERS}")
message(STATUS "JSON11 files: ${JSON11_SOURCES_AND_HEADERS}")
message(STATUS "TOKENGENERATOR files: ${TOKENGENERATOR_SOURCES_AND_HEADERS}")
message(STATUS "ALL files: ${ALL_SOURCES_AND_HEADERS}")

# ============================================================================
# 目标 1: rtccli (原始可执行文件)
# ============================================================================
# 从所有源文件中排除 demo_rtc_client.cc 和 rtc_client.* (这些用于新的 demo)
set(RTCCLI_SOURCES ${ALL_SOURCES_AND_HEADERS})
list(FILTER RTCCLI_SOURCES EXCLUDE REGEX ".*demo_rtc_client\\.cc$")
list(FILTER RTCCLI_SOURCES EXCLUDE REGEX ".*rtc_client\\.(h|cc)$")

add_executable(${PROJECT_NAME} ${RTCCLI_SOURCES})
target_include_directories(${PROJECT_NAME} PUBLIC ${CMAKE_SOURCE_DIR}/src/util/json11)

# ============================================================================
# 目标 2: demo_rtc_client (RTCClient 封装示例)
# ============================================================================
# 准备 demo 的源文件（排除原 main.cc 和 demo_rtc_client.cc）
set(DEMO_SOURCES
    # RTCClient 封装类
    src/rtc_client.h
    src/rtc_client.cc
    
    # Demo 主程序
    src/demo_rtc_client.cc
    
    # 依赖的工具类和 RTC 封装
    src/rtc_engine_wrapper.h
    src/rtc_engine_wrapper.cc
    src/app_data_manager.h
    src/app_data_manager.cc
    
    # 工具类
    ${UTIL_SOURCES_AND_HEADERS}
    ${JSON11_SOURCES_AND_HEADERS}
    ${TOKENGENERATOR_SOURCES_AND_HEADERS}
)

add_executable(demo_rtc_client ${DEMO_SOURCES})
target_include_directories(demo_rtc_client PUBLIC 
    ${CMAKE_SOURCE_DIR}/src
    ${CMAKE_SOURCE_DIR}/src/util/json11
)

#bytertc sdk
set(BYTERTC_SDK_DIR "${CMAKE_SOURCE_DIR}/third_party/${CMAKE_SYSTEM_NAME}/${VolcEngineRTC_Lib}")
set(RESOURCES_DIR "${CMAKE_SOURCE_DIR}/resources")
set(CONFIG_FILE "${CMAKE_SOURCE_DIR}/config.json")

set(BYTERTC_LIB_DIR "${BYTERTC_SDK_DIR}/lib")
if(CMAKE_SYSTEM_NAME MATCHES "Windows")
  set(BYTERTC_LIB_DIR "${BYTERTC_SDK_DIR}/lib/${PLATFORM}")
endif()

message(STATUS "BYTERTC_SDK_DIR: ${BYTERTC_LIB_DIR}")

# 为 rtccli 配置 SDK
target_include_directories(${PROJECT_NAME} PUBLIC ${BYTERTC_SDK_DIR}/include)
target_link_directories(${PROJECT_NAME} PUBLIC ${BYTERTC_LIB_DIR})
target_link_libraries(${PROJECT_NAME} PUBLIC VolcEngineRTC)

# 为 demo_rtc_client 配置 SDK
target_include_directories(demo_rtc_client PUBLIC ${BYTERTC_SDK_DIR}/include)
target_link_directories(demo_rtc_client PUBLIC ${BYTERTC_LIB_DIR})
target_link_libraries(demo_rtc_client PUBLIC VolcEngineRTC)

if(CMAKE_SYSTEM_NAME MATCHES "Linux")
  # 检查 glibc 版本
  execute_process(COMMAND ldd --version OUTPUT_VARIABLE LDD_VERSION_OUTPUT)
  string(REGEX MATCH "([0-9]+\\.[0-9]+)" GLIBC_VERSION "${LDD_VERSION_OUTPUT}")
  message(STATUS "Detected glibc version: ${GLIBC_VERSION}")
  
  if(GLIBC_VERSION VERSION_LESS "2.27")
    message(WARNING "glibc version ${GLIBC_VERSION} is less than required 2.27. Some features may not work.")
    # 添加兼容性链接选项
    target_link_options(${PROJECT_NAME} PUBLIC -Wl,--no-as-needed)
    target_link_options(${PROJECT_NAME} PUBLIC -Wl,--allow-shlib-undefined)
    
    # 为 demo_rtc_client 添加相同的兼容性选项
    target_link_options(demo_rtc_client PUBLIC -Wl,--no-as-needed)
    target_link_options(demo_rtc_client PUBLIC -Wl,--allow-shlib-undefined)
  endif()
  
  # 简化的链接配置
  target_link_options(${PROJECT_NAME} PUBLIC -static-libgcc -static-libstdc++ -latomic)
  target_link_options(${PROJECT_NAME} PUBLIC -Wl,-rpath-link=${BYTERTC_LIB_DIR}/libVolcEngineRTC.so)
  
  # 添加运行时库路径
  target_link_options(${PROJECT_NAME} PUBLIC -Wl,-rpath=${BYTERTC_LIB_DIR})
  
  # 如果需要，添加 GCC 12 库路径
  target_link_directories(${PROJECT_NAME} PUBLIC ${GCC12_LIB_PATH})
  set(CMAKE_CXX_FLAGS "-ggdb '-std=c++14' -fPIC -pthread")
  set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -Wl,-rpath='$ORIGIN'")
  
  # 为 demo_rtc_client 配置相同的链接选项
  target_link_options(demo_rtc_client PUBLIC -static-libgcc -static-libstdc++ -latomic)
  target_link_options(demo_rtc_client PUBLIC -Wl,-rpath-link=${BYTERTC_LIB_DIR}/libVolcEngineRTC.so)
  target_link_options(demo_rtc_client PUBLIC -Wl,-rpath=${BYTERTC_LIB_DIR})
  target_link_directories(demo_rtc_client PUBLIC ${GCC12_LIB_PATH})
  
  #opengl
  find_package(OpenGL REQUIRED)
  target_include_directories(${PROJECT_NAME} PUBLIC ${OpenGL_INCLUDE_DIRS})
  target_link_libraries(${PROJECT_NAME} PUBLIC ${OPENGL_LIBRARIES})
  
  target_include_directories(demo_rtc_client PUBLIC ${OpenGL_INCLUDE_DIRS})
  target_link_libraries(demo_rtc_client PUBLIC ${OPENGL_LIBRARIES})

  #openssl - 直接链接 OpenSSL 库和依赖库
  target_link_libraries(${PROJECT_NAME} PUBLIC ssl crypto dl)
  target_link_libraries(demo_rtc_client PUBLIC ssl crypto dl)

  find_path(PULSEAUDIO_INCLUDE_DIR
        NAMES pulse/pulseaudio.h
        DOC "The PulseAudio include directory"
    )
  find_library(PULSEAUDIO_LIBRARY
        NAMES pulse
        DOC "The PulseAudio library"
    )
  target_include_directories(${PROJECT_NAME} PUBLIC ${PULSEAUDIO_INCLUDE_DIRS})
  # target_link_libraries(${PROJECT_NAME} PUBLIC pulse-simple pulse atomic)
  target_link_libraries(${PROJECT_NAME} PUBLIC atomic)
  
  target_include_directories(demo_rtc_client PUBLIC ${PULSEAUDIO_INCLUDE_DIRS})
  target_link_libraries(demo_rtc_client PUBLIC atomic)

  set(ARCHIVE_DIR archive_${CMAKE_SYSTEM_PROCESSOR})
  add_custom_target(
    archive
    COMMAND ${CMAKE_COMMAND} -E make_directory ${ARCHIVE_DIR}
    COMMAND ${CMAKE_COMMAND} -E copy  ${BYTERTC_LIB_DIR}/*.so ${ARCHIVE_DIR}/
    COMMAND ${CMAKE_COMMAND} -E copy  ${CMAKE_BINARY_DIR}/${PROJECT_NAME}  ${ARCHIVE_DIR}/
    COMMAND ${CMAKE_COMMAND} -E copy  ${RESOURCES_DIR}/*.* ${ARCHIVE_DIR}/
    COMMAND ${CMAKE_COMMAND} -E copy  ${CONFIG_FILE} ${ARCHIVE_DIR}/
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
  )
  add_dependencies(archive ${PROJECT_NAME})
  execute_process( COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_BINARY_DIR})
  execute_process( COMMAND ${CMAKE_COMMAND} -E copy ${CONFIG_FILE} ${CMAKE_BINARY_DIR}/)
  execute_process( COMMAND ${CMAKE_COMMAND} -E copy ${RESOURCES_DIR}/1280X720X15XI420.yuv ${CMAKE_BINARY_DIR}/)
  execute_process( COMMAND ${CMAKE_COMMAND} -E copy ${RESOURCES_DIR}/48000-stereo-s16le.pcm ${CMAKE_BINARY_DIR}/)
  execute_process( COMMAND ${CMAKE_COMMAND} -E copy ${BYTERTC_LIB_DIR}/libVolcEngineRTC.so ${CMAKE_BINARY_DIR}/)
  execute_process( COMMAND ${CMAKE_COMMAND} -E copy ${BYTERTC_LIB_DIR}/libRTCFFmpeg.so ${CMAKE_BINARY_DIR}/)
  execute_process( COMMAND ${CMAKE_COMMAND} -E copy ${BYTERTC_LIB_DIR}/libbytenn.so ${CMAKE_BINARY_DIR}/)

  add_custom_command(
    TARGET archive POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E tar cvf "${ARCHIVE_DIR}.zip" --format=zip
    ${ARCHIVE_DIR}
    WORKING_DIRECTORY ${CMAKE_BINARY_DIR}
 )
elseif(CMAKE_SYSTEM_NAME MATCHES "Windows")
  #set ouput path    
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_DEBUG ${PROJECT_BINARY_DIR}/$(Configuration)/${PROJECT_NAME}/)
  set(CMAKE_RUNTIME_OUTPUT_DIRECTORY_RELEASE ${PROJECT_BINARY_DIR}/$(Configuration)/${PROJECT_NAME}/)
  message(STATUS "EXECUTABLE_OUTPUT_PATH = ****${PROJECT_BINARY_DIR}")
  
  set(SRC_DIR ${BYTERTC_SDK_DIR}/bin/${PLATFORM})
  string(REPLACE "/" "\\" SRC_DIR ${SRC_DIR})
  message(${SRC_DIR})	

  set(DST_DIR \"${PROJECT_BINARY_DIR}/$(Configuration)\")
  string(REPLACE "/" "\\" DST_DIR ${DST_DIR})
  message(${DST_DIR})
  
  string(REPLACE "/" "\\" RESOURCES_DIR ${RESOURCES_DIR})
  string(REPLACE "/" "\\" CONFIG_FILE ${CONFIG_FILE})
  
  add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
	COMMAND cd ${DST_DIR}
    COMMAND copy ${SRC_DIR}\\*.dll . /y
	COMMAND copy ${RESOURCES_DIR}\\*.* . /y
	COMMAND copy ${CONFIG_FILE} . /y
	)
	
else()
endif()
