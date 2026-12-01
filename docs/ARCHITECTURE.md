# Arquitetura do NOSSO-EMULADOR

O projeto está sendo implementado do zero, sem código-fonte de outros emuladores.

## Android host
A Activity apresenta a Surface Android e fornece seleção de arquivos por Storage Access Framework. Após carregar um NSO, uma thread nativa executa fatias da CPU e é encerrada/joinada antes do core ser destruído. As chamadas JNI são serializadas por um executor dedicado para evitar concorrência entre inicialização, renderização, carregamento e encerramento.

## Core e memória
O core controla os estados Stopped, Ready, Running e Faulted. A memória convidada usa páginas de 4 KiB e permissões Read, Write e Execute. O início de cada thread valida que o entry point é executável e que o endereço imediatamente abaixo do topo da stack é gravável. O carregador NSO mapeia cada segmento com permissões finais separadas, limpa BSS e reserva uma stack.

## CPU
O interpretador AArch64 atual implementa um subconjunto de instruções inteiras: branches, comparações/testes de zero e bit, ADR/ADRP, MOVZ/MOVK, aritmética imediata, shifted e extended, ADC/SBC com carry, operações lógicas, bitfield e aliases de deslocamento, multiplicação/acumulação, divisão, operações de bit, loads literais, acessos escalares unsigned/unscaled/register-offset e pares. As condições AL/NV são tratadas como verdadeiras. Há um harness CMake/CTest para memória e algumas instruções. Não é uma implementação completa: faltam SIMD/FP, atomics/exclusives, exceções completas, system registers, operações privilegiadas, instruções de barreira e grande parte da ISA usada por aplicações reais. Os testes adicionados ainda não foram executados.

## Kernel/HLE
Há classes-base de objetos, tabela de handles com consulta tipada, dispatcher de SVC e contexto de registradores preservado nas chamadas HLE. `KernelEvent` fornece sinalização manual/automática e `KernelMutex` controla propriedade por ID de thread convidada. `KernelSession` fornece um canal bidirecional em pares de endpoints, com filas limitadas a 64 mensagens, payloads de até 1 MiB, fechamento por lado e transferência de referências a objetos; o transporte é interno e ainda não implementa cabeçalhos, comandos ou ABI IPC do Horizon. `KernelProcess` mantém um espaço de endereços paginado e uma tabela de handles por processo. SVCs embutidas iniciais: GetCurrentProcessorNumber (retorna núcleo 0), GetSystemTick (contador em frequência de 19,2 MHz), SleepThread(0) como yield cooperativo e ExitThread. SleepThread com duração, sincronização, handles Horizon e demais SVCs ainda não estão implementados. O `EmulatorCore` cria um processo principal, permite criar/localizar processos secundários e associa cada thread a um ID de processo; o encerramento de processo termina as threads associadas e limpa seus recursos. Cada `KernelProcess` possui seu próprio `GuestMemory`; `runSlice` resolve o processo proprietário da thread e executa a CPU sob o bloqueio de acesso à memória desse processo. O carregador NSO recebe explicitamente o processo-alvo e mapeia segmentos, BSS e stack nesse espaço, com rollback dos mapeamentos em caso de falha. A memória global anterior foi removida do core. Isso estabelece separação básica dos espaços de endereço, mas ainda não equivale ao modelo de memória Horizon: faltam compartilhamento/mapeamento entre processos, IPC de memória, permissões e regiões reais do sistema, além de validação de endereços de entrada/stack e de ABI. Os IDs e o ciclo de vida são internos e não implementam a ABI de processos do Horizon. `ThreadScheduler` mantém estados Created/Ready/Running/Waiting/Terminated, escolhe menor valor numérico de prioridade e alterna threads em fatias cooperativas. O core salva/restaura PC, SP, X0-X30 e NZCV ao alternar contextos e expõe operações para criar, ceder, aguardar, despertar e terminar threads. Isso ainda não equivale ao scheduler Horizon: faltam temporizadores, timeouts, preempção por timer, prioridades/afinidades reais, espera múltipla, sincronização com filas de espera, TLS, protocolo IPC do Horizon, mecanismos completos de memória compartilhada e a ABI completa das SVCs. Os IDs e semânticas implementados são internos e provisórios.

## Sistema de arquivos e executáveis
Há ByteSource, fonte em memória, leitor PFS0, decoder LZ4 raw-block, parser NSO e carregador NSO para segmentos alinhados por página. O loader não faz relocations/imports, não descriptografa NCA e não inicia o sistema operacional convidado. NRO, HFS0, NCA, XCI e NSP completos ainda não são suportados.

## GPU
O backend Vulkan Android cria VkInstance, VkSurfaceKHR, seleciona dispositivo/fila, cria swapchain, render pass, framebuffers, command buffers e apresenta uma imagem limpa. Isso comprova somente a estrutura de apresentação Vulkan no código; não há ainda GPU virtual, tradução de comandos do console, pipeline 3D, shaders, texturas, buffers ou gestão de memória gráfica.

## Áudio, controles e interface de jogos
Ainda não implementados.

## Critério para declarar pronto
O projeto só poderá ser considerado emulador funcional quando carregar o sistema convidado, executar código real com cobertura suficiente de CPU/HLE, traduzir comandos GPU, emitir áudio, aceitar controles e iniciar jogos de forma repetível em hardware Android. A compilação e os testes de dispositivo foram adiados a pedido do usuário, portanto o código ainda não está validado.
