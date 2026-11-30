#define VK_USE_PLATFORM_ANDROID_KHR
#include <jni.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <vulkan/vulkan.h>

#include <algorithm>
#include <sstream>
#include <string>
#include <vector>

namespace {
VkInstance gInstance = VK_NULL_HANDLE;
VkAndroidSurfaceKHR gSurface = VK_NULL_HANDLE;
VkPhysicalDevice gPhysicalDevice = VK_NULL_HANDLE;
VkDevice gDevice = VK_NULL_HANDLE;
VkQueue gPresentQueue = VK_NULL_HANDLE;
VkSwapchainKHR gSwapchain = VK_NULL_HANDLE;
ANativeWindow* gWindow = nullptr;
uint32_t gQueueFamily = UINT32_MAX;
uint32_t gSwapchainImageCount = 0;
std::string gGpuName;

void destroyVulkan() {
    if (gDevice != VK_NULL_HANDLE) {
        vkDeviceWaitIdle(gDevice);
        if (gSwapchain != VK_NULL_HANDLE) vkDestroySwapchainKHR(gDevice, gSwapchain, nullptr);
        vkDestroyDevice(gDevice, nullptr);
    }
    if (gInstance != VK_NULL_HANDLE && gSurface != VK_NULL_HANDLE)
        vkDestroySurfaceKHR(gInstance, gSurface, nullptr);
    if (gInstance != VK_NULL_HANDLE) vkDestroyInstance(gInstance, nullptr);
    if (gWindow != nullptr) ANativeWindow_release(gWindow);

    gSwapchain = VK_NULL_HANDLE;
    gDevice = VK_NULL_HANDLE;
    gPresentQueue = VK_NULL_HANDLE;
    gPhysicalDevice = VK_NULL_HANDLE;
    gSurface = VK_NULL_HANDLE;
    gInstance = VK_NULL_HANDLE;
    gWindow = nullptr;
    gQueueFamily = UINT32_MAX;
    gSwapchainImageCount = 0;
    gGpuName.clear();
}

bool hasInstanceExtension(const std::vector<VkExtensionProperties>& list, const char* name) {
    for (const auto& item : list)
        if (std::string(item.extensionName) == name) return true;
    return false;
}

std::string vkError(const char* operation, VkResult result) {
    std::ostringstream out;
    out << operation << " falhou. VkResult=" << static_cast<int>(result);
    return out.str();
}
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_ruanjonesjr_nossoemulador_MainActivity_nativeStart(
        JNIEnv* env, jclass, jobject javaSurface) {
    destroyVulkan();

    gWindow = ANativeWindow_fromSurface(env, javaSurface);
    if (!gWindow) {
        const std::string error = "ERRO: ANativeWindow_fromSurface retornou nulo.";
        return env->NewStringUTF(error.c_str());
    }

    uint32_t extensionCount = 0;
    VkResult result = vkEnumerateInstanceExtensionProperties(nullptr, &extensionCount, nullptr);
    if (result != VK_SUCCESS || extensionCount == 0) {
        const std::string error = vkError("Enumeracao de extensoes Vulkan", result);
        destroyVulkan();
        return env->NewStringUTF(error.c_str());
    }

    std::vector<VkExtensionProperties> instanceExtensions(extensionCount);
    result = vkEnumerateInstanceExtensionProperties(
            nullptr, &extensionCount, instanceExtensions.data());
    if (result != VK_SUCCESS ||
        !hasInstanceExtension(instanceExtensions, VK_KHR_SURFACE_EXTENSION_NAME) ||
        !hasInstanceExtension(instanceExtensions, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME)) {
        const std::string error = "ERRO: VK_KHR_surface ou VK_KHR_android_surface indisponivel.";
        destroyVulkan();
        return env->NewStringUTF(error.c_str());
    }

    const char* enabledInstanceExtensions[] = {
        VK_KHR_SURFACE_EXTENSION_NAME,
        VK_KHR_ANDROID_SURFACE_EXTENSION_NAME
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
    instanceInfo.ppEnabledExtensionNames = enabledInstanceExtensions;

    result = vkCreateInstance(&instanceInfo, nullptr, &gInstance);
    if (result != VK_SUCCESS) {
        const std::string error = vkError("vkCreateInstance", result);
        destroyVulkan();
        return env->NewStringUTF(error.c_str());
    }

    VkAndroidSurfaceCreateInfoKHR surfaceInfo{
        VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR};
    surfaceInfo.window = gWindow;
    result = vkCreateAndroidSurfaceKHR(gInstance, &surfaceInfo, nullptr, &gSurface);
    if (result != VK_SUCCESS) {
        const std::string error = vkError("vkCreateAndroidSurfaceKHR", result);
        destroyVulkan();
        return env->NewStringUTF(error.c_str());
    }

    uint32_t deviceCount = 0;
    result = vkEnumeratePhysicalDevices(gInstance, &deviceCount, nullptr);
    if (result != VK_SUCCESS || deviceCount == 0) {
        const std::string error = "ERRO: nenhuma GPU Vulkan fisica foi encontrada.";
        destroyVulkan();
        return env->NewStringUTF(error.c_str());
    }

    std::vector<VkPhysicalDevice> physicalDevices(deviceCount);
    result = vkEnumeratePhysicalDevices(gInstance, &deviceCount, physicalDevices.data());
    if (result != VK_SUCCESS) {
        const std::string error = vkError("vkEnumeratePhysicalDevices", result);
        destroyVulkan();
        return env->NewStringUTF(error.c_str());
    }

    const char* swapchainExtension = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    bool selected = false;
    for (VkPhysicalDevice candidate : physicalDevices) {
        uint32_t familyCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &familyCount, nullptr);
        std::vector<VkQueueFamilyProperties> families(familyCount);
        vkGetPhysicalDeviceQueueFamilyProperties(candidate, &familyCount, families.data());

        for (uint32_t i = 0; i < familyCount; ++i) {
            VkBool32 canPresent = VK_FALSE;
            vkGetPhysicalDeviceSurfaceSupportKHR(candidate, i, gSurface, &canPresent);
            if (families[i].queueCount > 0 &&
                (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT) &&
                canPresent == VK_TRUE) {
                gPhysicalDevice = candidate;
                gQueueFamily = i;
                selected = true;
                break;
            }
        }
        if (selected) break;
    }

    if (!selected) {
        const std::string error =
            "ERRO: nenhuma fila Vulkan suporta graphics e apresentacao nesta Surface.";
        destroyVulkan();
        return env->NewStringUTF(error.c_str());
    }

    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(gPhysicalDevice, &properties);
    gGpuName = properties.deviceName;

    uint32_t deviceExtensionCount = 0;
    vkEnumerateDeviceExtensionProperties(gPhysicalDevice, nullptr, &deviceExtensionCount, nullptr);
    std::vector<VkExtensionProperties> deviceExtensions(deviceExtensionCount);
    vkEnumerateDeviceExtensionProperties(
            gPhysicalDevice, nullptr, &deviceExtensionCount, deviceExtensions.data());
    if (!hasInstanceExtension(deviceExtensions, swapchainExtension)) {
        const std::string error = "ERRO: GPU nao anuncia VK_KHR_swapchain.";
        destroyVulkan();
        return env->NewStringUTF(error.c_str());
    }

    const float priority = 1.0f;
    VkDeviceQueueCreateInfo queueInfo{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    queueInfo.queueFamilyIndex = gQueueFamily;
    queueInfo.queueCount = 1;
    queueInfo.pQueuePriorities = &priority;

    VkDeviceCreateInfo deviceInfo{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
    deviceInfo.queueCreateInfoCount = 1;
    deviceInfo.pQueueCreateInfos = &queueInfo;
    deviceInfo.enabledExtensionCount = 1;
    deviceInfo.ppEnabledExtensionNames = &swapchainExtension;

    result = vkCreateDevice(gPhysicalDevice, &deviceInfo, nullptr, &gDevice);
    if (result != VK_SUCCESS) {
        const std::string error = vkError("vkCreateDevice", result);
        destroyVulkan();
        return env->NewStringUTF(error.c_str());
    }
    vkGetDeviceQueue(gDevice, gQueueFamily, 0, &gPresentQueue);

    VkSurfaceCapabilitiesKHR capabilities{};
    result = vkGetPhysicalDeviceSurfaceCapabilitiesKHR(
            gPhysicalDevice, gSurface, &capabilities);
    if (result != VK_SUCCESS) {
        const std::string error = vkError("vkGetPhysicalDeviceSurfaceCapabilitiesKHR", result);
        destroyVulkan();
        return env->NewStringUTF(error.c_str());
    }

    uint32_t formatCount = 0;
    vkGetPhysicalDeviceSurfaceFormatsKHR(gPhysicalDevice, gSurface, &formatCount, nullptr);
    if (formatCount == 0) {
        const std::string error = "ERRO: Surface nao oferece formatos Vulkan.";
        destroyVulkan();
        return env->NewStringUTF(error.c_str());
    }
    std::vector<VkSurfaceFormatKHR> formats(formatCount);
    vkGetPhysicalDeviceSurfaceFormatsKHR(
            gPhysicalDevice, gSurface, &formatCount, formats.data());

    uint32_t modeCount = 0;
    vkGetPhysicalDeviceSurfacePresentModesKHR(gPhysicalDevice, gSurface, &modeCount, nullptr);
    if (modeCount == 0) {
        const std::string error = "ERRO: Surface nao oferece modos de apresentacao.";
        destroyVulkan();
        return env->NewStringUTF(error.c_str());
    }
    std::vector<VkPresentModeKHR> modes(modeCount);
    vkGetPhysicalDeviceSurfacePresentModesKHR(
            gPhysicalDevice, gSurface, &modeCount, modes.data());

    VkSurfaceFormatKHR chosenFormat = formats[0];
    for (const auto& format : formats) {
        if (format.format == VK_FORMAT_R8G8B8A8_UNORM ||
            format.format == VK_FORMAT_B8G8R8A8_UNORM) {
            chosenFormat = format;
            break;
        }
    }

    VkExtent2D extent = capabilities.currentExtent;
    if (extent.width == UINT32_MAX) {
        const int32_t width = ANativeWindow_getWidth(gWindow);
        const int32_t height = ANativeWindow_getHeight(gWindow);
        extent.width = std::clamp(static_cast<uint32_t>(std::max(width, 1)),
                capabilities.minImageExtent.width, capabilities.maxImageExtent.width);
        extent.height = std::clamp(static_cast<uint32_t>(std::max(height, 1)),
                capabilities.minImageExtent.height, capabilities.maxImageExtent.height);
    }

    uint32_t imageCount = capabilities.minImageCount + 1;
    if (capabilities.maxImageCount > 0 && imageCount > capabilities.maxImageCount)
        imageCount = capabilities.maxImageCount;

    VkPresentModeKHR presentMode = VK_PRESENT_MODE_FIFO_KHR;
    for (VkPresentModeKHR mode : modes) {
        if (mode == VK_PRESENT_MODE_MAILBOX_KHR) {
            presentMode = mode;
            break;
        }
    }

    VkCompositeAlphaFlagBitsKHR compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    const VkCompositeAlphaFlagBitsKHR alphaOptions[] = {
        VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
        VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
        VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
        VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR
    };
    bool alphaFound = false;
    for (VkCompositeAlphaFlagBitsKHR option : alphaOptions) {
        if (capabilities.supportedCompositeAlpha & option) {
            compositeAlpha = option;
            alphaFound = true;
            break;
        }
    }
    if (!alphaFound) {
        const std::string error = "ERRO: Surface sem modo de alpha compativel.";
        destroyVulkan();
        return env->NewStringUTF(error.c_str());
    }

    VkImageUsageFlags usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if ((capabilities.supportedUsageFlags & usage) == 0) {
        const std::string error = "ERRO: Surface nao suporta imagens COLOR_ATTACHMENT.";
        destroyVulkan();
        return env->NewStringUTF(error.c_str());
    }

    VkSwapchainCreateInfoKHR swapchainInfo{VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR};
    swapchainInfo.surface = gSurface;
    swapchainInfo.minImageCount = imageCount;
    swapchainInfo.imageFormat = chosenFormat.format;
    swapchainInfo.imageColorSpace = chosenFormat.colorSpace;
    swapchainInfo.imageExtent = extent;
    swapchainInfo.imageArrayLayers = 1;
    swapchainInfo.imageUsage = usage;
    swapchainInfo.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    swapchainInfo.preTransform = capabilities.currentTransform;
    swapchainInfo.compositeAlpha = compositeAlpha;
    swapchainInfo.presentMode = presentMode;
    swapchainInfo.clipped = VK_TRUE;

    result = vkCreateSwapchainKHR(gDevice, &swapchainInfo, nullptr, &gSwapchain);
    if (result != VK_SUCCESS) {
        const std::string error = vkError("vkCreateSwapchainKHR", result);
        destroyVulkan();
        return env->NewStringUTF(error.c_str());
    }

    vkGetSwapchainImagesKHR(gDevice, gSwapchain, &gSwapchainImageCount, nullptr);

    std::ostringstream out;
    out << "VULKAN_SURFACE_OK\\n";
    out << "Surface Android criada.\\n";
    out << "GPU: " << gGpuName << "\\n";
    out << "Fila graphics/present: " << gQueueFamily << "\\n";
    out << "Swapchain criado: " << gSwapchainImageCount << " imagens\\n";
    out << "Resolucao: " << extent.width << "x" << extent.height << "\\n";
    out << "Modo de apresentacao: "
        << (presentMode == VK_PRESENT_MODE_MAILBOX_KHR ? "MAILBOX" : "FIFO");
    const std::string message = out.str();
    return env->NewStringUTF(message.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_ruanjonesjr_nossoemulador_MainActivity_nativeRender(JNIEnv* env, jclass) {
    std::ostringstream out;
    if (gDevice == VK_NULL_HANDLE || gSwapchain == VK_NULL_HANDLE) {
        out << "Vulkan ainda nao inicializado.";
    } else {
        out << "Backend Vulkan Android ativo.\\n";
        out << "GPU: " << gGpuName << "\\n";
        out << "Swapchain: " << gSwapchainImageCount << " imagens.\\n";
        out << "Surface e fila de apresentacao inicializadas.";
    }
    const std::string message = out.str();
    return env->NewStringUTF(message.c_str());
}

extern "C" JNIEXPORT void JNICALL
Java_com_ruanjonesjr_nossoemulador_MainActivity_nativeStop(JNIEnv*, jclass) {
    destroyVulkan();
}
