# Arquitetura do NOSSO-EMULADOR

O projeto está sendo implementado do zero. Nenhum código-fonte de outro emulador é usado como base.

## Camadas

- **Android host:** Activity, ciclo de vida, seleção de arquivos, Surface e entrada.
- **Core:** memória virtual convidada, estado de CPU, execução em fatias e coordenação.
- **CPU:** interpretador AArch64 próprio. A cobertura de instruções será ampliada por famílias e validada com testes.
- **Kernel/HLE:** tabela de handles, objetos do kernel e despacho de SVC. Serviços individuais ainda precisam ser implementados.
- **GPU:** backend Vulkan Android com Surface, swapchain e apresentação. Ainda não existe tradução de comandos gráficos do console nem pipeline 3D.
- **Sistema de arquivos:** fonte de bytes aleatória, fonte em memória e leitor PFS0 somente leitura implementados. Integração com SAF/arquivos Android, HFS0, NCA, NSO e montagem do sistema convidado ainda faltam. O leitor PFS0 não descriptografa conteúdo.
- **Áudio e controles:** APIs de host e tradução dos dispositivos convidados ainda por implementar.

## Estado real

A implementação atual é uma fundação de software, não um emulador funcional de jogos. O interpretador ainda cobre somente um subconjunto pequeno de instruções AArch64. Não há loader de executáveis do console, scheduler completo, serviços do sistema, tradução da GPU, áudio ou execução de jogos.

## Próximos marcos

1. Completar e testar o modelo de memória e ampliar o interpretador AArch64 para a ISA necessária.\n2. Implementar leitores de contêineres e executáveis suportados, com validação rigorosa de limites.
2. Implementar exceções, contexto de CPU, scheduler e sincronização.
3. Criar loader de executáveis e sistema de arquivos convidado.
4. Implementar objetos do kernel e serviços HLE necessários.
5. Criar a tradução gráfica para Vulkan Android.
6. Integrar áudio, controles, interface e gerenciamento de jogos.
7. Somente depois da integração planejada, iniciar a campanha de compilação e validação no aparelho.

A compilação foi deliberadamente adiada durante a fase de implementação solicitada pelo usuário. Isso não significa que o código esteja validado; erros serão tratados na etapa de integração e testes.
