LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)
LOCAL_MODULE := vulkan_probe
LOCAL_SRC_FILES := \
    VulkanProbe.cpp \
    ../../../../native/core/GuestMemory.cpp \
    ../../../../native/core/Aarch64Cpu.cpp \
    ../../../../native/gpu/GpuCommandProcessor.cpp \
    ../../../../native/gpu/GpuAddressSpace.cpp \
    ../../../../native/gpu/GpuCommandQueue.cpp \
    ../../../../native/core/EmulatorCore.cpp \
    ../../../../native/hle/HandleTable.cpp \
    ../../../../native/hle/KernelSync.cpp \
    ../../../../native/hle/KernelSession.cpp \
    ../../../../native/hle/KernelProcess.cpp \
    ../../../../native/hle/ThreadScheduler.cpp \
    ../../../../native/hle/SvcDispatcher.cpp \
    ../../../../native/fs/MemoryByteSource.cpp \
    ../../../../native/fs/Pfs0Archive.cpp \
    ../../../../native/fs/Lz4Block.cpp \
    ../../../../native/fs/NsoImage.cpp \
    ../../../../native/fs/NsoLoader.cpp
LOCAL_C_INCLUDES := $(LOCAL_PATH)/../../../../native/core $(LOCAL_PATH)/../../../../native/hle $(LOCAL_PATH)/../../../../native/gpu $(LOCAL_PATH)/../../../../native/fs
LOCAL_CPP_FEATURES := rtti exceptions
LOCAL_CPPFLAGS := -std=c++17 -Wall -Wextra -Werror -DVK_USE_PLATFORM_ANDROID_KHR
LOCAL_LDLIBS := -lvulkan -landroid -llog
include $(BUILD_SHARED_LIBRARY)
