# NOSSO-EMULADOR

Projeto independente de emulação para Android, com implementação própria em C++ e Java. O código não utiliza outro emulador como base.

## O que existe no repositório

- Aplicativo Android com SurfaceView e integração JNI; a CPU convidada executa fatias em uma thread nativa gerenciada, interrompida e aguardada no encerramento.
- Backend Vulkan Android que cria uma Surface, seleciona uma fila gráfica/apresentação, cria swapchain e apresenta um frame de limpeza.
- Memória convidada paginada com permissões de leitura, escrita e execução, validação de intervalos e verificação de entry point/stack antes de iniciar threads.
- Interpretador AArch64 parcial: branches condicionais e por registrador, CBZ/CBNZ, TBZ/TBNZ, ADR/ADRP, MOVN/MOVZ/MOVK, ADD/SUB, operações lógicas, bitfield (SBFM/BFM/UBFM e aliases LSL/LSR/ASR), MADD/MSUB, UDIV/SDIV, LDR literal, acessos unsigned/unscaled/register-offset e LDP/STP.
- Estruturas iniciais HLE: objetos-base, tabela de handles, dispatcher SVC, sessões IPC internas e objetos de processo com espaços de memória/handles próprios. A CPU executa cada thread usando a memória do processo proprietário, e o loader NSO mapeia segmentos e stack no processo-alvo. É uma separação básica de endereços, ainda sem os mecanismos completos de memória compartilhada e ABI Horizon.
- SVCs iniciais: GetCurrentProcessorNumber, GetSystemTick, SleepThread(0) e ExitThread; não representam a ABI completa do Horizon.\n- Leitores PFS0 e HFS0 com validação de limites, decoder LZ4 raw-block, parser de segmentos NSO e carregador NSO com mapeamento de páginas. O HFS0 permite inspecionar partições/entradas de contêineres, mas ainda não identifica sozinho um XCI completo nem descriptografa NCA.
- Seletor de arquivos Android para carregar um NSO descompactado.

## Limitações importantes

Este repositório **ainda não é um emulador funcional de Nintendo Switch e não executa jogos**.

O backend Vulkan atual apenas apresenta um frame de cor sólida. Não há tradução de comandos gráficos do console para Vulkan, shaders, GPU virtual, gestão de memória gráfica ou sincronização gráfica do convidado.

O carregador NSO aceita um executável NSO descompactado. Ele não descriptografa NCA, não resolve relocations/imports, não carrega o sistema operacional do console e não prepara os serviços necessários para iniciar um jogo. Arquivos NSP/XCI comerciais não podem ser executados por esta implementação.

O interpretador AArch64 cobre apenas um subconjunto de instruções. O kernel/HLE ainda não implementa os serviços reais do sistema. Áudio, controles de jogo, scheduler completo, sistema de arquivos montado e interface de biblioteca de jogos também não estão prontos.

## Próximas etapas técnicas

1. Expandir a ISA AArch64, exceções, contexto, atomics e operações SIMD/FP.
2. Completar a leitura de contêineres XCI/NSP, metadados NCA e loader com relocations/imports; a leitura HFS0/PFS0 atual é apenas a camada de diretório e não remove criptografia.
3. Completar scheduler, sincronização, memória compartilhada, permissões/regiões do sistema e serviços HLE.
4. Implementar sistema de arquivos do console e gerenciamento de chaves/conteúdo por fluxos legais e documentados.
5. Implementar GPU virtual e tradução de comandos gráficos para Vulkan Android.
6. Implementar áudio, controles, interface de jogos e gerenciamento do ciclo de vida.
7. Criar testes automatizados e, após completar a integração solicitada, compilar e validar em hardware Android real.

## Compilação

A compilação foi deixada manual durante a fase de implementação. Nenhum APK é declarado funcional ou testado até passar pela compilação e validação no dispositivo.
