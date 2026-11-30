# Vulkan Android - etapa inicial

Esta etapa cria um APK ARM64 que consulta o loader Vulkan do proprio Android por JNI.

O teste verifica:
- disponibilidade de VK_KHR_surface;
- disponibilidade de VK_KHR_android_surface;
- criacao de VkInstance;
- enumeracao de dispositivos Vulkan fisicos;
- filas com suporte a graphics.

Este teste ainda nao cria ANativeWindow, VkSurfaceKHR ou VkSwapchainKHR. Esses componentes serao implementados na etapa seguinte, usando uma Surface real da Activity.

Importante: o resultado do vulkaninfo executado no Termux nao substitui este teste dentro do APK. O aplicativo deve carregar o Vulkan do Android e identificar o driver/GPU disponibilizado pelo sistema.
