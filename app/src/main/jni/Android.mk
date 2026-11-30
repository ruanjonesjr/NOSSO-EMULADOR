LOCAL_PATH := $(call my-dir)

include $(CLEAR_VARS)
LOCAL_MODULE := vulkan_probe
LOCAL_SRC_FILES := VulkanProbe.cpp
LOCAL_CPPFLAGS := -std=c++17 -Wall -Wextra -DVK_USE_PLATFORM_ANDROID_KHR
LOCAL_LDLIBS := -lvulkan -landroid -llog
include $(BUILD_SHARED_LIBRARY)
