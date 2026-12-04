#include <jni.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <android/log.h>
#include <vulkan/vulkan.h>
#include "generated/maxwell_probe_vert.h"
#include "generated/maxwell_probe_frag.h"

#include <algorithm>
#include <array>
#include <sstream>
#include <string>
#include <vector>
#include <memory>
#include <mutex>
#include <cstdint>
#include <cstring>
#include <atomic>
#include <thread>
#include <chrono>
#include <cctype>
#include <cmath>
#include "../../../../native/core/EmulatorCore.hpp"
#include "../../../../native/fs/MemoryByteSource.hpp"
#include "../../../../native/fs/NsoImage.hpp"
#include "../../../../native/fs/NsoLoader.hpp"
#include "../../../../native/fs/Pfs0Archive.hpp"
#include "../../../../native/fs/Hfs0Archive.hpp"
#include "../../../../native/fs/XciImage.hpp"
#include "../../../../native/fs/FileDescriptorByteSource.hpp"
#include "../../../../native/gpu/MaxwellGpu.hpp"
#include "../../../../native/gpu/MaxwellFrameQueue.hpp"

namespace {
VkInstance instance = VK_NULL_HANDLE;
VkSurfaceKHR surface = VK_NULL_HANDLE;
VkPhysicalDevice physicalDevice = VK_NULL_HANDLE;
VkDevice device = VK_NULL_HANDLE;
VkQueue graphicsQueue = VK_NULL_HANDLE;
VkQueue presentQueue = VK_NULL_HANDLE;
VkSwapchainKHR swapchain = VK_NULL_HANDLE;
VkRenderPass renderPass = VK_NULL_HANDLE;
VkPipelineLayout graphicsPipelineLayout = VK_NULL_HANDLE;
std::array<VkPipeline, 96> graphicsPipelines{};
VkImage depthImage = VK_NULL_HANDLE;
VkDeviceMemory depthMemory = VK_NULL_HANDLE;
VkImageView depthImageView = VK_NULL_HANDLE;
VkFormat depthFormat = VK_FORMAT_UNDEFINED;
VkBuffer geometryBuffer = VK_NULL_HANDLE;
VkDeviceMemory geometryMemory = VK_NULL_HANDLE;
VkDeviceSize geometryCapacity = 4U * 1024U * 1024U;
VkMemoryPropertyFlags geometryMemoryFlags = 0;
nosso::MaxwellFrameQueue pendingDrawQueue{
    static_cast<std::size_t>(geometryCapacity / sizeof(nosso::Maxwell3DEngine::RenderVertex))
};
VkCommandPool commandPool = VK_NULL_HANDLE;
VkSemaphore imageAvailable = VK_NULL_HANDLE;
VkSemaphore renderFinished = VK_NULL_HANDLE;
VkFence frameFence = VK_NULL_HANDLE;
ANativeWindow* nativeWindow = nullptr;
uint32_t queueFamily = UINT32_MAX;
uint32_t presentQueueFamily = UINT32_MAX;
uint32_t imageCount = 0;
VkFormat swapchainFormat = VK_FORMAT_UNDEFINED;
VkExtent2D swapchainExtent{};
std::vector<VkImage> swapchainImages;
std::vector<VkImageView> imageViews;
std::vector<VkFramebuffer> framebuffers;
std::vector<VkCommandBuffer> commandBuffers;
std::string gpuName;
nosso::EmulatorCore guestCore;
nosso::MaxwellGpu maxwellGpuRuntime;
std::atomic<bool> guestExecutionRunning{false};
std::atomic<bool> guestExecutionPaused{false};
std::atomic<uint64_t> guestMemoryLimitBytes{2048ULL * 1024ULL * 1024ULL};
std::atomic<uint64_t> guestInstructionBudget{20000ULL};
std::thread guestExecutionThread;

void stopGuestExecution() {
    guestExecutionPaused.store(false, std::memory_order_release);
    guestExecutionRunning.store(false, std::memory_order_release);
    if (guestExecutionThread.joinable() &&
        guestExecutionThread.get_id() != std::this_thread::get_id()) {
        guestExecutionThread.join();
    }
}

bool startGuestExecution() {
    stopGuestExecution();
    guestExecutionPaused.store(false, std::memory_order_release);
    guestExecutionRunning.store(true, std::memory_order_release);
    try {
        guestExecutionThread = std::thread([] {
            while (guestExecutionRunning.load(std::memory_order_acquire)) {
                if (guestExecutionPaused.load(std::memory_order_acquire)) {
                    std::this_thread::sleep_for(std::chrono::milliseconds(2));
                    continue;
                }
                const auto result = guestCore.runSlice(guestInstructionBudget.load(std::memory_order_relaxed));
                if (guestCore.state() == nosso::CoreState::Faulted ||
                    guestCore.state() == nosso::CoreState::Stopped ||
                    guestCore.state() == nosso::CoreState::Ready) {
                    guestExecutionRunning.store(false, std::memory_order_release);
                    break;
                }
                if (result.reason != nosso::CpuStopReason::BudgetExhausted &&
                    result.reason != nosso::CpuStopReason::SupervisorCall) {
                    guestExecutionRunning.store(false, std::memory_order_release);
                    break;
                }
                if (result.instructions == 0)
                    std::this_thread::sleep_for(std::chrono::milliseconds(1));
                else
                    std::this_thread::yield();
            }
        });
    } catch (...) {
        guestExecutionRunning.store(false, std::memory_order_release);
        return false;
    }
    return true;
}

const char* vkResultName(VkResult result) {
    switch (result) {
        case VK_SUCCESS: return "VK_SUCCESS";
        case VK_NOT_READY: return "VK_NOT_READY";
        case VK_TIMEOUT: return "VK_TIMEOUT";
        case VK_ERROR_OUT_OF_HOST_MEMORY: return "VK_ERROR_OUT_OF_HOST_MEMORY";
        case VK_ERROR_OUT_OF_DEVICE_MEMORY: return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
        case VK_ERROR_INITIALIZATION_FAILED: return "VK_ERROR_INITIALIZATION_FAILED";
        case VK_ERROR_DEVICE_LOST: return "VK_ERROR_DEVICE_LOST";
        case VK_ERROR_MEMORY_MAP_FAILED: return "VK_ERROR_MEMORY_MAP_FAILED";
        case VK_ERROR_LAYER_NOT_PRESENT: return "VK_ERROR_LAYER_NOT_PRESENT";
        case VK_ERROR_EXTENSION_NOT_PRESENT: return "VK_ERROR_EXTENSION_NOT_PRESENT";
        case VK_ERROR_FEATURE_NOT_PRESENT: return "VK_ERROR_FEATURE_NOT_PRESENT";
        case VK_ERROR_INCOMPATIBLE_DRIVER: return "VK_ERROR_INCOMPATIBLE_DRIVER";
        case VK_ERROR_FORMAT_NOT_SUPPORTED: return "VK_ERROR_FORMAT_NOT_SUPPORTED";
        case VK_ERROR_SURFACE_LOST_KHR: return "VK_ERROR_SURFACE_LOST_KHR";
        case VK_ERROR_NATIVE_WINDOW_IN_USE_KHR: return "VK_ERROR_NATIVE_WINDOW_IN_USE_KHR";
        case VK_ERROR_OUT_OF_DATE_KHR: return "VK_ERROR_OUT_OF_DATE_KHR";
        case VK_SUBOPTIMAL_KHR: return "VK_SUBOPTIMAL_KHR";
        default: return "VK_RESULT_DESCONHECIDO";
    }
}

std::string errorText(const char* operation, VkResult result) {
    std::ostringstream out;
    out << "FALHA_" << operation << ": " << vkResultName(result)
        << " (" << static_cast<int>(result) << ")";
    return out.str();
}

void vulkanLog(const char* stage, const char* detail = "") {
    __android_log_print(ANDROID_LOG_INFO, "NOSSO-VULKAN", "%s %s", stage, detail);
}

std::string extensionList(const std::vector<VkExtensionProperties>& extensions) {
    std::ostringstream out;
    for (std::size_t i = 0; i < extensions.size(); ++i) {
        if (i) out << ", ";
        out << extensions[i].extensionName;
    }
    return out.str();
}

bool hasExtension(const std::vector<VkExtensionProperties>& list, const char* name) {
    for (const auto& item : list)
        if (std::string(item.extensionName) == name) return true;
    return false;
}

void destroyBackend() {
    if (device != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(device);
        for (VkFramebuffer item : framebuffers)
            if (item != VK_NULL_HANDLE) vkDestroyFramebuffer(device, item, nullptr);
        for (VkImageView item : imageViews)
            if (item != VK_NULL_HANDLE) vkDestroyImageView(device, item, nullptr);
        if (depthImageView) vkDestroyImageView(device, depthImageView, nullptr);
        if (depthImage) vkDestroyImage(device, depthImage, nullptr);
        if (depthMemory) vkFreeMemory(device, depthMemory, nullptr);
        for (VkPipeline pipeline : graphicsPipelines)
            if (pipeline) vkDestroyPipeline(device, pipeline, nullptr);
        if (geometryBuffer) vkDestroyBuffer(device, geometryBuffer, nullptr);
        if (geometryMemory) vkFreeMemory(device, geometryMemory, nullptr);
        if (graphicsPipelineLayout) vkDestroyPipelineLayout(device, graphicsPipelineLayout, nullptr);
        if (renderPass) vkDestroyRenderPass(device, renderPass, nullptr);
        if (commandPool) vkDestroyCommandPool(device, commandPool, nullptr);
        if (imageAvailable) vkDestroySemaphore(device, imageAvailable, nullptr);
        if (renderFinished) vkDestroySemaphore(device, renderFinished, nullptr);
        if (frameFence) vkDestroyFence(device, frameFence, nullptr);
        if (swapchain) vkDestroySwapchainKHR(device, swapchain, nullptr);
        vkDestroyDevice(device, nullptr);
    }
    if (instance && surface) vkDestroySurfaceKHR(instance, surface, nullptr);
    if (instance) vkDestroyInstance(instance, nullptr);
    if (nativeWindow) ANativeWindow_release(nativeWindow);

    instance = VK_NULL_HANDLE;
    surface = VK_NULL_HANDLE;
    physicalDevice = VK_NULL_HANDLE;
    device = VK_NULL_HANDLE;
    graphicsQueue = VK_NULL_HANDLE;
    presentQueue = VK_NULL_HANDLE;
    swapchain = VK_NULL_HANDLE;
    renderPass = VK_NULL_HANDLE;
    graphicsPipelineLayout = VK_NULL_HANDLE;
    graphicsPipelines.fill(VK_NULL_HANDLE);
    depthImage = VK_NULL_HANDLE;
    depthMemory = VK_NULL_HANDLE;
    depthImageView = VK_NULL_HANDLE;
    depthFormat = VK_FORMAT_UNDEFINED;
    geometryBuffer = VK_NULL_HANDLE;
    geometryMemory = VK_NULL_HANDLE;
    geometryMemoryFlags = 0;
    pendingDrawQueue.reset();
    commandPool = VK_NULL_HANDLE;
    imageAvailable = VK_NULL_HANDLE;
    renderFinished = VK_NULL_HANDLE;
    frameFence = VK_NULL_HANDLE;
    nativeWindow = nullptr;
    queueFamily = UINT32_MAX;
    presentQueueFamily = UINT32_MAX;
    imageCount = 0;
    swapchainFormat = VK_FORMAT_UNDEFINED;
    swapchainExtent = {};
    swapchainImages.clear();
    imageViews.clear();
    framebuffers.clear();
    commandBuffers.clear();
    gpuName.clear();
}

bool createGraphicsPipeline(std::string& error) {
    VkShaderModuleCreateInfo vertexInfo{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    vertexInfo.codeSize = sizeof(maxwellProbeVertexSpv);
    vertexInfo.pCode = maxwellProbeVertexSpv;
    VkShaderModule vertexShader = VK_NULL_HANDLE;
    VkResult result = vkCreateShaderModule(device, &vertexInfo, nullptr, &vertexShader);
    if (result != VK_SUCCESS) {
        error = errorText("vkCreateShaderModule(vertex)", result);
        return false;
    }

    VkShaderModuleCreateInfo fragmentInfo{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    fragmentInfo.codeSize = sizeof(maxwellProbeFragmentSpv);
    fragmentInfo.pCode = maxwellProbeFragmentSpv;
    VkShaderModule fragmentShader = VK_NULL_HANDLE;
    result = vkCreateShaderModule(device, &fragmentInfo, nullptr, &fragmentShader);
    if (result != VK_SUCCESS) {
        vkDestroyShaderModule(device, vertexShader, nullptr);
        error = errorText("vkCreateShaderModule(fragment)", result);
        return false;
    }

    const VkPipelineShaderStageCreateInfo stages[2] = {
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
         VK_SHADER_STAGE_VERTEX_BIT, vertexShader, "main", nullptr},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0,
         VK_SHADER_STAGE_FRAGMENT_BIT, fragmentShader, "main", nullptr}
    };
    VkVertexInputBindingDescription vertexBinding{};
    vertexBinding.binding = 0;
    vertexBinding.stride = sizeof(nosso::Maxwell3DEngine::RenderVertex);
    vertexBinding.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;
    const VkVertexInputAttributeDescription vertexAttributes[] = {
        {0, 0, VK_FORMAT_R32G32B32A32_SFLOAT,
         static_cast<uint32_t>(offsetof(nosso::Maxwell3DEngine::RenderVertex, position))},
        {1, 0, VK_FORMAT_R32G32B32A32_SFLOAT,
         static_cast<uint32_t>(offsetof(nosso::Maxwell3DEngine::RenderVertex, color))},
        {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT,
         static_cast<uint32_t>(offsetof(nosso::Maxwell3DEngine::RenderVertex, normal))},
        {3, 0, VK_FORMAT_R32G32B32A32_SFLOAT,
         static_cast<uint32_t>(offsetof(nosso::Maxwell3DEngine::RenderVertex, texcoord))}
    };
    VkPipelineVertexInputStateCreateInfo vertexInput{
        VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    vertexInput.vertexBindingDescriptionCount = 1;
    vertexInput.pVertexBindingDescriptions = &vertexBinding;
    vertexInput.vertexAttributeDescriptionCount = 4;
    vertexInput.pVertexAttributeDescriptions = vertexAttributes;
    VkPipelineInputAssemblyStateCreateInfo assembly{
        VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO};
    assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo viewport{
        VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO};
    viewport.viewportCount = 1;
    viewport.scissorCount = 1;

    VkPipelineRasterizationStateCreateInfo raster{
        VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO};
    raster.polygonMode = VK_POLYGON_MODE_FILL;
    raster.cullMode = VK_CULL_MODE_NONE;
    raster.frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    raster.lineWidth = 1.0f;

    VkPipelineMultisampleStateCreateInfo multisample{
        VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO};
    multisample.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    VkPipelineDepthStencilStateCreateInfo depthStencil{
        VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO};
    depthStencil.depthBoundsTestEnable = VK_FALSE;
    depthStencil.stencilTestEnable = VK_FALSE;

    VkPipelineColorBlendAttachmentState blendAttachment{};
    blendAttachment.colorWriteMask = VK_COLOR_COMPONENT_R_BIT |
        VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    VkPipelineColorBlendStateCreateInfo blend{
        VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO};
    blend.attachmentCount = 1;
    blend.pAttachments = &blendAttachment;

    const VkDynamicState dynamicStates[] = {
        VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR
    };
    VkPipelineDynamicStateCreateInfo dynamic{
        VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO};
    dynamic.dynamicStateCount = 2;
    dynamic.pDynamicStates = dynamicStates;

    VkPipelineLayoutCreateInfo layoutInfo{
        VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    result = vkCreatePipelineLayout(device, &layoutInfo, nullptr,
                                    &graphicsPipelineLayout);
    if (result == VK_SUCCESS) {
        const VkPrimitiveTopology topologies[] = {
            VK_PRIMITIVE_TOPOLOGY_POINT_LIST,
            VK_PRIMITIVE_TOPOLOGY_LINE_LIST,
            VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST
        };
        VkGraphicsPipelineCreateInfo pipelineInfo{
            VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO};
        pipelineInfo.stageCount = 2;
        pipelineInfo.pStages = stages;
        pipelineInfo.pVertexInputState = &vertexInput;
        pipelineInfo.pInputAssemblyState = &assembly;
        pipelineInfo.pViewportState = &viewport;
        pipelineInfo.pRasterizationState = &raster;
        pipelineInfo.pMultisampleState = &multisample;
        pipelineInfo.pDepthStencilState = &depthStencil;
        pipelineInfo.pColorBlendState = &blend;
        pipelineInfo.pDynamicState = &dynamic;
        pipelineInfo.layout = graphicsPipelineLayout;
        pipelineInfo.renderPass = renderPass;
        pipelineInfo.subpass = 0;
        // O caminho de diagnóstico cria somente tres pipelines basicos.
        // A matriz anterior criava 96 pipelines durante a inicializacao e
        // pressionava desnecessariamente drivers moveis. Variantes de depth
        // serao adicionadas quando o estado Maxwell completo estiver pronto.
        depthStencil.depthTestEnable = VK_FALSE;
        depthStencil.depthWriteEnable = VK_FALSE;
        depthStencil.depthCompareOp = VK_COMPARE_OP_LESS_OR_EQUAL;
        for (std::size_t topology = 0; topology < 3 && result == VK_SUCCESS; ++topology) {
            assembly.topology = topologies[topology];
            const std::size_t index = topology * 32U;
            result = vkCreateGraphicsPipelines(device, VK_NULL_HANDLE, 1,
                &pipelineInfo, nullptr, &graphicsPipelines[index]);
        }
    }

    vkDestroyShaderModule(device, fragmentShader, nullptr);
    vkDestroyShaderModule(device, vertexShader, nullptr);
    if (result != VK_SUCCESS) {
        error = errorText("vkCreateGraphicsPipelines", result);
        return false;
    }
    return true;
}

bool createGeometryBuffer(std::string& error) {
    VkBufferCreateInfo bufferInfo{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bufferInfo.size = geometryCapacity;
    bufferInfo.usage = VK_BUFFER_USAGE_VERTEX_BUFFER_BIT;
    bufferInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    VkResult result = vkCreateBuffer(device, &bufferInfo, nullptr, &geometryBuffer);
    if (result != VK_SUCCESS) {
        error = errorText("vkCreateBuffer(geometry)", result);
        return false;
    }
    VkMemoryRequirements requirements{};
    vkGetBufferMemoryRequirements(device, geometryBuffer, &requirements);
    VkPhysicalDeviceMemoryProperties memoryProperties{};
    vkGetPhysicalDeviceMemoryProperties(physicalDevice, &memoryProperties);
    uint32_t memoryType = UINT32_MAX;
    for (uint32_t i = 0; i < memoryProperties.memoryTypeCount; ++i) {
        if ((requirements.memoryTypeBits & (1U << i)) != 0 &&
            (memoryProperties.memoryTypes[i].propertyFlags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT) != 0) {
            memoryType = i;
            geometryMemoryFlags = memoryProperties.memoryTypes[i].propertyFlags;
            if ((geometryMemoryFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) != 0) break;
        }
    }
    if (memoryType == UINT32_MAX) {
        error = "ERRO: GPU nao oferece memoria HOST_VISIBLE para vertices.";
        return false;
    }
    VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocation.allocationSize = requirements.size;
    allocation.memoryTypeIndex = memoryType;
    result = vkAllocateMemory(device, &allocation, nullptr, &geometryMemory);
    if (result != VK_SUCCESS) {
        error = errorText("vkAllocateMemory(geometry)", result);
        return false;
    }
    result = vkBindBufferMemory(device, geometryBuffer, geometryMemory, 0);
    if (result != VK_SUCCESS) {
        error = errorText("vkBindBufferMemory(geometry)", result);
        return false;
    }
    return true;
}

bool createDepthResources(std::string& error) {
    const VkFormat candidates[] = {
        VK_FORMAT_D32_SFLOAT, VK_FORMAT_D24_UNORM_S8_UINT, VK_FORMAT_D16_UNORM
    };
    for (VkFormat candidate : candidates) {
        VkFormatProperties properties{};
        vkGetPhysicalDeviceFormatProperties(physicalDevice, candidate, &properties);
        if ((properties.optimalTilingFeatures &
             VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) != 0) {
            depthFormat = candidate;
            break;
        }
    }
    if (depthFormat == VK_FORMAT_UNDEFINED) {
        error = "ERRO: nenhum formato Vulkan de profundidade suportado.";
        return false;
    }

    VkImageCreateInfo imageInfo{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    imageInfo.imageType = VK_IMAGE_TYPE_2D;
    imageInfo.format = depthFormat;
    imageInfo.extent = {swapchainExtent.width, swapchainExtent.height, 1};
    imageInfo.mipLevels = 1;
    imageInfo.arrayLayers = 1;
    imageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    imageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    imageInfo.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    imageInfo.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    imageInfo.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    VkResult result = vkCreateImage(device, &imageInfo, nullptr, &depthImage);
    if (result != VK_SUCCESS) {
        error = errorText("vkCreateImage(depth)", result);
        return false;
    }

    VkMemoryRequirements requirements{};
    vkGetImageMemoryRequirements(device, depthImage, &requirements);
    VkPhysicalDeviceMemoryProperties memoryProperties{};
    vkGetPhysicalDeviceMemoryProperties(physicalDevice, &memoryProperties);
    uint32_t memoryType = UINT32_MAX;
    for (uint32_t i = 0; i < memoryProperties.memoryTypeCount; ++i) {
        if ((requirements.memoryTypeBits & (1U << i)) != 0 &&
            (memoryProperties.memoryTypes[i].propertyFlags &
             VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT) != 0) {
            memoryType = i;
            break;
        }
    }
    if (memoryType == UINT32_MAX) {
        for (uint32_t i = 0; i < memoryProperties.memoryTypeCount; ++i) {
            if ((requirements.memoryTypeBits & (1U << i)) != 0) {
                memoryType = i;
                break;
            }
        }
    }
    if (memoryType == UINT32_MAX) {
        error = "ERRO: memoria Vulkan incompativel com depth image.";
        return false;
    }
    VkMemoryAllocateInfo allocation{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
    allocation.allocationSize = requirements.size;
    allocation.memoryTypeIndex = memoryType;
    result = vkAllocateMemory(device, &allocation, nullptr, &depthMemory);
    if (result != VK_SUCCESS) {
        error = errorText("vkAllocateMemory(depth)", result);
        return false;
    }
    result = vkBindImageMemory(device, depthImage, depthMemory, 0);
    if (result != VK_SUCCESS) {
        error = errorText("vkBindImageMemory(depth)", result);
        return false;
    }
    VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    viewInfo.image = depthImage;
    viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    viewInfo.format = depthFormat;
    viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    viewInfo.subresourceRange.baseMipLevel = 0;
    viewInfo.subresourceRange.levelCount = 1;
    viewInfo.subresourceRange.baseArrayLayer = 0;
    viewInfo.subresourceRange.layerCount = 1;
    result = vkCreateImageView(device, &viewInfo, nullptr, &depthImageView);
    if (result != VK_SUCCESS) {
        error = errorText("vkCreateImageView(depth)", result);
        return false;
    }
    return true;
}

bool createFrameResources(std::string& error) {
    VkAttachmentDescription color{};
    color.format = swapchainFormat;
    color.samples = VK_SAMPLE_COUNT_1_BIT;
    color.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    color.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    color.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    color.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    color.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    color.finalLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

    VkAttachmentDescription depth{};
    depth.format = depthFormat;
    depth.samples = VK_SAMPLE_COUNT_1_BIT;
    depth.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    depth.storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    depth.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    depth.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    depth.finalLayout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkAttachmentReference colorReference{};
    colorReference.attachment = 0;
    colorReference.layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL;
    VkAttachmentReference depthReference{};
    depthReference.attachment = 1;
    depthReference.layout = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

    VkSubpassDescription subpass{};
    subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    subpass.colorAttachmentCount = 1;
    subpass.pColorAttachments = &colorReference;
    subpass.pDepthStencilAttachment = &depthReference;

    VkSubpassDependency dependency{};
    dependency.srcSubpass = VK_SUBPASS_EXTERNAL;
    dependency.dstSubpass = 0;
    dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT |
        VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
        VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT;
    dependency.dstStageMask = dependency.srcStageMask;
    dependency.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT |
        VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

    const VkAttachmentDescription attachments[] = {color, depth};
    VkRenderPassCreateInfo passInfo{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    passInfo.attachmentCount = 2;
    passInfo.pAttachments = attachments;
    passInfo.subpassCount = 1;
    passInfo.pSubpasses = &subpass;
    passInfo.dependencyCount = 1;
    passInfo.pDependencies = &dependency;
    if (!createDepthResources(error)) return false;
    VkResult result = vkCreateRenderPass(device, &passInfo, nullptr, &renderPass);
    if (result != VK_SUCCESS) {
        error = errorText("vkCreateRenderPass", result);
        return false;
    }
    if (!createGraphicsPipeline(error)) return false;
    if (!createGeometryBuffer(error)) return false;

    imageViews.resize(swapchainImages.size(), VK_NULL_HANDLE);
    framebuffers.resize(swapchainImages.size(), VK_NULL_HANDLE);
    for (size_t i = 0; i < swapchainImages.size(); ++i) {
        VkImageViewCreateInfo viewInfo{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
        viewInfo.image = swapchainImages[i];
        viewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
        viewInfo.format = swapchainFormat;
        viewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        viewInfo.subresourceRange.baseMipLevel = 0;
        viewInfo.subresourceRange.levelCount = 1;
        viewInfo.subresourceRange.baseArrayLayer = 0;
        viewInfo.subresourceRange.layerCount = 1;
        result = vkCreateImageView(device, &viewInfo, nullptr, &imageViews[i]);
        if (result != VK_SUCCESS) {
            error = errorText("vkCreateImageView", result);
            return false;
        }

        VkFramebufferCreateInfo fbInfo{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
        fbInfo.renderPass = renderPass;
        const VkImageView attachments[] = {imageViews[i], depthImageView};
        fbInfo.attachmentCount = 2;
        fbInfo.pAttachments = attachments;
        fbInfo.width = swapchainExtent.width;
        fbInfo.height = swapchainExtent.height;
        fbInfo.layers = 1;
        result = vkCreateFramebuffer(device, &fbInfo, nullptr, &framebuffers[i]);
        if (result != VK_SUCCESS) {
            error = errorText("vkCreateFramebuffer", result);
            return false;
        }
    }

    VkCommandPoolCreateInfo poolInfo{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    poolInfo.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    poolInfo.queueFamilyIndex = queueFamily;
    result = vkCreateCommandPool(device, &poolInfo, nullptr, &commandPool);
    if (result != VK_SUCCESS) {
        error = errorText("vkCreateCommandPool", result);
        return false;
    }

    commandBuffers.resize(framebuffers.size(), VK_NULL_HANDLE);
    VkCommandBufferAllocateInfo allocInfo{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    allocInfo.commandPool = commandPool;
    allocInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    allocInfo.commandBufferCount = static_cast<uint32_t>(commandBuffers.size());
    result = vkAllocateCommandBuffers(device, &allocInfo, commandBuffers.data());
    if (result != VK_SUCCESS) {
        error = errorText("vkAllocateCommandBuffers", result);
        return false;
    }

    // Record per acquired image in drawFrame: Maxwell produces geometry asynchronously.

    VkSemaphoreCreateInfo semaphoreInfo{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    result = vkCreateSemaphore(device, &semaphoreInfo, nullptr, &imageAvailable);
    if (result != VK_SUCCESS) {
        error = errorText("vkCreateSemaphore(imageAvailable)", result);
        return false;
    }
    result = vkCreateSemaphore(device, &semaphoreInfo, nullptr, &renderFinished);
    if (result != VK_SUCCESS) {
        error = errorText("vkCreateSemaphore(renderFinished)", result);
        return false;
    }

    VkFenceCreateInfo fenceInfo{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fenceInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    result = vkCreateFence(device, &fenceInfo, nullptr, &frameFence);
    if (result != VK_SUCCESS) {
        error = errorText("vkCreateFence", result);
        return false;
    }
    return true;
}

std::string drawFrame() {
    if (!device || !swapchain || !frameFence || commandBuffers.empty() ||
        !geometryBuffer || !geometryMemory)
        return "ERRO: backend Vulkan ou buffer de geometria nao esta pronto.";
    VkResult result = vkWaitForFences(device, 1, &frameFence, VK_TRUE, UINT64_MAX);
    if (result != VK_SUCCESS) return errorText("vkWaitForFences", result);
    uint32_t imageIndex = 0;
    result = vkAcquireNextImageKHR(device, swapchain, UINT64_MAX,
        imageAvailable, VK_NULL_HANDLE, &imageIndex);
    if (result == VK_ERROR_OUT_OF_DATE_KHR)
        return "SWAPCHAIN_OUT_OF_DATE: precisa recriar a Surface.";
    if (result != VK_SUCCESS && result != VK_SUBOPTIMAL_KHR)
        return errorText("vkAcquireNextImageKHR", result);
    if (imageIndex >= commandBuffers.size() || imageIndex >= framebuffers.size())
        return "ERRO: indice de imagem fora dos recursos de frame.";

    auto frame = pendingDrawQueue.takeFrame();
    if (frame.vertexCount > geometryCapacity / sizeof(nosso::Maxwell3DEngine::RenderVertex) ||
        frame.vertexCount > static_cast<std::size_t>(UINT32_MAX))
        return "ERRO: geometria acumulada excede o buffer de vertices Vulkan.";

    std::vector<nosso::Maxwell3DEngine::RenderVertex> vertices;
    try {
        vertices.reserve(frame.vertexCount);
        for (const auto& draw : frame.draws)
            vertices.insert(vertices.end(), draw.vertices.begin(), draw.vertices.end());
    } catch (...) {
        return "ERRO: memoria insuficiente para consolidar os desenhos do frame.";
    }
    if (!vertices.empty()) {
        const VkDeviceSize bytes = vertices.size() * sizeof(vertices[0]);
        void* mapped = nullptr;
        result = vkMapMemory(device, geometryMemory, 0, VK_WHOLE_SIZE, 0, &mapped);
        if (result != VK_SUCCESS) return errorText("vkMapMemory(geometry)", result);
        std::memcpy(mapped, vertices.data(), static_cast<std::size_t>(bytes));
        if ((geometryMemoryFlags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT) == 0) {
            VkMappedMemoryRange range{VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE};
            range.memory = geometryMemory;
            range.offset = 0;
            range.size = VK_WHOLE_SIZE;
            result = vkFlushMappedMemoryRanges(device, 1, &range);
            if (result != VK_SUCCESS) {
                vkUnmapMemory(device, geometryMemory);
                return errorText("vkFlushMappedMemoryRanges(geometry)", result);
            }
        }
        vkUnmapMemory(device, geometryMemory);
    }

    VkCommandBuffer command = commandBuffers[imageIndex];
    result = vkResetCommandBuffer(command, 0);
    if (result != VK_SUCCESS) return errorText("vkResetCommandBuffer", result);
    VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
    begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    result = vkBeginCommandBuffer(command, &begin);
    if (result != VK_SUCCESS) return errorText("vkBeginCommandBuffer", result);
    VkClearValue clearValues[2]{};
    clearValues[0].color = {{0.035f, 0.075f, 0.14f, 1.0f}};
    clearValues[1].depthStencil = {1.0f, 0};
    VkRenderPassBeginInfo render{VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO};
    render.renderPass = renderPass;
    render.framebuffer = framebuffers[imageIndex];
    render.renderArea.extent = swapchainExtent;
    render.clearValueCount = 2;
    render.pClearValues = clearValues;
    vkCmdBeginRenderPass(command, &render, VK_SUBPASS_CONTENTS_INLINE);

    if (!vertices.empty()) {
        const VkDeviceSize offset = 0;
        vkCmdBindVertexBuffers(command, 0, 1, &geometryBuffer, &offset);
    }

    uint32_t firstVertex = 0;
    for (const auto& draw : frame.draws) {
        const uint32_t drawFirstVertex = firstVertex;
        firstVertex += static_cast<uint32_t>(draw.vertices.size());
        const std::size_t topologyIndex =
            draw.primitive == nosso::Maxwell3DEngine::Primitive::Points ? 0U :
            draw.primitive == nosso::Maxwell3DEngine::Primitive::Lines ? 1U : 2U;
        // Nesta etapa, usa-se o pipeline basico da topologia. O teste de
        // profundidade ainda nao e traduzido integralmente do estado Maxwell.
        const std::size_t pipelineIndex = topologyIndex * 32U;
        if (pipelineIndex >= graphicsPipelines.size() ||
            !graphicsPipelines[pipelineIndex])
            continue;

        vkCmdBindPipeline(command, VK_PIPELINE_BIND_POINT_GRAPHICS,
                          graphicsPipelines[pipelineIndex]);

        VkViewport viewport{};
        viewport.width = static_cast<float>(swapchainExtent.width);
        viewport.height = static_cast<float>(swapchainExtent.height);
        viewport.minDepth = 0.0f;
        viewport.maxDepth = 1.0f;
        const auto& guestViewport = draw.viewport;
        if (guestViewport.valid && std::isfinite(guestViewport.x) &&
            std::isfinite(guestViewport.y) && std::isfinite(guestViewport.width) &&
            std::isfinite(guestViewport.height) && guestViewport.width > 0.0f &&
            guestViewport.height > 0.0f && std::isfinite(guestViewport.minDepth) &&
            std::isfinite(guestViewport.maxDepth)) {
            viewport.x = guestViewport.x;
            viewport.y = guestViewport.y;
            viewport.width = guestViewport.width;
            viewport.height = guestViewport.height;
            viewport.minDepth = std::clamp(guestViewport.minDepth, 0.0f, 1.0f);
            viewport.maxDepth = std::clamp(guestViewport.maxDepth, viewport.minDepth, 1.0f);
        }

        VkRect2D scissor{};
        scissor.extent = swapchainExtent;
        const auto& guestScissor = draw.scissor;
        if (guestScissor.valid && guestScissor.enabled) {
            const int64_t left = std::clamp<int64_t>(
                guestScissor.x, 0, swapchainExtent.width);
            const int64_t top = std::clamp<int64_t>(
                guestScissor.y, 0, swapchainExtent.height);
            const int64_t right = std::clamp<int64_t>(
                static_cast<int64_t>(guestScissor.x) + guestScissor.width,
                left, swapchainExtent.width);
            const int64_t bottom = std::clamp<int64_t>(
                static_cast<int64_t>(guestScissor.y) + guestScissor.height,
                top, swapchainExtent.height);
            scissor.offset = {static_cast<int32_t>(left), static_cast<int32_t>(top)};
            scissor.extent = {static_cast<uint32_t>(right - left),
                              static_cast<uint32_t>(bottom - top)};
        }
        vkCmdSetViewport(command, 0, 1, &viewport);
        vkCmdSetScissor(command, 0, 1, &scissor);
        vkCmdDraw(command, static_cast<uint32_t>(draw.vertices.size()),
                  1, drawFirstVertex, 0);
    }
    vkCmdEndRenderPass(command);
    result = vkEndCommandBuffer(command);
    if (result != VK_SUCCESS) return errorText("vkEndCommandBuffer", result);
    result = vkResetFences(device, 1, &frameFence);
    if (result != VK_SUCCESS) return errorText("vkResetFences", result);
    VkPipelineStageFlags waitStage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo submit{VK_STRUCTURE_TYPE_SUBMIT_INFO};
    submit.waitSemaphoreCount = 1;
    submit.pWaitSemaphores = &imageAvailable;
    submit.pWaitDstStageMask = &waitStage;
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &command;
    submit.signalSemaphoreCount = 1;
    submit.pSignalSemaphores = &renderFinished;
    result = vkQueueSubmit(graphicsQueue, 1, &submit, frameFence);
    if (result != VK_SUCCESS) {
        vkDestroyFence(device, frameFence, nullptr);
        frameFence = VK_NULL_HANDLE;
        VkFenceCreateInfo recoveryInfo{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        recoveryInfo.flags = VK_FENCE_CREATE_SIGNALED_BIT;
        const VkResult recovery = vkCreateFence(device, &recoveryInfo, nullptr, &frameFence);
        if (recovery != VK_SUCCESS) frameFence = VK_NULL_HANDLE;
        return errorText("vkQueueSubmit", result);
    }
    VkPresentInfoKHR present{VK_STRUCTURE_TYPE_PRESENT_INFO_KHR};
    present.waitSemaphoreCount = 1;
    present.pWaitSemaphores = &renderFinished;
    present.swapchainCount = 1;
    present.pSwapchains = &swapchain;
    present.pImageIndices = &imageIndex;
    result = vkQueuePresentKHR(presentQueue, &present);
    // Este backend de diagnostico mantem apenas um frame em voo. Esperar a
    // fila de apresentacao garante que renderFinished foi consumido antes
    // de reutilizar o semaforo no proximo frame.
    const VkResult presentIdle = vkQueueWaitIdle(presentQueue);
    if (presentIdle != VK_SUCCESS)
        return errorText("vkQueueWaitIdle(present)", presentIdle);
    if (result == VK_ERROR_OUT_OF_DATE_KHR)
        return "SWAPCHAIN_OUT_OF_DATE: apresentacao exige nova swapchain.";
    if (result == VK_SUBOPTIMAL_KHR)
        return vertices.empty()
            ? "FRAME_SUBOPTIMAL: frame apresentado; dimensoes da swapchain precisam ser atualizadas."
            : "FRAME_SUBOPTIMAL: geometria apresentada; dimensoes da swapchain precisam ser atualizadas.";
    if (result != VK_SUCCESS) return errorText("vkQueuePresentKHR", result);
    return vertices.empty()
        ? "FRAME_OK: Vulkan apresentou frame; aguardando geometria Maxwell."
        : "FRAME_OK: geometria Maxwell enviada ao pipeline Vulkan (pontos/linhas/triangulos).";
}

} // namespace

extern "C" JNIEXPORT jstring JNICALL
Java_com_ruanjonesjr_nossoemulador_MainActivity_nativeStart(
        JNIEnv* env, jclass, jobject javaSurface) {
    destroyBackend();
    maxwellGpuRuntime.setDrawHandler([](const nosso::Maxwell3DEngine::DrawCommand& command) {
        if (!command.renderPacketValid) return;
        const std::size_t count = command.renderVertices.size();
        const bool validCount = command.renderPrimitive == nosso::Maxwell3DEngine::Primitive::Points
            ? count != 0U
            : command.renderPrimitive == nosso::Maxwell3DEngine::Primitive::Lines
                ? count >= 2U && (count % 2U) == 0U
                : command.renderPrimitive == nosso::Maxwell3DEngine::Primitive::Triangles
                    ? count >= 3U && (count % 3U) == 0U : false;
        if (!validCount) return;
        pendingDrawQueue.enqueue(command);
    });
    if (javaSurface == nullptr) {
        return env->NewStringUTF("FALHA_ANDROID_SURFACE: objeto Surface JNI nulo.");
    }
    vulkanLog("START", "convertendo Surface Java para ANativeWindow");
    nativeWindow = ANativeWindow_fromSurface(env, javaSurface);
    if (!nativeWindow) {
        const std::string message = "FALHA_ANDROID_SURFACE: ANativeWindow_fromSurface retornou nulo.";
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }
    const int windowWidth = ANativeWindow_getWidth(nativeWindow);
    const int windowHeight = ANativeWindow_getHeight(nativeWindow);
    if (windowWidth <= 0 || windowHeight <= 0) {
        destroyBackend();
        return env->NewStringUTF("FALHA_ANDROID_SURFACE: janela nativa ainda nao possui dimensoes validas.");
    }

    uint32_t extensionCount = 0;
    vulkanLog("INSTANCE_EXTENSIONS", "consultando extensoes do loader");
    VkResult result = vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, nullptr);
    if (result != VK_SUCCESS || extensionCount == 0) {
        const std::string message = result != VK_SUCCESS
            ? errorText("ENUMERATE_INSTANCE_EXTENSIONS", result)
            : "FALHA_EXTENSOES_INSTANCE: loader nao anunciou extensoes Vulkan.";
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }
    std::vector<VkExtensionProperties> instanceExtensions(extensionCount);
    result = vkEnumerateInstanceExtensionProperties(
            nullptr, &extensionCount, instanceExtensions.data());
    if (result != VK_SUCCESS) {
        const std::string message = errorText("ENUMERATE_INSTANCE_EXTENSIONS_DATA", result);
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }
    const bool hasSurface = hasExtension(instanceExtensions, VK_KHR_SURFACE_EXTENSION_NAME);
    const bool hasAndroidSurface =
        hasExtension(instanceExtensions, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME);
    if (!hasSurface || !hasAndroidSurface) {
        std::ostringstream diagnostic;
        diagnostic << "FALHA_EXTENSOES_INSTANCE: faltam";
        if (!hasSurface) diagnostic << " VK_KHR_surface";
        if (!hasAndroidSurface) diagnostic << " VK_KHR_android_surface";
        diagnostic << "\nDisponiveis: " << extensionList(instanceExtensions);
        const std::string message = diagnostic.str();
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }

    const char* enabledExtensions[] = {
        VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME
    };
    VkApplicationInfo appInfo{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    appInfo.pApplicationName = "NOSSO-EMULADOR";
    appInfo.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
    appInfo.pEngineName = "NOSSO Vulkan Backend";
    appInfo.engineVersion = VK_MAKE_VERSION(0, 1, 0);
    appInfo.apiVersion = VK_API_VERSION_1_0;
    VkInstanceCreateInfo instanceInfo{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    instanceInfo.pApplicationInfo = &appInfo;
    instanceInfo.enabledExtensionCount = 2;
    instanceInfo.ppEnabledExtensionNames = enabledExtensions;
    vulkanLog("CREATE_INSTANCE", "criando VkInstance com extensoes verificadas");
    result = vkCreateInstance(&instanceInfo, nullptr, &instance);
    if (result != VK_SUCCESS) {
        const std::string message = errorText("VK_CREATE_INSTANCE", result);
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }

    VkAndroidSurfaceCreateInfoKHR surfaceInfo{
        VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
    surfaceInfo.window = nativeWindow;
    vulkanLog("CREATE_ANDROID_SURFACE", "criando VkSurfaceKHR");
    result = vkCreateAndroidSurfaceKHR(instance, &surfaceInfo, nullptr, &surface);
    if (result != VK_SUCCESS) {
        const std::string message = errorText("VK_CREATE_ANDROID_SURFACE", result);
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }

    uint32_t physicalCount = 0;
    vulkanLog("PHYSICAL_DEVICES", "enumerando GPUs Vulkan");
    result = vkEnumeratePhysicalDevices(instance, &physicalCount, nullptr);
    if (result != VK_SUCCESS || physicalCount == 0) {
        const std::string message = "ERRO: nenhuma GPU Vulkan fisica encontrada.";
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }
    std::vector<VkPhysicalDevice> physicalDevices(physicalCount);
    result = vkEnumeratePhysicalDevices(instance, &physicalCount, physicalDevices.data());
    if (result != VK_SUCCESS) {
        const std::string message = errorText("vkEnumeratePhysicalDevices", result);
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }

    // Snapdragon-first: Qualcomm identifica Adreno pelo vendorID 0x5143.
    // A fila de graficos e a fila de apresentacao podem ser diferentes.
    // O Vulkan permite essa configuracao; exigir uma unica fila rejeita
    // dispositivos validos sem necessidade.
    bool selected = false;
    int bestDeviceScore = -1;
    VkPhysicalDeviceProperties selectedProperties{};
    for (VkPhysicalDevice candidate : physicalDevices) {
        VkPhysicalDeviceProperties candidateProperties{};
        vkGetPhysicalDeviceProperties(candidate, &candidateProperties);

        uint32_t familyCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &familyCount, nullptr);
        if (familyCount == 0) continue;
        std::vector<VkQueueFamilyProperties> families(familyCount);
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &familyCount, families.data());

        uint32_t candidateGraphicsFamily = UINT32_MAX;
        uint32_t candidatePresentFamily = UINT32_MAX;
        int graphicsScore = -1;
        for (uint32_t i = 0; i < familyCount; ++i) {
            if (!families[i].queueCount) continue;

            if (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) {
                int score = (families[i].queueFlags & VK_QUEUE_COMPUTE_BIT) ? 10 : 0;
                if (score > graphicsScore) {
                    graphicsScore = score;
                    candidateGraphicsFamily = i;
                }
            }

            VkBool32 canPresent = VK_FALSE;
            const VkResult presentResult =
                vkGetPhysicalDeviceSurfaceSupportKHR(candidate, i, surface, &canPresent);
            if (presentResult != VK_SUCCESS) {
                std::ostringstream detail;
                detail << "device=" << candidateProperties.deviceName
                       << " queueFamily=" << i << " "
                       << vkResultName(presentResult) << " ("
                       << static_cast<int>(presentResult) << ")";
                vulkanLog("QUEUE_PRESENT_QUERY_FAILED", detail.str().c_str());
                continue;
            }
            if (canPresent && candidatePresentFamily == UINT32_MAX)
                candidatePresentFamily = i;
        }

        if (candidateGraphicsFamily == UINT32_MAX ||
            candidatePresentFamily == UINT32_MAX)
            continue;

        // Preferir a mesma fila reduz sincronizacao entre filas, mas nao e
        // requisito de compatibilidade.
        int score = 0;
        if (candidateProperties.vendorID == 0x5143U) score += 10000;
        if (candidateProperties.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)
            score += 500;
        else if (candidateProperties.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU)
            score += 250;
        if (families[candidateGraphicsFamily].queueFlags & VK_QUEUE_COMPUTE_BIT)
            score += 50;
        if (candidateGraphicsFamily == candidatePresentFamily) score += 25;

        if (score > bestDeviceScore) {
            bestDeviceScore = score;
            physicalDevice = candidate;
            queueFamily = candidateGraphicsFamily;
            presentQueueFamily = candidatePresentFamily;
            selectedProperties = candidateProperties;
            selected = true;
        }
    }
    if (!selected) {
        const std::string message =
            "ERRO: GPU Vulkan sem fila GRAPHICS ou fila PRESENT compativel com a Surface.";
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }

    gpuName = selectedProperties.deviceName;
    {
        std::ostringstream detail;
        detail << "GPU selecionada: " << selectedProperties.deviceName
               << " vendorID=0x" << std::hex << selectedProperties.vendorID
               << " deviceID=0x" << selectedProperties.deviceID << std::dec
               << " graphicsQueueFamily=" << queueFamily
               << " presentQueueFamily=" << presentQueueFamily;
        vulkanLog("GPU_SELECTED", detail.str().c_str());
    }
    VkPhysicalDeviceFeatures supportedFeatures{};
    vkGetPhysicalDeviceFeatures(physicalDevice, &supportedFeatures);

    uint32_t devExtCount = 0;
    result = vkEnumerateDeviceExtensionProperties(physicalDevice, nullptr, &devExtCount, nullptr);
    if (result != VK_SUCCESS) {
        const std::string message = errorText("vkEnumerateDeviceExtensionProperties(count)", result);
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }
    std::vector<VkExtensionProperties> devExtensions(devExtCount);
    if (devExtCount != 0) {
        result = vkEnumerateDeviceExtensionProperties(
                physicalDevice, nullptr, &devExtCount, devExtensions.data());
        if (result != VK_SUCCESS) {
            const std::string message = errorText("vkEnumerateDeviceExtensionProperties(data)", result);
            destroyBackend();
            return env->NewStringUTF(message.c_str());
        }
    }
    if (!hasExtension(devExtensions, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) {
        const std::string message = "FALHA_EXTENSAO_DEVICE: VK_KHR_swapchain indisponivel. Disponiveis: " +
            extensionList(devExtensions);
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }

    const float priority = 1.0f;
    std::array<VkDeviceQueueCreateInfo, 2> queueInfos{};
    queueInfos[0].sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queueInfos[0].queueFamilyIndex = queueFamily;
    queueInfos[0].queueCount = 1;
    queueInfos[0].pQueuePriorities = &priority;
    uint32_t queueInfoCount = 1;
    if (presentQueueFamily != queueFamily) {
        queueInfos[1].sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        queueInfos[1].queueFamilyIndex = presentQueueFamily;
        queueInfos[1].queueCount = 1;
        queueInfos[1].pQueuePriorities = &priority;
        queueInfoCount = 2;
    }
    const char* swapchainExtension = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    VkDeviceCreateInfo deviceInfo{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    deviceInfo.queueCreateInfoCount = queueInfoCount;
    deviceInfo.pQueueCreateInfos = queueInfos.data();
    deviceInfo.enabledExtensionCount = 1;
    deviceInfo.ppEnabledExtensionNames = &swapchainExtension;
    vulkanLog("CREATE_DEVICE", gpuName.c_str());
    result = vkCreateDevice(physicalDevice, &deviceInfo, nullptr, &device);
    if (result != VK_SUCCESS) {
        const std::string message = errorText("VK_CREATE_DEVICE", result);
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }
    vkGetDeviceQueue(device, queueFamily, 0, &graphicsQueue);
    vkGetDeviceQueue(device, presentQueueFamily, 0, &presentQueue);

    VkSurfaceCapabilitiesKHR caps{};
    result = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(physicalDevice, surface, &caps);
    if (result != VK_SUCCESS) {
        const std::string message = errorText("vkGetPhysicalDeviceSurfaceCapabilitiesKHR", result);
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }

    uint32_t formatCount = 0;
    result = vkGetPhysicalDeviceSurfaceFormatsKHR(
            physicalDevice, surface, &formatCount, nullptr);
    if (result != VK_SUCCESS || formatCount == 0) {
        const std::string message = result != VK_SUCCESS
            ? errorText("vkGetPhysicalDeviceSurfaceFormatsKHR(count)", result)
            : "ERRO: Surface sem formatos Vulkan.";
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }
    std::vector<VkSurfaceFormatKHR> formats(formatCount);
    result = vkGetPhysicalDeviceSurfaceFormatsKHR(
            physicalDevice, surface, &formatCount, formats.data());
    if (result != VK_SUCCESS || formatCount == 0) {
        const std::string message = errorText("vkGetPhysicalDeviceSurfaceFormatsKHR(data)", result);
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }
    formats.resize(formatCount);

    uint32_t modeCount = 0;
    result = vkGetPhysicalDeviceSurfacePresentModesKHR(
            physicalDevice, surface, &modeCount, nullptr);
    if (result != VK_SUCCESS || modeCount == 0) {
        const std::string message = result != VK_SUCCESS
            ? errorText("vkGetPhysicalDeviceSurfacePresentModesKHR(count)", result)
            : "ERRO: Surface sem modos de apresentacao.";
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }
    std::vector<VkPresentModeKHR> modes(modeCount);
    result = vkGetPhysicalDeviceSurfacePresentModesKHR(
            physicalDevice, surface, &modeCount, modes.data());
    if (result != VK_SUCCESS || modeCount == 0) {
        const std::string message = errorText("vkGetPhysicalDeviceSurfacePresentModesKHR(data)", result);
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }
    modes.resize(modeCount);

    // Algumas implementacoes Vulkan podem anunciar um unico formato
    // VK_FORMAT_UNDEFINED: nesse caso a aplicacao escolhe qualquer formato
    // suportado, mantendo o colorspace anunciado pela Surface.
    VkSurfaceFormatKHR chosen = formats[0];
    if (formats.size() == 1 && formats[0].format == VK_FORMAT_UNDEFINED) {
        chosen.format = VK_FORMAT_B8G8R8A8_UNORM;
    } else {
        const VkFormat preferredFormats[] = {
            VK_FORMAT_B8G8R8A8_UNORM,
            VK_FORMAT_R8G8B8A8_UNORM,
            VK_FORMAT_B8G8R8A8_SRGB,
            VK_FORMAT_R8G8B8A8_SRGB
        };
        bool preferredFound = false;
        for (VkFormat preferred : preferredFormats) {
            const auto match = std::find_if(formats.begin(), formats.end(),
                [preferred](const VkSurfaceFormatKHR& candidate) {
                    return candidate.format == preferred;
                });
            if (match != formats.end()) {
                chosen = *match;
                preferredFound = true;
                break;
            }
        }
        if (!preferredFound && chosen.format == VK_FORMAT_UNDEFINED) {
            const std::string message =
                "ERRO: Surface anunciou VK_FORMAT_UNDEFINED junto de formatos inconsistentes.";
            destroyBackend();
            return env->NewStringUTF(message.c_str());
        }
    }
    swapchainFormat = chosen.format;

    swapchainExtent = caps.currentExtent;
    if (swapchainExtent.width == UINT32_MAX ||
        swapchainExtent.height == UINT32_MAX) {
        const int width = ANativeWindow_getWidth(nativeWindow);
        const int height = ANativeWindow_getHeight(nativeWindow);
        if (width <= 0 || height <= 0) {
            const std::string message = "ERRO: Surface Android sem dimensoes validas.";
            destroyBackend();
            return env->NewStringUTF(message.c_str());
        }
        swapchainExtent.width = std::clamp(static_cast<uint32_t>(width),
                caps.minImageExtent.width, caps.maxImageExtent.width);
        swapchainExtent.height = std::clamp(static_cast<uint32_t>(height),
                caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    if (swapchainExtent.width == 0 || swapchainExtent.height == 0 ||
        swapchainExtent.width < caps.minImageExtent.width ||
        swapchainExtent.height < caps.minImageExtent.height ||
        swapchainExtent.width > caps.maxImageExtent.width ||
        swapchainExtent.height > caps.maxImageExtent.height) {
        const std::string message = "ERRO: extent da Surface fora dos limites suportados pelo driver.";
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }
    if (caps.minImageCount == 0 ||
        (caps.maxImageCount != 0 && caps.maxImageCount < caps.minImageCount)) {
        const std::string message = "ERRO: limites de quantidade de imagens da swapchain invalidos.";
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }

    uint32_t desiredImages = caps.minImageCount + 1;
    if (caps.maxImageCount && desiredImages > caps.maxImageCount)
        desiredImages = caps.maxImageCount;
    // Keep Android presentation predictable and V-Sync paced.
    const VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
    if (std::find(modes.begin(), modes.end(), presentMode) == modes.end()) {
        const std::string message = "ERRO: VK_PRESENT_MODE_FIFO_KHR nao foi anunciado pela Surface.";
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }

    const std::array<VkCompositeAlphaFlagBitsKHR, 4> alphaModes = {
        VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
        VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
        VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR
    };
    VkCompositeAlphaFlagBitsKHR alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    bool alphaFound = false;
    for (auto option : alphaModes) {
        if (caps.supportedCompositeAlpha & option) {
            alpha = option;
            alphaFound = true;
            break;
        }
    }
    if (!alphaFound || !(caps.supportedUsageFlags & VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)) {
        const std::string message = "ERRO: Surface sem alpha ou uso color attachment compativel.";
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }

    VkSwapchainCreateInfoKHR swapInfo{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    swapInfo.surface = surface;
    swapInfo.minImageCount = desiredImages;
    swapInfo.imageFormat = chosen.format;
    swapInfo.imageColorSpace = chosen.colorSpace;
    swapInfo.imageExtent = swapchainExtent;
    swapInfo.imageArrayLayers = 1;
    swapInfo.imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    const uint32_t queueFamilyIndices[] = {queueFamily, presentQueueFamily};
    if (queueFamily != presentQueueFamily) {
        swapInfo.imageSharingMode = VK_SHARING_MODE_CONCURRENT;
        swapInfo.queueFamilyIndexCount = 2;
        swapInfo.pQueueFamilyIndices = queueFamilyIndices;
    } else {
        swapInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    }
    swapInfo.preTransform = caps.currentTransform;
    swapInfo.compositeAlpha = alpha;
    swapInfo.presentMode = presentMode;
    swapInfo.clipped = VK_TRUE;
    result = vkCreateSwapchainKHR(device, &swapInfo, nullptr, &swapchain);
    if (result != VK_SUCCESS) {
        const std::string message = errorText("vkCreateSwapchainKHR", result);
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }

    result = vkGetSwapchainImagesKHR(device, swapchain, &imageCount, nullptr);
    if (result != VK_SUCCESS || imageCount == 0) {
        const std::string message = errorText("vkGetSwapchainImagesKHR", result);
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }
    swapchainImages.resize(imageCount);
    result = vkGetSwapchainImagesKHR(device, swapchain, &imageCount, swapchainImages.data());
    if (result != VK_SUCCESS) {
        const std::string message = errorText("vkGetSwapchainImagesKHR(data)", result);
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }

    vulkanLog("FRAME_RESOURCES", "criando swapchain, render pass, buffers e pipelines");
    std::string frameError;
    if (!createFrameResources(frameError)) {
        destroyBackend();
        return env->NewStringUTF(frameError.c_str());
    }

    vulkanLog("FIRST_FRAME", "submetendo primeiro frame de teste");
    const std::string firstFrame = drawFrame();
    if (firstFrame.rfind("FRAME_OK:", 0) != 0 &&
        firstFrame.rfind("FRAME_SUBOPTIMAL:", 0) != 0) {
        const std::string message =
            "VULKAN_FRAME_ERRO: instancia, device e swapchain foram criados, "
            "mas o primeiro frame nao foi apresentado corretamente.\n" + firstFrame;
        destroyBackend();
        return env->NewStringUTF(message.c_str());
    }
    std::ostringstream out;
    out << "VULKAN_ANDROID_INICIALIZADO\n";
    out << "GPU: " << gpuName << "\n";
    out << "Vulkan API do driver: " << VK_VERSION_MAJOR(selectedProperties.apiVersion) << "."
        << VK_VERSION_MINOR(selectedProperties.apiVersion) << "." << VK_VERSION_PATCH(selectedProperties.apiVersion) << "\n";
    out << "Driver version: " << selectedProperties.driverVersion
        << " | vendorID: 0x" << std::hex << selectedProperties.vendorID
        << " | deviceID: 0x" << selectedProperties.deviceID << std::dec << "\n";
    out << "Tipo de GPU: ";
    switch (selectedProperties.deviceType) {
        case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: out << "integrada"; break;
        case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: out << "dedicada"; break;
        case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: out << "virtual"; break;
        case VK_PHYSICAL_DEVICE_TYPE_CPU: out << "CPU/software"; break;
        default: out << "outro/desconhecido"; break;
    }
    out << "\nFila graphics+present: " << queueFamily << "\n";
    out << "Recursos: geometryShader=" << (supportedFeatures.geometryShader ? "sim" : "nao")
        << ", tessellationShader=" << (supportedFeatures.tessellationShader ? "sim" : "nao") << "\n";
    out << "Extensoes de instancia: " << extensionList(instanceExtensions) << "\n";
    out << "Extensoes de dispositivo: " << extensionList(devExtensions) << "\n";
    out << "Extensoes opcionais: descriptorIndexing="
        << (hasExtension(devExtensions, VK_EXT_DESCRIPTOR_INDEXING_EXTENSION_NAME) ? "sim" : "nao")
        << ", timelineSemaphore="
        << (hasExtension(devExtensions, VK_KHR_TIMELINE_SEMAPHORE_EXTENSION_NAME) ? "sim" : "nao") << "\n";
    out << "Pipelines criados no teste: 3 (sobrecarga de inicializacao reduzida)\n";
    out << "Surface: " << swapchainExtent.width << "x" << swapchainExtent.height << "\n";
    out << "Swapchain: " << imageCount << " imagens\n";
    out << "Present mode: FIFO (V-Sync)\n";
    out << "Render pass: color CLEAR/STORE; depth CLEAR/DONT_CARE\n";
    out << "Teste: inicializacao e primeiro frame Vulkan; nao e teste de jogo Switch.\n";
    out << firstFrame;
    const std::string message = out.str();
    return env->NewStringUTF(message.c_str());
}


extern "C" JNIEXPORT jboolean JNICALL
Java_com_ruanjonesjr_nossoemulador_MainActivity_nativePauseGuestExecution(JNIEnv*, jclass) {
    if (!guestExecutionRunning.load(std::memory_order_acquire)) return JNI_FALSE;
    guestExecutionPaused.store(true, std::memory_order_release);
    return JNI_TRUE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_ruanjonesjr_nossoemulador_MainActivity_nativeResumeGuestExecution(JNIEnv*, jclass) {
    if (!guestExecutionRunning.load(std::memory_order_acquire) ||
        !guestExecutionPaused.load(std::memory_order_acquire)) return JNI_FALSE;
    guestExecutionPaused.store(false, std::memory_order_release);
    return JNI_TRUE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_ruanjonesjr_nossoemulador_MainActivity_nativeIsGuestExecutionRunning(JNIEnv*, jclass) {
    return guestExecutionRunning.load(std::memory_order_acquire) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_ruanjonesjr_nossoemulador_MainActivity_nativeIsGuestExecutionPaused(JNIEnv*, jclass) {
    return guestExecutionPaused.load(std::memory_order_acquire) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_ruanjonesjr_nossoemulador_MainActivity_nativeCpuSelfTest(JNIEnv* env, jclass) {
    nosso::EmulatorCore core;
    auto respond = [env](const std::string& message) {
        return env->NewStringUTF(message.c_str());
    };
    if (!core.initialize()) return respond("CPU_HLE_ERRO: inicializacao do nucleo falhou.");
    if (!core.mapGuestMemory(0x10000, 0x1000, nosso::MemoryPermission::ReadWrite) ||
        !core.mapGuestMemory(0x20000, 0x1000, nosso::MemoryPermission::ReadWrite)) {
        core.shutdown();
        return respond("CPU_HLE_ERRO: mapeamento de memoria convidada falhou.");
    }

    const std::array<uint32_t, 5> program{{
        0xD2A00041U, // MOVZ X1, #2, LSL #16
        0xF2806001U, // MOVK X1, #0x300
        0xD4000841U, // SVC #0x42 (servico HLE de teste)
        0xF9000020U, // STR X0, [X1]
        0xD503201FU  // NOP
    }};
    if (!core.loadCode(0x10000, program.data(), sizeof(program))) {
        core.shutdown();
        return respond("CPU_HLE_ERRO: escrita do programa de teste falhou.");
    }
    auto process = core.findProcess(core.mainProcessId());
    if (!process || !process->protectMemory(
            0x10000, 0x1000, nosso::MemoryPermission::ReadExecute)) {
        core.shutdown();
        return respond("CPU_HLE_ERRO: protecao RX do codigo falhou.");
    }
    constexpr uint64_t expected = 0x123456789ABCDEF0ULL;
    if (!core.registerSvc(0x42U, [](nosso::hle::SvcContext& context) {
            context.x[0] = 0x123456789ABCDEF0ULL;
            return nosso::hle::SvcResult::Handled;
        }) || !core.start(0x10000, 0x21000)) {
        core.shutdown();
        return respond("CPU_HLE_ERRO: registro SVC ou inicializacao da thread falhou.");
    }

    const auto svc = core.runSlice(3);
    const auto resumed = core.runSlice(2);
    uint64_t returnedValue = 0;
    const bool memoryOk = process->readMemory(0x20300, &returnedValue, sizeof(returnedValue));
    const bool passed = svc.reason == nosso::CpuStopReason::SupervisorCall &&
            resumed.reason == nosso::CpuStopReason::BudgetExhausted &&
            memoryOk && returnedValue == expected;
    std::ostringstream out;
    out << (passed ? "CPU_HLE_OK" : "CPU_HLE_ERRO") << "\n";
    out << "CPU ARM64: " << svc.instructions + resumed.instructions << " instrucoes executadas\n";
    out << "SVC 0x42: " << (svc.reason == nosso::CpuStopReason::SupervisorCall
            ? "despachado e retornou" : "falhou") << "\n";
    out << "Memoria convidada: " << (memoryOk ? "leitura valida" : "falha") << "\n";
    out << "Memoria mapeada: " << std::dec << process->mappedBytes() / 1024U
        << " KiB | handles: " << process->handleCount() << "\n";
    out << "Threads do scheduler: " << core.scheduler().threadCount()
        << " | ativas: " << core.scheduler().liveThreadCount() << "\n";
    out << "Retorno HLE em X0 -> STR: 0x" << std::hex << returnedValue << "\n";
    out << "Escopo: autoteste sintetico do nucleo; nao representa compatibilidade com jogos.";
    core.shutdown();
    return respond(out.str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_ruanjonesjr_nossoemulador_MainActivity_nativeGpuSelfTest(JNIEnv* env, jclass) {
    maxwellGpuRuntime.reset();
    constexpr uint64_t pushbufferAddress = 0x10000;
    if (!maxwellGpuRuntime.mapPushbuffer(pushbufferAddress, 0x1000)) {
        return env->NewStringUTF("MAXWELL_FIFO_ERRO: falha ao mapear pushbuffer.");
    }
    const auto packet = [](uint32_t opcode, uint32_t count,
                           uint32_t subchannel, uint32_t method) {
        return (opcode << 29U) | (count << 16U) | (subchannel << 13U) | method;
    };
    const uint32_t draw = (4U << 28U) | (3U << 16U);
    const std::array<uint32_t, 4> words{{
        packet(1, 1, 0, 0), nosso::Maxwell3DEngine::ClassMaxwellB,
        packet(1, 1, 0, 0x1214 / 4), draw
    }};
    if (!maxwellGpuRuntime.writePushbuffer(pushbufferAddress, words.data(), words.size())) {
        return env->NewStringUTF("MAXWELL_FIFO_ERRO: falha ao escrever pushbuffer.");
    }
    const auto result = maxwellGpuRuntime.submit(pushbufferAddress, words.size());
    std::ostringstream out;
    if (!result.success || result.drawCount != 1) {
        out << "MAXWELL_FIFO_ERRO: "
            << (result.error ? result.error : "comando de desenho nao chegou ao motor");
    } else {
        out << "MAXWELL_FIFO_OK: " << result.packets << " pacotes, "
            << result.methods << " metodos, " << result.drawCount
            << " draw encaminhado ao Maxwell 3D (teste sintetico).";
    }
    const std::string message = out.str();
    return env->NewStringUTF(message.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_ruanjonesjr_nossoemulador_MainActivity_nativeRender(JNIEnv* env, jclass) {
    const std::string message = drawFrame();
    if (message.rfind("FRAME_OK:", 0) != 0) {
        // O backend de diagnóstico não tenta reutilizar uma swapchain inválida.
        // Encerra os recursos em estado conhecido; a próxima inicialização
        // cria uma surface e uma swapchain novas a partir da Surface Android.
        destroyBackend();
        const std::string failure = "VULKAN_FRAME_ERRO: backend encerrado apos falha de frame.\n" + message;
        return env->NewStringUTF(failure.c_str());
    }
    return env->NewStringUTF(message.c_str());
}


extern "C" JNIEXPORT jstring JNICALL
Java_com_ruanjonesjr_nossoemulador_SettingsActivity_nativeApplyRuntimeSettings(
        JNIEnv* env, jclass, jint memoryMiB, jint cpuBudget) {
    if (memoryMiB < 512 || memoryMiB > 4096 || cpuBudget < 1 || cpuBudget > 8)
        return env->NewStringUTF("ERRO: valores de CPU ou memoria fora do intervalo permitido.");
    const uint64_t memoryBytes = static_cast<uint64_t>(memoryMiB) * 1024ULL * 1024ULL;
    guestMemoryLimitBytes.store(memoryBytes, std::memory_order_release);
    guestInstructionBudget.store(static_cast<uint64_t>(cpuBudget) * 5000ULL,
                                 std::memory_order_release);
    const auto process = guestCore.findProcess(guestCore.mainProcessId());
    if (process && !process->setMemoryLimit(memoryBytes)) {
        std::ostringstream out;
        out << "Preferencias salvas. CPU: " << cpuBudget
            << "/8; memoria: " << memoryMiB
            << " MiB sera aplicada ao proximo carregamento (memoria atual ja reservada).";
        return env->NewStringUTF(out.str().c_str());
    }
    std::ostringstream out;
    out << "Aplicado ao nucleo: CPU " << cpuBudget << "/8 ("
        << cpuBudget * 5000 << " instrucoes por fatia), memoria " << memoryMiB << " MiB.";
    return env->NewStringUTF(out.str().c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_ruanjonesjr_nossoemulador_MainActivity_nativeLoadNso(
        JNIEnv* env, jclass, jbyteArray javaData) {
    if (javaData == nullptr) {
        const std::string message = "ERRO: arquivo NSO vazio.";
        return env->NewStringUTF(message.c_str());
    }
    const jsize length = env->GetArrayLength(javaData);
    if (length <= 0 || static_cast<uint64_t>(length) > 512ULL * 1024ULL * 1024ULL) {
        const std::string message = "ERRO: tamanho de NSO invalido ou acima de 512 MiB.";
        return env->NewStringUTF(message.c_str());
    }

    std::vector<uint8_t> bytes(static_cast<size_t>(length));
    env->GetByteArrayRegion(javaData, 0, length, reinterpret_cast<jbyte*>(bytes.data()));
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        const std::string message = "ERRO: nao foi possivel ler os bytes do arquivo.";
        return env->NewStringUTF(message.c_str());
    }

    auto source = std::make_shared<nosso::fs::MemoryByteSource>(std::move(bytes));
    nosso::fs::NsoImage image;
    if (!image.open(source)) {
        const std::string message = "ERRO: arquivo nao e um NSO valido ou possui segmentos invalidos.";
        return env->NewStringUTF(message.c_str());
    }

    stopGuestExecution();
    guestCore.shutdown();
    if (!guestCore.initialize()) {
        const std::string message = "ERRO: nao foi possivel inicializar o nucleo convidado.";
        return env->NewStringUTF(message.c_str());
    }

    const auto mainProcess = guestCore.findProcess(guestCore.mainProcessId());
    if (!mainProcess) {
        guestCore.shutdown();
        const std::string message = "ERRO: processo principal nao possui espaco de memoria.";
        return env->NewStringUTF(message.c_str());
    }
    if (!mainProcess->setMemoryLimit(guestMemoryLimitBytes.load(std::memory_order_relaxed))) {
        guestCore.shutdown();
        const std::string message = "ERRO: limite de memoria configurado invalido para o processo convidado.";
        return env->NewStringUTF(message.c_str());
    }
    const auto loaded = nosso::fs::NsoLoader::load(
            *mainProcess, image, 0x10000000ULL, 0x70000000ULL, 0x00100000ULL);
    if (!loaded.success || !guestCore.start(loaded.entryPoint, loaded.stackPointer)) {
        guestCore.shutdown();
        const std::string message =
                "ERRO: NSO valido, mas nao foi possivel mapear seus segmentos na memoria convidada.";
        return env->NewStringUTF(message.c_str());
    }

    if (!startGuestExecution()) {
        guestCore.shutdown();
        const std::string message = "ERRO: nao foi possivel iniciar a thread de execucao da CPU.";
        return env->NewStringUTF(message.c_str());
    }

    std::ostringstream out;
    out << "NSO_CARREGADO (nao significa jogo executavel)\n";
    out << "Entrada: 0x" << std::hex << loaded.entryPoint << "\n";
    out << "Base: 0x" << loaded.imageBase << "\n";
    out << "Imagem + BSS: 0x" << loaded.imageSize << "\n";
    out << "Stack: 0x" << loaded.stackPointer << "\n";
    out << "Thread nativa da CPU iniciada; NSO ainda depende de relocations, imports e servicos do sistema.";
    const std::string message = out.str();
    return env->NewStringUTF(message.c_str());
}


extern "C" JNIEXPORT jstring JNICALL
Java_com_ruanjonesjr_nossoemulador_MainActivity_nativeInspectNspFd(
        JNIEnv* env, jclass, jint fileDescriptor, jlong fileSize) {
    auto respond = [env](const std::string& message) { return env->NewStringUTF(message.c_str()); };
    if (fileDescriptor < 0 || fileSize < 16)
        return respond("ERRO: descritor ou tamanho NSP inválido.");
    auto source = std::make_shared<nosso::fs::FileDescriptorByteSource>(
            fileDescriptor, static_cast<uint64_t>(fileSize));
    nosso::fs::Pfs0Archive package;
    if (!package.open(source))
        return respond("ERRO: pacote não possui estrutura PFS0 válida ou contém entradas fora dos limites.");
    size_t ncaCount = 0, ticketCount = 0, certCount = 0, otherCount = 0;
    uint64_t totalNcaBytes = 0;
    std::ostringstream out;
    out << "PACOTE NSP/PFS0 VALIDADO\n";
    out << "Entradas: " << package.entries().size() << "\n";
    for (const auto& entry : package.entries()) {
        std::string name = entry.name;
        std::transform(name.begin(), name.end(), name.begin(),
                [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        if (name.size() >= 4 && name.compare(name.size() - 4, 4, ".nca") == 0) {
            ++ncaCount;
            totalNcaBytes += entry.size;
        } else if (name.size() >= 4 && name.compare(name.size() - 4, 4, ".tik") == 0) {
            ++ticketCount;
        } else if (name.size() >= 5 && name.compare(name.size() - 5, 5, ".cert") == 0) {
            ++certCount;
        } else {
            ++otherCount;
        }
        if (package.entries().size() <= 64)
            out << "- " << entry.name << " (" << entry.size << " bytes)\n";
    }
    out << "NCA: " << ncaCount << " | tickets: " << ticketCount
        << " | certificados: " << certCount << " | outros: " << otherCount << "\n";
    out << "Tamanho total de NCA: " << totalNcaBytes << " bytes\n";
    out << "Inventário estrutural apenas: sem descriptografia, instalação ou execução de jogo.";
    return respond(out.str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_ruanjonesjr_nossoemulador_MainActivity_nativeInspectXciFd(
        JNIEnv* env, jclass, jint fileDescriptor, jlong fileSize) {
    auto respond = [env](const std::string& message) { return env->NewStringUTF(message.c_str()); };
    if (fileDescriptor < 0 || fileSize < 0)
        return respond("ERRO: descritor ou tamanho XCI inválido.");
    auto source = std::make_shared<nosso::fs::FileDescriptorByteSource>(
            fileDescriptor, static_cast<uint64_t>(fileSize));
    nosso::fs::XciImage image;
    if (!image.open(source))
        return respond("ERRO: cabeçalho HEAD, partição raiz HFS0 ou partição secure inválida.");
    size_t ncaCount = 0, otherCount = 0;
    uint64_t totalNcaBytes = 0;
    std::ostringstream out;
    out << "XCI / HFS0 VALIDADO\n";
    out << "Partições raiz: " << image.partitions().size() << "\n";
    for (const auto& partition : image.partitions())
        out << "- partição " << partition.name << " (" << partition.size << " bytes)\n";
    out << "Arquivos na partição secure: " << image.secureEntries().size() << "\n";
    for (const auto& entry : image.secureEntries()) {
        std::string name = entry.name;
        std::transform(name.begin(), name.end(), name.begin(),
                [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        if (name.size() >= 4 && name.compare(name.size() - 4, 4, ".nca") == 0) {
            ++ncaCount;
            totalNcaBytes += entry.size;
        } else {
            ++otherCount;
        }
        if (image.secureEntries().size() <= 64)
            out << "- " << entry.name << " (" << entry.size << " bytes)\n";
    }
    out << "NCA: " << ncaCount << " | outros: " << otherCount << "\n";
    out << "Tamanho total de NCA: " << totalNcaBytes << " bytes\n";
    out << "Inventário estrutural: hashes HFS0 verificados; NCA criptografado não aberto e jogo não executado.";
    return respond(out.str());
}

extern "C" JNIEXPORT void JNICALL
Java_com_ruanjonesjr_nossoemulador_MainActivity_nativeStop(JNIEnv*, jclass) {
    stopGuestExecution();
    guestCore.shutdown();
    destroyBackend();
}
