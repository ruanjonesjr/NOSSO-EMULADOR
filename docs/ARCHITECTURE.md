# Arquitetura do NOSSO-EMULADOR

O projeto está sendo implementado do zero, sem código-fonte de outros emuladores.

## Android host
A Activity apresenta a Surface Android e fornece seleção de arquivos por Storage Access Framework. As chamadas JNI são serializadas por um executor dedicado para evitar concorrência entre inicialização, renderização, carregamento e encerramento.

## Core e memória
O core controla os estados Stopped, Ready, Running e Faulted. A memória convidada usa páginas de 4 KiB e permissões Read, Write e Execute. O carregador NSO mapeia cada segmento com permissões finais separadas, limpa BSS e reserva uma stack.

## CPU
O interpretador AArch64 atual implementa um subconjunto de instruções inteiras e acessos de memória. Não é uma implementação completa da arquitetura: faltam instruções SIMD/FP, atomics, exceções completas, system registers, operações privilegiadas e grande parte da ISA usada por aplicações reais.

## Kernel/HLE
Há classes-base de objetos, tabela de handles e dispatcher de SVC. Os serviços do kernel do console, scheduler, threads, sincronização, IPC e objetos reais ainda precisam ser implementados.

## Sistema de arquivos e executáveis
Há ByteSource, fonte em memória, leitor PFS0, decoder LZ4 raw-block, parser NSO e carregador NSO para segmentos alinhados por página. O loader não faz relocations/imports, não descriptografa NCA e não inicia o sistema operacional convidado. NRO, HFS0, NCA, XCI e NSP completos ainda não são suportados.

## GPU
O backend Vulkan Android cria VkInstance, VkSurfaceKHR, seleciona dispositivo/fila, cria swapchain, render pass, framebuffers, command buffers e apresenta uma imagem limpa. Isso comprova somente a estrutura de apresentação Vulkan no código; não há ainda GPU virtual, tradução de comandos do console, pipeline 3D, shaders, texturas, buffers ou gestão de memória gráfica.

## Áudio, controles e interface de jogos
Ainda não implementados.

## Critério para declarar pronto
O projeto só poderá ser considerado emulador funcional quando carregar o sistema convidado, executar código real com cobertura suficiente de CPU/HLE, traduzir comandos GPU, emitir áudio, aceitar controles e iniciar jogos de forma repetível em hardware Android. A compilação e os testes de dispositivo foram adiados a pedido do usuário, portanto o código ainda não está validado.
