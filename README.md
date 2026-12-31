# LBF-OS64-BITS-Kernel_5.1_Runtime_7.9
SISTEMA OPERACIONAL  x86-64 BITS

🚀 LBF-OS64 BITS
Sistema Operacional Independente de 64 Bits

<p align="center">
<strong>Kernel 5.0 • Runtime 7.9 • SDK 7.8</strong>
</p>

<p align="center">
<img src="https://img.shields.io/badge/Architecture-x86--64-blue?style=for-the-badge" />
<img src="https://img.shields.io/badge/Kernel-5.0-0078D4?style=for-the-badge" />
<img src="https://img.shields.io/badge/Runtime-7.9-6A5ACD?style=for-the-badge" />
<img src="https://img.shields.io/badge/SDK-7.8-228B22?style=for-the-badge" />
<img src="https://img.shields.io/badge/SMP-Multi--Core%20Real-red?style=for-the-badge" />
<img src="https://img.shields.io/badge/Language-C%20%7C%20Assembly-orange?style=for-the-badge" />
</p>

<p align="center">
<strong>Desenvolvido do zero. Construído para evoluir.</strong>
</p>

🌎 Sobre o projeto

O LBF-OS64 BITS é um sistema operacional experimental desenvolvido do zero para a arquitetura x86-64, utilizando principalmente as linguagens C e Assembly (NASM).

O projeto possui Kernel próprio, gerenciamento de memória, sistema de arquivos FAT32, infraestrutura de armazenamento, drivers de hardware, suporte USB 2.0, subsistema de áudio, ambiente gráfico, comunicação IPC, Runtime, SDK e aplicações nativas executadas em Ring 3.

Sua arquitetura também possui suporte a SMP (Symmetric Multiprocessing), permitindo utilizar simultaneamente múltiplos núcleos físicos do processador, com distribuição automática de aplicações entre os CPUs disponíveis.

A evolução mais recente do escalonador introduz um mecanismo de balanceamento baseado na carga recente medida de cada núcleo, utilizando o contador de ciclos TSC e considerando também a quantidade de aplicações abertas.

Mais do que desenvolver um sistema operacional, a proposta é construir um ecossistema tecnológico próprio, no qual Kernel, bibliotecas, componentes, ferramentas e aplicações trabalham de maneira integrada.

Nossa filosofia
Independência tecnológica.
Desenvolvimento próprio.
Simplicidade e modularidade.
Organização e abstração.
Componentes reutilizáveis.
Separação entre Kernel e aplicações.
Multiprocessamento real.
Evolução contínua baseada em testes.
Documentação técnica e transparência.
Desenvolvimento colaborativo e assistido por Inteligência Artificial.

O objetivo é construir uma tecnologia própria, não apenas reproduzir a experiência de outros sistemas operacionais.

🆕 Principais novidades — Kernel 5.0 / Runtime 7.9

A geração Kernel 5.0 representa uma evolução importante na arquitetura de multiprocessamento do LBF-OS64 BITS.

O destaque é o novo escalonador SMP, que evoluiu da distribuição Round-Robin para um mecanismo de balanceamento baseado na carga medida dos núcleos.

Agora, ao criar uma nova aplicação Ring 3, o sistema consulta a carga recente dos CPUs secundários, considera a quantidade de programas associados e calcula uma pontuação para selecionar o núcleo de destino.

Principais componentes
Subsistema	Versão / recurso
Kernel	5.0
Runtime	7.9
SDK	7.8
Arquitetura	x86-64
SMP	Multiprocessamento simétrico real
CPUs	Até 16 núcleos suportados pela implementação
Ring 3 Multi-Core	Distribuição automática
Scheduler	Balanceamento baseado em carga
TSC	Medição da utilização recente dos CPUs
CPU Affinity	Afinidade por núcleo
Syscall Migration	Migração transparente para CPU 0
ACPI/MADT	Descoberta dos processadores
Local APIC	Controlador por CPU
I/O APIC	Infraestrutura de interrupções
Spinlocks	Sincronização multiprocessador
K_TRY	Tratamento de exceções por CPU
smp_parallel_for	Paralelização de cargas do Kernel
Memory	Gerenciamento de memória
IPC	Estrutura compartilhada v4.3
IPC Slots	32 slots
IPC Window	AppWindowInfo de 128 bytes
FAT32	Sistema de arquivos
Storage	Gerenciamento de armazenamento
AHCI / SATA	Armazenamento em disco
USB EHCI	Controlador USB 2.0
Explorer	Ambiente gráfico
Intel HDA	Infraestrutura de áudio
Games	Jogos nativos
Database	Sistema de banco de dados
🚀 SMP — Multiprocessamento Simétrico Real

Kernel 5.0 • Multi-Core • Balanceamento dinâmico de aplicações Ring 3

O LBF-OS64 BITS possui uma arquitetura SMP capaz de utilizar múltiplos núcleos físicos simultaneamente.

A implementação permite que aplicações nativas sejam executadas em diferentes CPUs, com afinidade por núcleo e distribuição automática.

A evolução do SMP ocorreu em diferentes etapas:

Inicialização dos Application Processors (APs).
Execução paralela de workers do Kernel em Ring 0.
Distribuição de aplicações Ring 3 utilizando Round-Robin.
Distribuição baseada na quantidade de aplicações abertas.
Balanceamento baseado na carga recente medida de cada núcleo.

A nova implementação utiliza o TSC (Time Stamp Counter) para estimar a utilização recente dos CPUs secundários.

O objetivo é evitar que novas aplicações sejam direcionadas para núcleos que já apresentam uma carga elevada.

1. Novo escalonador — Balanceamento baseado em carga

A principal evolução do SMP está na escolha do núcleo que receberá uma nova aplicação Ring 3.

Nas implementações anteriores, a distribuição utilizava Round-Robin:

text
CPU 0 → CPU 1 → CPU 2 → CPU 3 → CPU 0


Posteriormente, foi implementada a seleção do núcleo com menor quantidade de aplicações abertas.

Na nova implementação, o escalonador considera dois fatores:

Utilização recente do núcleo.
Quantidade de aplicações associadas ao núcleo.

Cada CPU recebe uma pontuação. O núcleo com a menor pontuação é escolhido para receber a nova aplicação.

Fórmula de balanceamento

Para os núcleos secundários:

text
Nota = Uso medido + (150 × programas abertos)


Para o núcleo principal:

text
Nota CPU 0 = 500 + (150 × programas abertos) + 150 pelos drivers


O uso medido varia de 0 a 1000:

text
0    = 0%
500  = 50%
1000 = 100%


O núcleo com a menor pontuação vence.

Características do balanceamento
Medição recente da utilização através do TSC.
Consideração da quantidade de programas abertos.
Penalização adicional para o núcleo principal.
Distribuição automática de aplicações Ring 3.
Afinidade por CPU.
Reutilização de posições liberadas.
Não exige configuração individual das aplicações.
Seleção do núcleo no momento da criação do processo.
Por que o CPU 0 possui uma pontuação fixa?

O núcleo 0 é responsável por diversas atividades do Kernel, incluindo drivers e atendimento das syscalls.

Por isso, sua utilização não é medida da mesma maneira que a dos núcleos secundários.

A pontuação fixa evita que as tarefas internas do Kernel façam o CPU 0 parecer artificialmente disponível.

O primeiro programa, Explorer, permanece associado ao núcleo 0.

Exemplo de distribuição

O sistema registra informações de carga antes de criar uma nova aplicação.

text
[CARGA] cpu0=fixo(1) cpu1=92%(4) cpu2=7%(3) cpu3=5%(3) -> cpu3

[CARGA] cpu0=fixo(1) cpu1=4%(2) cpu2=8%(1) cpu3=5%(1) -> cpu3

[CARGA] cpu0=fixo(2) cpu1=14%(6) cpu2=90%(5) cpu3=11%(6) -> cpu0


Os valores entre parênteses representam a quantidade de programas associados a cada núcleo.

Esses registros permitem acompanhar as decisões do escalonador e verificar como a carga influencia a distribuição.

Limitações da medição

A medição representa uma estimativa da utilização recente, não uma previsão da carga futura.

O sistema ainda utiliza pesos fixos:

150 pontos por programa aberto.
500 pontos fixos para o CPU 0.
150 pontos adicionais pelos drivers.

Esses valores ainda podem ser calibrados através de testes.

2. Arquitetura SMP — Inicialização dos núcleos

A infraestrutura SMP é responsável por identificar, inicializar e coordenar os processadores disponíveis.

A descoberta dos CPUs utiliza as tabelas ACPI/MADT.

Componentes implementados
Componente	Implementação
Descoberta de CPUs	ACPI/MADT
Local APIC	Controlador por CPU
I/O APIC	Infraestrutura de interrupções
Inicialização dos APs	INIT-SIPI-SIPI
Trampoline	Transição 16 → 32 → 64 bits
GDT	Estrutura individual por CPU
TSS	Um Task State Segment por CPU
Timer	LAPIC Timer independente
IPI	Interrupções entre processadores
EOI	Controle de finalização de interrupções
Scheduler	Afinidade por CPU
Idle	Tarefa independente por CPU
Spinlocks	Sincronização multiprocessador
Inicialização dos Application Processors

O sistema utiliza um trampoline Assembly para inicializar os núcleos secundários.

O processo contempla:

Descoberta dos processadores através do ACPI/MADT.
Inicialização do Local APIC.
Envio do protocolo INIT-SIPI-SIPI.
Transição entre os modos 16, 32 e 64 bits.
Configuração da GDT e da stack de cada núcleo.
Inicialização do TSS individual.
Ativação do timer local.
Entrada no escalonador SMP.

O PIC 8259 permanece associado ao núcleo principal, enquanto os núcleos secundários utilizam a infraestrutura APIC.

3. Escalonador SMP — Afinidade por CPU

O escalonador foi adaptado para trabalhar com múltiplos núcleos.

Cada CPU possui:

Contexto de execução independente.
Processo atualmente executado.
Tarefa idle própria.
Estruturas individuais de controle.
Temporização independente nos núcleos secundários.

Cada processo possui uma associação com seu núcleo.

A arquitetura impede que dois CPUs executem simultaneamente o mesmo contexto de processo enquanto outro núcleo ainda utiliza sua pilha.

Organização
Elemento	Responsabilidade
g_current	Processo atualmente executado
g_prev	Referência ao contexto anterior
p->cpu	Núcleo associado ao processo
proc_lock	Sincronização da lista de processos
noutro_cpu()	Proteção contra execução simultânea
sched_prev_retire()	Liberação segura de contextos anteriores

A afinidade é preservada durante a execução normal.

A migração ocorre temporariamente quando uma syscall precisa ser atendida pelo núcleo principal.

Reutilização dos núcleos

Quando uma aplicação é encerrada, deixa de ser contabilizada na distribuição.

O próximo programa pode ocupar o núcleo que apresenta a menor pontuação.

O ciclo de vida é:

text
Criar
  ↓
Medir carga
  ↓
Selecionar CPU
  ↓
Associar processo
  ↓
Executar
  ↓
Encerrar
  ↓
Reutilizar posição

4. Migração transparente de syscalls

Uma característica importante da implementação atual é que nem todos os subsistemas do Kernel são totalmente reentrantes.

Entre eles:

FAT32.
Compositor de vídeo.
Drivers de entrada.
Determinadas estruturas compartilhadas do Kernel.

Por esse motivo, os drivers e o FAT32 continuam sendo atendidos pelo núcleo principal.

Quando uma aplicação executada em um AP solicita uma syscall:

O processo é temporariamente migrado para o núcleo 0.
O núcleo principal recebe a comunicação necessária através de IPI.
A syscall é atendida com prioridade.
O processo retorna ao seu núcleo de origem.

Exemplo conceitual:

c
proc_mover(p, 0);

syscall_handler(...);

proc_mover(p, casa);


Essa operação é transparente para as aplicações Ring 3.

O objetivo é permitir paralelismo na execução das aplicações enquanto os subsistemas ainda não preparados para acesso concorrente permanecem protegidos.

Importante: o Kernel utiliza SMP real, mas isso não significa que todos os serviços Ring 0 já sejam totalmente reentrantes.

5. Timer independente por CPU

Cada núcleo secundário possui infraestrutura própria de temporização através do Local APIC Timer.

CPU	Temporizador
BSP	PIT
APs	LAPIC Timer
Frequência dos APs	100 Hz

O timer independente permite que cada núcleo realize suas próprias interrupções de temporização e participe do escalonamento.

6. Spinlocks e sincronização multiprocessador

A execução concorrente exige proteção das estruturas compartilhadas.

Foram implementados spinlocks com suporte a irqsave.

Áreas protegidas
PMM — Physical Memory Manager.
VMM — Virtual Memory Manager.
Heap.
Gerenciador de processos.

A implementação também considera a ordem de aquisição dos locks para reduzir riscos de dependências circulares.

Locktest — Validação de contenção

Os testes verificam o comportamento dos locks com quatro CPUs executando operações concorrentes.

Indicador	Resultado
CPUs	4
Operações	3.584
Páginas duplicadas	0
Carimbos corrompidos	0
Falhas identificadas	0

Os resultados demonstram que as estruturas testadas mantiveram sua integridade durante a contenção multiprocessador.

7. Tratamento de exceções — K_TRY

A arquitetura possui tratamento de exceções do Kernel através do mecanismo K_TRY.

A implementação contempla:

Contexto de exceção separado por CPU.
Suporte a aninhamento.
Integração com o tratamento de exceções do Kernel.

Limitação conhecida: o contexto K_TRY ainda é compartilhado entre tarefas do mesmo CPU.

8. Paralelismo de Kernel — smp_parallel_for

Além da distribuição de aplicações, o sistema possui uma API destinada à execução paralela de cargas de trabalho do Kernel.

A infraestrutura smp_parallel_for permite dividir determinadas operações entre os núcleos disponíveis, utilizando sincronização através de IPI.

Essa funcionalidade complementa o escalonador e oferece uma base para futuras otimizações.

9. Resultados de desempenho — 1 CPU versus 4 CPUs

Foram realizados testes comparativos para observar os ganhos proporcionados pelo processamento paralelo.

Benchmark SMP
Carga	Resultado com 4 CPUs
Cálculo CPU-bound	3,2× a 4,0×
Preenchimento de memória	1,6× a 2,3×

Os testes representam trabalho paralelo dentro do Kernel.

Latência de syscalls
Medição	Resultado
Espera de syscall originada em outro núcleo	Aproximadamente 370 mil a 560 mil ciclos na maioria das medições

Essa medição representa o custo observado na comunicação e migração necessárias para atender syscalls originadas nos núcleos secundários.

Observação

Durante a utilização do desktop também foi observada uma melhoria perceptível de responsividade.

A impressão de ganho de aproximadamente 3 vezes não representa uma medição formal de desempenho global.

10. Testes de estabilidade — Aplicações simultâneas

A implementação foi submetida a testes com múltiplas aplicações Ring 3 executando simultaneamente.

Cenário validado
Ambiente VirtualBox com quatro CPUs.
Abertura de quatro programas com distribuição entre os núcleos.
Encerramento de aplicações.
Reutilização de posições liberadas.
Abertura de mais de 16 programas simultaneamente.
Fechamento e reabertura repetida de aplicações.
Verificação da distribuição entre os CPUs.
Observação dos registros [CARGA].
Resultados observados
Teste	Resultado
Quatro programas em quatro CPUs	Validado
Distribuição automática	Validada
Balanceamento por carga	Validado
Encerramento de aplicação	Validado
Reutilização de posição	Validada
Mais de 16 programas simultâneos	Validado
Fechamento e reabertura	Validado

Os testes confirmaram o funcionamento da política de distribuição e a reutilização dos núcleos após o encerramento de aplicações.

11. Estrutura de arquivos SMP
Arquivo	Responsabilidade
drivers/smp.c / smp.h	Descoberta e inicialização SMP
drivers/smp_trampoline.asm	Inicialização dos APs
drivers/apic.c / apic.h	Local APIC, I/O APIC, timer, IPI e EOI
drivers/proc.c	Escalonador, afinidade e criação de processos
drivers/smp_sched.c	Troca de contexto e migração de syscalls
drivers/smp_work.c	Paralelização de cargas do Kernel
mem/spinlock.c	Locks e testes de contenção
drivers/interrupts_asm.asm	Stubs ISR e suporte a yield
12. Como testar o SMP

O ambiente de referência utilizado para validação é o VirtualBox com quatro CPUs.

Configuração
Abra as configurações da máquina virtual.
Acesse System → Processor.
Configure quatro CPUs.
Inicialize o sistema utilizando o novo kernel.bin.
Verificação pelo log serial

Procure mensagens de inicialização SMP e confirmação dos núcleos ativos.

Exemplo:

text
[SMP] APs acordados: 3 online: 4

[LOCKTEST] LIMPO — os locks aguentaram contencao real.


Durante a abertura das aplicações, acompanhe também os registros:

text
[CARGA] cpu0=fixo(1) cpu1=92%(4) cpu2=7%(3) cpu3=5%(3) -> cpu3

Testes práticos
Abrir diversas aplicações simultaneamente.
Verificar a distribuição entre os núcleos.
Fechar uma aplicação.
Observar a reutilização do núcleo.
Abrir mais aplicações.
Executar vários jogos ao mesmo tempo.
Fechar e reabrir aplicações repetidamente.
Acompanhar o log serial.
Verificar os resultados do Locktest.
13. Próximos passos do SMP

A infraestrutura SMP estabelece uma base para novas evoluções.

Inicialização de múltiplos núcleos.
Distribuição de aplicações Ring 3.
Afinidade por CPU.
Seleção do núcleo com menos aplicações.
Medição da carga recente através do TSC.
Balanceamento considerando a carga dos núcleos.
Reutilização de posições após encerramento.
Migração de syscalls para o BSP.
Calibrar os pesos do balanceamento.
Melhorar a estimativa de carga.
Migrar processos em execução para equilibrar os núcleos.
Tornar o FAT32 totalmente reentrante.
Evoluir a reentrância do compositor gráfico.
Preparar os drivers de entrada para acesso concorrente.
Reduzir a necessidade de migração de syscalls.
Implementar Work-Stealing.
Criar filas independentes por CPU.
Reduzir a dependência do lock global do escalonador.
Disponibilizar afinidade configurável por aplicação.
Expandir os testes com mais CPUs.
Resultado arquitetural SMP

O LBF-OS64 BITS passa a contar com:

SMP real.
Descoberta automática de CPUs via ACPI/MADT.
Inicialização dos Application Processors.
Local APIC por núcleo.
TSS independente por CPU.
Timer independente nos APs.
Escalonamento com afinidade.
Distribuição automática de aplicações Ring 3.
Medição de carga através do TSC.
Balanceamento baseado na utilização recente.
Consideração da quantidade de programas abertos.
Reutilização automática de núcleos.
Migração transparente de syscalls.
Spinlocks multiprocessador.
Tratamento de exceções por CPU.
Execução paralela de cargas do Kernel.
Validação com quatro CPUs.

O LBF-OS64 BITS evolui de uma distribuição Round-Robin para um escalonador que considera a carga recente dos núcleos e a quantidade de aplicações associadas a cada CPU.

🏗️ Arquitetura geral do LBF-OS64 BITS

Uma das características fundamentais do projeto é a separação entre o Kernel e o ambiente de execução das aplicações.

A arquitetura foi organizada para permitir que o Kernel funcione independentemente do Explorer, mantendo os serviços fundamentais disponíveis mesmo sem o ambiente gráfico.

🔵 Ring 0 — Kernel

O Kernel é responsável pelo gerenciamento dos recursos fundamentais do computador.

Entre suas responsabilidades estão:

Inicialização do sistema.
Gerenciamento de memória.
Gerenciamento de processos.
Escalonamento SMP.
Interrupções e exceções.
Syscalls.
Drivers de hardware.
Controladores de armazenamento.
Sistema de arquivos FAT32.
Infraestrutura USB EHCI.
Infraestrutura Intel HDA.
Comunicação com dispositivos.
Gerenciamento de recursos do sistema.

O Kernel é compilado como um componente independente (kernel.bin).

🟢 Ring 3 — Aplicações

As aplicações são executadas em espaço de usuário, utilizando os recursos disponibilizados pelo Kernel através de interfaces próprias.

Entre elas estão:

Explorer.
Gerenciador de Arquivos.
Terminal Gráfico.
Ferramentas administrativas.
Aplicações multimídia.
Jogos.
Ferramentas de desenvolvimento.
Aplicações de banco de dados.

As aplicações nativas utilizam executáveis ELF64 e a infraestrutura de execução do sistema.

Com o SMP, as aplicações Ring 3 podem ser distribuídas automaticamente entre os núcleos disponíveis.

🔴 Runtime 7.9 — Ambiente de execução

O Runtime disponibiliza a infraestrutura necessária para o desenvolvimento e a execução de aplicações nativas.

Entre seus objetivos estão:

Abstração das chamadas de sistema.
Reutilização de funções.
Manipulação de strings.
Conversão de tipos.
Componentes gráficos.
Comunicação entre aplicações.
Integração com o IPC compartilhado.
Infraestrutura para desenvolvimento de softwares.
🧩 SDK 7.8 — Desenvolvimento de aplicações

O SDK disponibiliza ferramentas, bibliotecas e componentes para a construção de aplicações nativas.

Entre os elementos da arquitetura de componentes estão:

TForm.
TEdit.
TButton.
TLabel.
TPanel.
TreeView.
Componentes de navegação.
Controles especializados.
Componentes gráficos personalizados.

O desenvolvedor pode criar seus próprios componentes e integrá-los ao Runtime e ao SDK.

🔄 IPC — Comunicação entre aplicações e Explorer

IPC v4.3 • Integrado ao Kernel 5.0 / Runtime 7.9

O IPC (Inter-Process Communication) é uma parte fundamental da comunicação entre as aplicações Ring 3 e o ambiente gráfico do LBF-OS64 BITS.

A implementação utiliza uma região de memória compartilhada para disponibilizar informações das janelas e permitir a comunicação entre as aplicações e o Explorer.

Endereçamento
Região	Endereço
IPC Window List	0x4000
IPC Control	0x5000

A tabela compartilhada possui 32 slots de janela.

Cada slot utiliza uma estrutura AppWindowInfo com 128 bytes.

Capacidade da estrutura
Elemento	Quantidade
Slots de janela	32
Tamanho de cada slot	128 bytes
Tabela de janelas	4.096 bytes
Área de controle	48 bytes
Total	4.144 bytes

Cálculo:

text
32 × 128 + 48 = 4.144 bytes

Utilização dos 32 slots

A implementação IPC v4.3 liberou os slots 0 a 4, anteriormente reservados para uso do sistema.

Agora todos os 32 slots podem ser utilizados pelas aplicações.

Situação	Slots disponíveis
Implementação anterior	27
Implementação atual	32
Ganho	5 slots

O Explorer percorre toda a faixa de slots, reconhecendo também as aplicações que ocupam as posições inicialmente reservadas.

Estrutura AppWindowInfo

A estrutura possui 128 bytes.

Elemento	Offset
Estrutura original	0..119
fila_teclado_virtual	120..123
tem_evento_teclado	124..127
Tamanho total	128 bytes

A verificação estrutural utiliza:

c
_Static_assert(
    sizeof(AppWindowInfo) == 128,
    "AppWindowInfo size mismatch"
);


Essa verificação evita incompatibilidades no tamanho da estrutura durante a compilação.

Regra de implementação

Aplicações que percorrem a tabela compartilhada devem utilizar:

c
for (int s = IPC_SLOT_APP_MIN;
     s < MAX_EXTERNAL_APPS;
     s++)
{
    /* Processamento do slot */
}


A estrutura IPC mantém contratos explícitos entre as aplicações e o Explorer.

💾 Gerenciamento de memória e armazenamento
Memory — Gerenciamento de memória

O subsistema de memória é responsável pela administração dos recursos utilizados pelo Kernel e pelas aplicações.

Entre os recursos estão:

Gerenciamento de memória física.
PMM — Physical Memory Manager.
VMM — Virtual Memory Manager.
Heap do Kernel.
Paginação.
Mapeamento de memória.
Separação entre Ring 0 e Ring 3.
Crescimento dinâmico da pilha das aplicações.
Integração com o carregamento de executáveis.
Diagnóstico e monitoramento.

A arquitetura também possui mecanismos de sincronização multiprocessador para proteger as estruturas compartilhadas de memória.

FAT32 — Sistema de arquivos

O LBF-OS64 BITS possui implementação própria do sistema de arquivos FAT32.

A infraestrutura permite acessar arquivos e diretórios nas unidades disponibilizadas pelo sistema.

Recursos documentados
Navegação por diretórios.
Leitura e escrita de arquivos.
Criação e remoção de arquivos.
Gerenciamento de diretórios.
Acesso a múltiplas unidades.
Contexto de navegação por processo.
Sincronização por volume.
Contexto individual por processo

Cada aplicação possui seu próprio contexto de navegação, incluindo unidade ativa e diretório atual.

Isso permite que diferentes aplicações trabalhem com unidades e diretórios distintos.

Sincronização

O sistema utiliza mecanismos de sincronização para proteger estruturas compartilhadas durante as operações de armazenamento.

O FAT32 ainda não é totalmente reentrante entre CPUs. Por esse motivo, suas operações são atendidas através da infraestrutura de syscalls no núcleo principal.

Storage — Subsistema unificado

O subsistema Storage centraliza o acesso às unidades de armazenamento.

Na evolução documentada anteriormente, foi implementado um cache de leitura antecipada de 128 KB por unidade.

Características
Cache independente por unidade.
Leitura antecipada de 128 KB.
Aproveitamento dos dados já carregados.
Redução de operações físicas repetidas.
Integração com FAT32.
Invalidação do cache após operações de escrita.

A arquitetura também utiliza mecanismos de espera cooperativa nas operações de leitura AHCI.

🔌 USB 2.0 EHCI — Múltiplas unidades

O LBF-OS64 BITS possui infraestrutura própria para comunicação com controladores USB 2.0 EHCI.

Recursos
Controlador USB EHCI.
Reconhecimento de dispositivos de armazenamento.
Suporte a múltiplas unidades.
Integração com FAT32.
Integração com Storage.
Acesso pelo Gerenciador de Arquivos.
Acesso pelo Terminal Gráfico.
Operações entre unidades distintas.
Cópia e transferência de arquivos.
💽 Gerenciador DSG — Unidades de discos

O Gerenciador DSG é a ferramenta dedicada ao gerenciamento das unidades de discos disponibilizadas pelo sistema.

Sua função é complementar o Gerenciador de Arquivos, oferecendo uma interface específica para trabalhar com os dispositivos de armazenamento reconhecidos pelo LBF-OS64 BITS.

🖥️ Explorer — Ambiente gráfico

O Explorer é o ambiente gráfico central do LBF-OS64 BITS.

Ele gerencia a experiência visual do sistema e permite acessar aplicações, ferramentas, jogos e recursos administrativos.

Recursos
Gerenciamento de janelas.
Controle de foco.
Minimização.
Maximização.
Restauração.
Taskbar.
Menu Iniciar.
Submenu de jogos.
Faixa lateral.
Gerenciamento de aplicações externas.
Redraw seletivo.
Fundo pré-renderizado.
Reinicialização.
Desligamento com confirmação.
Composição das janelas utilizando a infraestrutura IPC.

O Explorer é uma aplicação do Ring 3, não o próprio Kernel.

🎵 Multimídia — Intel HDA, WavPlay, AudPlay e VidPlay

O LBF-OS64 BITS possui infraestrutura multimídia integrada à sua arquitetura.

🔊 Intel High Definition Audio

O Intel HDA é o subsistema de áudio integrado ao Kernel.

Sua implementação contempla:

Detecção e integração PCI.
Comunicação com controladores HDA.
CORB e RIRB.
Comunicação com codecs.
Configuração de áudio.
Gerenciamento de DMA.
Buffers de áudio.
Reprodução contínua.
Integração com aplicações Ring 3.

Formato de saída de referência:

48.000 Hz • Stereo • 16 bits

🎧 WavPlay — Reprodutor de áudio

O WavPlay é uma aplicação nativa de reprodução de arquivos WAV.

Formatos documentados
Característica	Suporte
Container	RIFF/WAVE
PCM	8 bits
PCM	16 bits
PCM	24 bits
PCM	32 bits
IEEE Float	32 bits
Canais	Mono
Canais	Stereo
Canais	Multicanal
Sample Rate	4.000 a 192.000 Hz
Recursos
Pré-carga do arquivo em memória.
Barra de progresso.
Controle de velocidade.
Controle de volume.
Balanço entre canais.
Visualização de forma de onda.
Navegação pela reprodução.
Seek por clique.
Medidor de nível.
Detecção de clipping.
Espectro de áudio em 16 bandas.
Modo Benchmark.
Painel de diagnóstico.

O formato de saída utilizado na infraestrutura Intel HDA é fixo em 48 kHz, estéreo e 16 bits.

🎼 AudPlay

O AudPlay integra o conjunto de aplicações nativas de áudio do LBF-OS64 BITS.

🎬 VidPlay

O VidPlay integra a infraestrutura de aplicações multimídia do sistema, ampliando o conjunto de softwares voltados à reprodução audiovisual.

🗄️ Database — Sistema de banco de dados

O LBF-OS64 BITS possui um conjunto próprio de ferramentas para criação, gerenciamento e manutenção de bancos de dados.

O ambiente Runtime_Banco reúne aplicações integradas ao Explorer através do BancoHub.

Aplicações disponíveis

BancoHub.elf — Gerenciador central

Centraliza o acesso às ferramentas de gerenciamento de banco de dados.

Studio.elf — Criação e gerenciamento

Criar bancos de dados.
Criar tabelas.
Definir campos.
Configurar tipos de dados.
Definir chaves primárias.
Criar registros.

Agenda.elf — Aplicação de testes

Utilizada para testar gravação, leitura e utilização de registros.

Alter.elf — Alteração de estruturas

Renomear campos.
Alterar tipos.
Redimensionar campos.
Excluir campos.
Adicionar campos.

Backup.elf — Backup e restauração

Permite criar cópias de segurança e restaurar bancos de dados.

Recover.elf — Diagnóstico e recuperação

Ferramenta voltada à verificação de estruturas e identificação de inconsistências.

🎮 Games — Jogos nativos

Os jogos são parte importante do desenvolvimento do LBF-OS64 BITS.

Além de proporcionar entretenimento, funcionam como aplicações reais para exercitar e validar diferentes subsistemas do sistema operacional.

Jogos da plataforma

1. Mario

Jogo de plataforma com fases temáticas, cenários variados, obstáculos e elementos interativos.

2. Arkanoid

Jogo de quebra de blocos com oito fases temáticas, diferentes formações e desafios.

3. Space Invaders

Jogo de combate espacial com oito fases, inimigos, disparos e power-ups.

4. Top Gear

Jogo de corrida com:

Dez carros participantes.
Um jogador e nove concorrentes.
Três voltas por pista.
Sistema de nitro.
Quatro marchas.
Oito pistas temáticas.
Cenários de sol, deserto, neve, chuva e noite.

5. Snake

Jogo da cobrinha com:

Oito mapas procedurais.
Diferentes tipos de alimentos.
Power-ups.
Movimento interpolado.
Recordes persistentes.

6. Bomberman

Jogo de estratégia com:

Explosões em cadeia.
Power-ups.
Inteligência artificial.
Porta escondida.
Movimento contínuo.
Recordes persistentes.
Projetos de jogos LBF
LBF-Creft: exploração, mineração e construção em um mundo 2D de blocos.
LBF River Raid: jogo de combate aéreo vertical com inimigos, mísseis, obstáculos e oito fases.

Os jogos também representam aplicações reais para testar o comportamento do sistema com múltiplos programas executando em núcleos diferentes.

🧰 Ferramentas e aplicações nativas

O LBF-OS64 BITS possui aplicações desenvolvidas para administração, produtividade, monitoramento, diagnóstico e desenvolvimento.

Gerenciamento do sistema
Explorer.
Gerenciador de Arquivos.
Gerenciador de Dispositivos.
Gerenciador de Tarefas.
Gerenciador DSG.
Terminal Gráfico.
Diagnóstico e monitoramento

MemInfo

Memória total.
Memória utilizada.
Memória livre.
Histórico de consumo.
Gráficos e registros.

ScanDisk

Inventário de arquivos.
Testes de leitura.
Verificação de bancos de dados.
Identificação de estruturas órfãs.
Testes de escrita.
Exportação de relatórios.

TimeLab

Análise de jitter.
Frequência do timer.
Testes de precisão do sys_sleep.
Medições de temporização.
Exportação de resultados.

UART Lab

Transmissão TX.
Recepção RX.
Configuração de Baud Rate.
Monitoramento de portas seriais.

Heap Manager

Consulta read-only.
Integração com SYS_HEAP_INFO.
Inspeção de informações de memória.
Produtividade
Editor de Texto.
Paint.
WordPad.
Excel Planilhas.
Agenda.
Teclado Virtual.
Calculadora.
WavPlay.
Desenvolvimento
SDK 7.8.
Studio de Games.
Studio de Banco de Dados.
Runtime_Banco.
📊 Desempenho e evolução técnica

Uma das melhorias importantes documentadas durante a evolução do LBF-OS64 BITS ocorreu no subsistema de armazenamento.

Durante o desenvolvimento do WavPlay, foram identificados gargalos nas operações prolongadas de leitura de arquivos.

A investigação levou à revisão de diferentes partes da infraestrutura:

Esperas do controlador AHCI.
Concorrência no FAT32.
Gerenciamento de contexto por processo.
Locks por volume.
Cache de leitura antecipada.
Excesso de operações de diagnóstico visual.
Resultado observado durante os testes
Implementação	Tempo de carregamento
Implementação anterior	Aproximadamente 8 minutos
Etapa intermediária	Aproximadamente 12 segundos
Kernel 4.7	Menos de 1 segundo

8 MINUTOS → 12 SEGUNDOS → MENOS DE 1 SEGUNDO

A redução foi observada durante o carregamento de um arquivo WAV de aproximadamente 4 MB.

Além da melhoria no tempo de carregamento, os testes demonstraram maior responsividade durante operações prolongadas de leitura:

Explorer continua funcionando.
Mouse permanece responsivo.
Interface gráfica continua disponível.
Outros processos recebem tempo de CPU.
Operações de armazenamento não precisam monopolizar toda a execução.

Esses números representam resultados observados durante o desenvolvimento, podendo variar conforme hardware, dispositivo e condições de execução.

🧪 Filosofia de desenvolvimento

O LBF-OS64 BITS segue uma filosofia de desenvolvimento baseada em funcionamento, simplicidade, modularidade e evolução contínua.

Cada aplicação também representa uma oportunidade de testar e aperfeiçoar o sistema operacional.

Aplicação	Subsistema exercitado
MemInfo	Gerenciamento de memória
ScanDisk	Sistema de arquivos e armazenamento
TimeLab	Temporização
UART Lab	Comunicação serial
WavPlay	Áudio e armazenamento
Explorer	Gerenciamento gráfico e IPC
Gerenciador de Arquivos	FAT32 e Storage
Jogos	Gráficos, teclado, memória e temporização
Database	Estruturas e operações de dados
SMP	Processamento paralelo e escalonamento

O desenvolvimento segue um ciclo:

Implementar um recurso.
Testar em ambiente real de execução.
Identificar problemas.
Investigar as causas.
Corrigir a arquitetura.
Medir os resultados.
Documentar a evolução.

O objetivo é evitar soluções improvisadas e priorizar a compreensão técnica dos problemas antes da implementação.

🛠️ Ambiente de desenvolvimento

O desenvolvimento do LBF-OS64 BITS utiliza ferramentas tradicionais de programação de baixo nível.

Linguagens
C.
Assembly x86-64.
Ferramentas
GCC.
NASM.
Linker ELF.
VirtualBox.
Tecnologias
Arquitetura x86-64.
Executáveis ELF64.
Kernel próprio.
Syscalls.
Ring 0 e Ring 3.
SMP.
ACPI/MADT.
Local APIC.
I/O APIC.
TSC.
Spinlocks.
Drivers nativos.
Runtime próprio.
SDK próprio.
IPC compartilhado.

As aplicações são desenvolvidas para utilizar diretamente as interfaces e os recursos disponibilizados pelo LBF-OS64 BITS.

⚙️ Compilação do Kernel

Cada arquivo .c do Kernel é compilado com GCC em ambiente freestanding.

Exemplo:

bash
gcc -m64 -ffreestanding -fno-stack-protector -fno-pie -mno-red-zone \
    -ffunction-sections -fdata-sections -I. -c arquivo.c -o arquivo.o

Importante: -mno-red-zone

A opção -mno-red-zone é obrigatória.

Sem ela, as interrupções podem corromper variáveis armazenadas na região da pilha utilizada pelo red zone.

Alinhamento da pilha

Uma tarefa de Ring 0 começa com:

text
rsp = topo - 8


Esse alinhamento corresponde à condição esperada após uma instrução call.

Com a pilha desalinhada, código SSE gerado pelo GCC pode provocar uma falha de proteção (int=13).

Limite de tamanho do Kernel

O boot.asm carrega 32 blocos de 16 KB, totalizando 512 KB, a partir do endereço 0x8000.

Um kernel.bin maior pode ser cortado durante o carregamento, impedindo a inicialização do sistema.

Verificação:

bash
TAM=$(stat -c%s kernel.bin)

[ "$TAM" -le $((512*1024)) ] || {
    echo "ERRO: kernel.bin grande demais"
    exit 1
}

⚠️ Limitações conhecidas

Apesar da evolução da arquitetura, algumas limitações permanecem documentadas:

SMP e escalonamento
As syscalls continuam sendo atendidas por um único núcleo.
A escolha do CPU ocorre durante a abertura da aplicação.
Aplicações em execução não são migradas continuamente para balanceamento.
A medição considera aproximadamente o último segundo.
Picos curtos de utilização podem influenciar a escolha.
Os pesos do balanceamento ainda são fixos.
O consumo futuro da aplicação não é conhecido no momento da criação.
A arquitetura ainda depende de uma lista compartilhada de processos.
Kernel e memória
O identity map permite que programas Ring 3 acessem a memória do Kernel.
O contexto K_TRY ainda é compartilhado entre tarefas do mesmo CPU.
Algumas versões maiores do Kernel falharam durante o arranque, e a causa ainda não foi identificada.
O FAT32 e determinados drivers ainda não são totalmente reentrantes.
Desempenho
Um programa isolado não fica necessariamente mais rápido com o SMP.
Os ganhos de processamento paralelo aparecem principalmente em cargas distribuídas entre vários núcleos.
A latência de syscalls originadas em APs possui custo adicional devido à migração para o núcleo principal.
🔭 Próximos passos

O LBF-OS64 BITS continua em desenvolvimento.

A evolução da plataforma busca ampliar os recursos existentes, melhorar a infraestrutura e permitir a criação de aplicações cada vez mais completas.

Kernel e SMP
Melhorias no gerenciamento de memória.
Evolução do sistema de arquivos.
Aperfeiçoamento do armazenamento.
Reentrância dos subsistemas do Kernel.
Calibração dos pesos do balanceamento SMP.
Migração dinâmica de processos.
Implementação de Work-Stealing.
Filas independentes por CPU.
Redução da dependência do lock global.
Expansão do suporte para mais núcleos físicos.
Memória e proteção
Investigar o layout de memória do Kernel e o linker script.
Proteger a memória do Kernel contra acesso Ring 3.
Revisar o mapeamento de memória dos processos.
Drivers e armazenamento
Tornar o FAT32 totalmente reentrante.
Preparar drivers para acesso concorrente.
Reduzir a necessidade de migração de syscalls.
Expandir o suporte USB.
Runtime e SDK
Novos componentes para o Runtime.
Expansão do SDK.
Novos componentes gráficos.
Evolução das ferramentas de desenvolvimento.
Aplicações
Ampliação das aplicações multimídia.
Desenvolvimento de novos jogos.
Novas ferramentas de produtividade.
Expansão do ambiente de banco de dados.
🤝 Contribuição e colaboração

O LBF-OS64 BITS é um projeto de desenvolvimento independente e aberto à participação de pessoas interessadas em sistemas operacionais, programação, arquitetura de computadores e desenvolvimento de software.

Contribuições são bem-vindas!

Você pode participar:

Testando o sistema operacional.
Investigando problemas.
Desenvolvendo drivers.
Criando aplicações nativas.
Desenvolvendo jogos.
Criando componentes para o SDK.
Melhorando a documentação.
Sugerindo recursos.
Compartilhando conhecimentos.

Se encontrar algum problema, abra uma Issue no GitHub descrevendo o comportamento observado e, sempre que possível, os passos necessários para reproduzi-lo.

A colaboração é parte importante da evolução do projeto.

📥 Repositório e código-fonte

O código-fonte do LBF-OS64 BITS está disponível no GitHub.

Repositório oficial:

https://github.com/Getulio-Franco/LBF-OS64-BITS_v4.6.5_Kernel_4.6_Runtime_7.8

Acesse o repositório para consultar os arquivos, acompanhar as atualizações e conhecer a evolução do projeto.

📜 Considerações finais

O LBF-OS64 BITS representa uma jornada de desenvolvimento independente, envolvendo arquitetura de computadores, programação em baixo nível, drivers, gerenciamento de memória, armazenamento, comunicação entre processos, interfaces gráficas, componentes, multimídia, jogos e ferramentas próprias.

A chegada do Kernel 5.0 representa uma evolução importante na arquitetura SMP.

O sistema passou a contar com um mecanismo de balanceamento que considera a utilização recente dos núcleos através do TSC, a quantidade de aplicações associadas e uma pontuação específica para o núcleo principal.

Essa evolução amplia a capacidade de distribuição das aplicações Ring 3 e estabelece uma nova etapa no desenvolvimento do escalonador multiprocessador.

Não se trata apenas de criar um Kernel que inicializa um computador.

Trata-se de construir um sistema operacional completo, com seus próprios serviços, aplicações, ferramentas, multiprocessamento real e um ambiente de desenvolvimento capaz de dar origem a novos softwares.

Um projeto construído com conhecimento, persistência, experimentação e evolução contínua.

<p align="center">
<strong>LBF-OS64 BITS</strong>
</p>

<p align="center">
Um sistema operacional construído do zero.
</p>

<p align="center">
Kernel 5.0 • Runtime 7.9 • SDK 7.8
</p>

<p align="center">
SMP REAL • MULTI-CORE • ACPI/MADT • APIC • TSC
</p>

<p align="center">
MEMORY • FAT32 • STORAGE • AHCI • USB EHCI
</p>

<p align="center">
IPC • EXPLORER • DSG • GAMES • DATABASE
</p>

<p align="center">
INTEL HDA • WAVPLAY • AUDPLAY • VIDPLAY
</p>

<p align="center">
<strong>PELO POVO, PARA O POVO E COM O POVO!</strong>
</p>

<p align="center">
🚀 Tecnologia própria. Conhecimento compartilhado. Evolução contínua.
</p>
