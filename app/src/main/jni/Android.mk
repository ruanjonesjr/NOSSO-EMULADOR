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
    ../../../../native/gpu/Maxwell3DEngine.cpp \
    ../../../../native/gpu/MaxwellGpu.cpp \
    ../../../../native/gpu/MaxwellVertexDecoder.cpp \
    ../../../../native/gpu/MaxwellDrawPacket.cpp \
    ../../../../native/gpu/MaxwellSoftwareRasterizer.cpp \
    ../../../../native/gpu/MaxwellFrameQueue.cpp \
    ../../../../native/core/EmulatorCore.cpp \
    ../../../../native/hle/HandleTable.cpp \
    ../../../../native/hle/KernelSync.cpp \
    ../../../../native/hle/KernelSession.cpp \
    ../../../../native/hle/KernelProcess.cpp \
    ../../../../native/hle/ThreadScheduler.cpp \
    ../../../../native/hle/SvcDispatcher.cpp \
    ../../../../native/fs/MemoryByteSource.cpp \
    ../../../../native/fs/FileDescriptorByteSource.cpp \
    ../../../../native/fs/Pfs0Archive.cpp \
    ../../../../native/fs/Hfs0Archive.cpp \
    ../../../../native/fs/XciImage.cpp \
    ../../../../native/fs/Lz4Block.cpp \
    ../../../../native/fs/NsoImage.cpp \
    ../../../../native/fs/NsoLoader.cpp \
    ../../../../native/fs/NcaHeader.cpp \
    ../../../../native/fs/NcaPfs0Section.cpp
LOCAL_C_INCLUDES := $(LOCAL_PATH)/../../../../native/core $(LOCAL_PATH)/../../../../native/hle $(LOCAL_PATH)/../../../../native/gpu $(LOCAL_PATH)/../../../../native/fs
LOCAL_CPP_FEATURES := rtti exceptions
# Vulkan structs commonly use { VK_STRUCTURE_TYPE_* } and zero-initialize
# the remaining fields by design. Keep -Werror, but don't promote this
# specific aggregate-initializer warning to an error.
LOCAL_CPPFLAGS := -std=c++17 -Wall -Wextra -Werror -Wno-error=missing-field-initializers -DVK_USE_PLATFORM_ANDROID_KHR
LOCAL_LDLIBS := -lvulkan -landroid -llog
include $(BUILD_SHARED_LIBRARY)
