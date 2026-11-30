# Vulkan Android - Surface e Swapchain

O aplicativo usa uma SurfaceView Java e entrega a Surface ao backend C++ por JNI.

## Implementado
- Carregamento do Vulkan do Android pelo link do sistema `libvulkan`.
- Consulta das extensoes `VK_KHR_surface` e `VK_KHR_android_surface`.
- Conversao de `android.view.Surface` para `ANativeWindow`.
- Criacao de `VkInstance` e `VkSurfaceKHR`.
- Selecao de uma GPU com fila que suporte graphics e apresentacao na Surface.
- Criacao do dispositivo logico com `VK_KHR_swapchain`.
- Consulta dos formatos, modos de apresentacao e capacidades da Surface.
- Criacao do `VkSwapchainKHR`.
- Liberacao dos recursos Vulkan no encerramento da Surface.

## Ainda falta
- Criar image views e render pass.
- Criar framebuffers e pipeline grafico.
- Criar command buffers e sincronizacao por frame.
- Adquirir imagens, submeter comandos e chamar `vkQueuePresentKHR`.
- Recriar o swapchain em mudancas de orientacao/tamanho e perda da Surface.
- Validar a compilacao e executar no dispositivo Android real.

## Validacao
O resultado de `vulkaninfo` no Termux nao confirma o driver usado pelo APK. A validacao deve acontecer dentro do aplicativo, que consulta o loader Vulkan do Android e informa a GPU selecionada.

A criacao do swapchain e um marco de inicializacao; ainda nao significa que o backend ja desenha ou apresenta frames.
