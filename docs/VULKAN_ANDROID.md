# Vulkan Android - backend de apresentacao inicial

## O que esta no codigo
- Activity Android com `SurfaceView`.
- Passagem de `android.view.Surface` para C++ via JNI.
- Conversao para `ANativeWindow`.
- Carregamento do Vulkan fornecido pelo Android.
- Habilitacao de `VK_KHR_surface` e `VK_KHR_android_surface`.
- Criacao de `VkInstance` e `VkSurfaceKHR`.
- Selecao de GPU e fila que suportam graphics + present.
- Criacao do dispositivo logico com `VK_KHR_swapchain`.
- Consulta de formatos, capacidades e modos de apresentacao.
- Criacao de `VkSwapchainKHR`.
- Image views, render pass, framebuffers e command buffers.
- Semaphores e fence para sincronizacao de um frame.
- Limpeza dos recursos nativos ao encerrar a Surface.
- Primeiro comando de desenho: limpar a imagem com uma cor e apresentar pelo `vkQueuePresentKHR`.

## Limites atuais
Isto e um teste real de inicializacao e apresentacao Vulkan, nao um emulador Switch nem um renderer completo. Ainda nao ha shaders, pipeline 3D, texturas, buffers, cache de pipeline, gerenciamento de memoria GPU, multiplos frames em voo ou recriacao automatica do swapchain em rotacao/perda da Surface.

O caminho de apresentacao atual e intencionalmente simples para validar o ciclo acquire -> submit -> present antes de adicionar complexidade. Nao deve ser usado como referencia de desempenho.

## Build automatizado
O workflow `.github/workflows/android-apk.yml` compila o APK ARM64 em GitHub Actions e publica o APK como artifact quando a execucao do workflow termina com sucesso.

## Validacao no aparelho
A compilacao em CI verifica a construcao do APK, mas nao prova que o driver Vulkan do aparelho aceita a Surface. A validacao final exige instalar e abrir o APK num dispositivo Android com Vulkan, verificar a GPU reportada e confirmar que o resultado mostra `FRAME_OK`.
