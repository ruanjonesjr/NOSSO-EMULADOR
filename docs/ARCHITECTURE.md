# Arquitetura do NOSSO-EMULADOR

O projeto está sendo implementado do zero. Nenhum código-fonte de outro emulador é usado como base.

## Camadas

- **Android host:** Activity, ciclo de vida, seleção de arquivos, Surface e entrada.
- **Core:** memória virtual convidada, estado de CPU, execução em fatias e coordenação.
- **CPU:** interpretador AArch64 próprio, ainda limitado a um subconjunto inicial de instruções.
- **Kernel/HLE:** tabela de handles, objetos-base do kernel e despacho de SVC. Serviços individuais ainda precisam ser implementados.
- **GPU:** backend Vulkan Android com Surface, swapchain e apresentação. Ainda não existe tradução de comandos gráficos do console nem pipeline 3D.
- **Sistema de arquivos:** fonte de bytes aleatória, fonte em memória, leitor PFS0 somente leitura, decoder LZ4 raw-block e parser NSO de segmentos implementados. Integração com SAF/arquivos Android, HFS0, NCA, relocations, loader/mapeamento dos segmentos e montagem do sistema convidado ainda faltam. Esses leitores não descriptografam conteúdo.
- **Áudio e controles:** APIs de host e tradução dos dispositivos convidados ainda por implementar.

## Estado real

A implementação atual é uma fundação de software, não um emulador funcional de jogos. O interpretador ainda cobre somente um subconjunto pequeno de instruções AArch64. Não há loader de executáveis do console, scheduler completo, serviços do sistema, tradução da GPU, áudio ou execução de jogos.

## Próximos marcos

1. Ampliar e validar o interpretador AArch64 e o modelo de memória.
2. Implementar leitores de contêineres e executáveis, com validação rigorosa de limites, relocations e mapeamento na memória.
3. Implementar exceções, contexto de CPU, scheduler e sincronização.
4. Criar loader de executáveis e sistema de arquivos convidado.
5. Implementar objetos do kernel e serviços HLE necessários.
6. Criar a tradução gráfica para Vulkan Android.
7. Integrar áudio, controles, interface e gerenciamento de jogos.
8. Somente depois da integração planejada, iniciar a campanha de compilação e validação no aparelho.

A compilação foi deliberadamente adiada durante a fase de implementação solicitada pelo usuário. Isso não significa que o código esteja validado; erros serão tratados na etapa de integração e testes.
