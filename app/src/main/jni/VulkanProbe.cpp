#include <jni.h>
#include <vulkan/vulkan.h>

#include <sstream>
#include <string>
#include <vector>

static bool hasInstanceExtension(const std::vector<VkExtensionProperties>& extensions,
                                 const char* name) {
    for (const auto& extension : extensions) {
        if (std::string(extension.extensionName) == name) return true;
    }
    return false;
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_ruanjonesjr_nossoemulador_MainActivity_nativeProbe(JNIEnv* env, jclass) {
    std::ostringstream out;
    out << "NOSSO-EMULADOR - Vulkan Android\\n";
    out << "ABI: arm64-v8a\\n\\n";

    uint32_t extensionCount = 0;
    VkResult result = vkEnumerateInstanceExtensionProperties(
        nullptr, &extensionCount, nullptr);

    if (result != VK_SUCCESS || extensionCount == 0) {
        out << "ERRO: loader Vulkan do Android indisponivel.\\n";
        out << "vkEnumerateInstanceExtensionProperties: " << result;
        const std::string message = out.str();
        return env->NewStringUTF(message.c_str());
    }

    std::vector<VkExtensionProperties> extensions(extensionCount);
    result = vkEnumerateInstanceExtensionProperties(
        nullptr, &extensionCount, extensions.data());

    if (result != VK_SUCCESS) {
        out << "ERRO ao listar extensoes Vulkan: " << result;
        const std::string message = out.str();
        return env->NewStringUTF(message.c_str());
    }

    const bool surface = hasInstanceExtension(extensions, VK_KHR_SURFACE_EXTENSION_NAME);
    const bool androidSurface = hasInstanceExtension(
        extensions, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME);

    out << "Loader Vulkan: OK\\n";
    out << "VK_KHR_surface: " << (surface ? "SIM" : "NAO") << "\\n";
    out << "VK_KHR_android_surface: "
        << (androidSurface ? "SIM" : "NAO") << "\\n\\n";

    VkApplicationInfo appInfo{};
    appInfo.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    appInfo.pApplicationName = "NOSSO-EMULADOR";
    appInfo.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
    appInfo.pEngineName = "NOSSO Vulkan Backend";
    appInfo.engineVersion = VK_MAKE_VERSION(0, 1, 0);
    appInfo.apiVersion = VK_API_VERSION_1_0;

    VkInstanceCreateInfo createInfo{};
    createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    createInfo.pApplicationInfo = &appInfo;

    VkInstance instance = VK_NULL_HANDLE;
    result = vkCreateInstance(&createInfo, nullptr, &instance);
    if (result != VK_SUCCESS) {
        out << "ERRO ao criar VkInstance: " << result << "\\n";
        out << "O loader foi encontrado, mas a instancia nao iniciou.";
        const std::string message = out.str();
        return env->NewStringUTF(message.c_str());
    }

    uint32_t deviceCount = 0;
    result = vkEnumeratePhysicalDevices(instance, &deviceCount, nullptr);
    if (result != VK_SUCCESS || deviceCount == 0) {
        out << "Nenhuma GPU Vulkan fisica encontrada. Codigo: " << result;
        vkDestroyInstance(instance, nullptr);
        const std::string message = out.str();
        return env->NewStringUTF(message.c_str());
    }

    std::vector<VkPhysicalDevice> devices(deviceCount);
    result = vkEnumeratePhysicalDevices(instance, &deviceCount, devices.data());
    if (result != VK_SUCCESS) {
        out << "ERRO ao enumerar GPUs: " << result;
        vkDestroyInstance(instance, nullptr);
        const std::string message = out.str();
        return env->NewStringUTF(message.c_str());
    }

    out << "GPUs Vulkan encontradas: " << deviceCount << "\\n";
    for (uint32_t i = 0; i < deviceCount; ++i) {
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(devices[i], &properties);

        out << "\\nGPU " << (i + 1) << ": " << properties.deviceName << "\\n";
        out << "Vendor ID: 0x" << std::hex << properties.vendorID << std::dec << "\\n";
        out << "Device ID: 0x" << std::hex << properties.deviceID << std::dec << "\\n";
        out << "API: "
            << VK_VERSION_MAJOR(properties.apiVersion) << "."
            << VK_VERSION_MINOR(properties.apiVersion) << "."
            << VK_VERSION_PATCH(properties.apiVersion) << "\\n";

        uint32_t queueCount = 0;
        vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &queueCount, nullptr);
        std::vector<VkQueueFamilyProperties> queues(queueCount);
        vkGetPhysicalDeviceQueueFamilyProperties(devices[i], &queueCount, queues.data());

        bool graphicsQueue = false;
        for (const auto& queue : queues) {
            if (queue.queueCount > 0 &&
                (queue.queueFlags & VK_QUEUE_GRAPHICS_BIT) != 0) {
                graphicsQueue = true;
                break;
            }
        }
        out << "Fila grafica: " << (graphicsQueue ? "SIM" : "NAO") << "\\n";
    }

    vkDestroyInstance(instance, nullptr);
    out << "\\nProbe concluido. Proxima etapa: Surface Android + Swapchain.";
    const std::string message = out.str();
    return env->NewStringUTF(message.c_str());
}
