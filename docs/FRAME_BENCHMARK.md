# Tempo por quadro no R2NES

Referência em 4b19d6a, Windows x64, MinGW GCC 15.2, Release (-O3), SMB3
(2E6301ED, mapper 4, NTSC). Sem entrada, sem overclock e com áudio ativo.
Cada execução descarta 600 quadros e mede os 1.200 seguintes. O trecho é
da demonstração e pode ter um perfil diferente de uma fase jogável.

## Resultado

Média de três execuções em série com apresentação D3D12 em janela oculta
de 256 × 240, sem pós-processamento. Totais de 3,071, 3,059 e 3,166 ms/quadro.

| Componente | µs/quadro | % do total |
|---|---:|---:|
| APU | 1132,43 | 36,55 |
| PPU | 1010,83 | 32,62 |
| Bus | 255,81 | 8,26 |
| Mapper 004 | 205,39 | 6,63 |
| Cartridge | 134,29 | 4,33 |
| Outros e símbolos desconhecidos | 99,90 | 3,22 |
| CPU | 99,49 | 3,21 |
| Coordenação NES | 90,14 | 2,91 |
| SDL, desenho e apresentação | 39,44 | 1,27 |
| PPUGPU, envio | 20,39 | 0,66 |
| RAM e VRAM | 5,53 | 0,18 |
| Cópia do quadro | 4,34 | 0,14 |
| Espera final pela GPU, amortizada | 0,59 | 0,02 |
| **Total** | **3098,55** | **100** |

O cronômetro mede o núcleo e cada etapa externa. A divisão dos 3033,79 µs
do núcleo é uma estimativa com 44.461 amostras de três execuções separadas
em modo layers. Cada amostra conta uma vez, na função que contém a instrução,
incluindo código incorporado pelo compilador. Assim, CPU exclui funções
separadas do Bus, e Memory só cobre rotinas de memória separadas. A amostragem
pode favorecer certas instruções, em especial operações atômicas.

PPUGPU mede o tempo na CPU para enviar a composição. A GPU trabalha de
forma assíncrona. A espera pelo fim da fila ocorre uma vez ao final do lote.
O aplicativo pode sobrepor apresentação e emulação. O teste serial exclui
ImGui, sincronização do worker, rewind e fila do dispositivo de áudio.
No modo cpu o núcleo com saída de pixels pronta levou 2,968 ms em média,
sem apresentação. Esse valor exclui os custos de desenho do SDL.

## Prioridades da medição inicial

1. APU::getRawMix responde por 27,74% do total. Em cópia experimental do
   código, somente as duas consultas ao mapper nessa função usaram o ponteiro
   de pMapper.get() sem copiar o shared_ptr. Três pares de execuções layers
   sem amostragem passaram de 2975,43 para 2799,06 µs em média (−5,9%).
   O teste mede desempenho. Falta validar equivalência da saída antes de
   integrar qualquer mudança.
2. PPU::clock concentra 28,49% do total. Separar o custo de sprites,
   composição e avanço do raster antes de alterar o timing.
3. Bus::ppuBackgroundTile concentra 5,60% e também consulta o mapper duas
   vezes. Medir a mudança isoladamente.

## APU após a primeira otimização

Cartridge::expansionAudio consulta o mapper sem copiar o shared_ptr.
A APU preserva a escala de 0,30 e a posição da mistura antes dos filtros.
O Bus permanece inalterado. Três pares de execuções alternadas com a
mesma configuração D3D12 deram as médias abaixo.

| Etapa | Antes (ms) | Depois (ms) | Redução |
|---|---:|---:|---:|
| Núcleo | 3,048 | 2,831 | 7,13% |
| Quadro com apresentação | 3,122 | 2,896 | 7,25% |

Em nova coleta de 13.788 amostras, a PPU respondeu por 36,17% e a APU por
28,89% do tempo do quadro. A distribuição é estimada e varia com a compilação.

Os hashes das amostras de áudio por quadro coincidiram nas duas versões
durante 1.800 quadros sem comandos e mais 1.800 com Start, A e direita
(1.320.768 amostras por cenário). O CTest inclui o AccuracyCoin quando
roms/AccuracyCoin.nes está presente ao configurar o projeto. A pontuação
exigida é 147/147.

## BUS após a otimização da APU

Bus::ppuBackgroundTile encaminha a linha e a coluna pelo cartucho sem copiar
o shared_ptr do mapper. A referência desta rodada já inclui a otimização da APU.
Foram medidos três pares por modo, com a ordem invertida no segundo par.

| Modo | Antes (µs/quadro) | Depois (µs/quadro) | Redução média |
|---|---:|---:|---:|
| Núcleo isolado, layers | 2785,30 | 2742,78 | 1,53% |
| Quadro com apresentação D3D12 | 2886,74 | 2880,01 | 0,23% |

O núcleo isolado foi mais rápido nos três pares. A diferença com apresentação
ficou dentro da variação observada, com uma execução ligeiramente mais lenta.
A participação estimada do BUS caiu de 9,03% para 3,43% (13.519 amostras
na nova versão). Essa variação de participação não mede o ganho do quadro.

Os hashes de vídeo em camadas e áudio coincidiram por quadro nos 1.800
quadros de SMB3 com comandos. As duas suítes passaram, incluindo a integração
da tela dividida do MMC5 e o AccuracyCoin com 147/147.

## PPU após as otimizações da APU e do BUS

A PPU reaproveita a condição de renderização da linha e chama
driveRenderingAddress apenas nos dots pares de linhas ativas, incluindo
o pré-render. O compilador pode incorporar o encaminhamento de leituras e
notificações da PPU pelo BUS e pelo cartucho. A ordem dos acessos foi mantida.

Três pares por modo, com ordem invertida no segundo par, usando SMB3.

| Modo | Antes (µs/quadro) | Depois (µs/quadro) | Redução média |
|---|---:|---:|---:|
| Núcleo isolado, layers | 2742,41 | 2657,73 | 3,09% |
| Quadro com apresentação D3D12 | 2854,75 | 2696,67 | 5,54% |

A versão nova foi mais rápida nos seis pares. O perfil com 13.566 amostras
atribuiu 45,62% à PPU, incluindo trabalho do BUS e do cartucho incorporado
pelo compilador. A mudança de atribuição limita a comparação dos percentuais
por componente com os da rodada anterior.

Os hashes de áudio e vídeo coincidiram em 1.800 quadros com saída em camadas
e mais 1.800 com saída CPU e sprites ilimitados. Um estado da versão anterior
salvo durante um quadro produziu os mesmos hashes nas duas versões durante
70 quadros de reprodução. O byte de alinhamento das unidades de sprite foi
inicializado para tornar a serialização determinística, mantendo 12 bytes por
unidade. Ambas as suítes passaram com 147/147 no AccuracyCoin.

## Contadores X dos sprites

A PPU acumula os avanços dos contadores X e pula a busca de pixels de
sprites até a próxima coluna com padrão disponível. Ao salvar o estado
e ao terminar a parte visível da linha, atualiza os contadores individuais.
A referência já inclui a otimização anterior da PPU.

O modo uncapped usa saída em camadas e a mesma supressão de áudio do
modo ilimitado. Mede o núcleo isolado, sem apresentação, entrada, rewind
ou sincronização com a interface. O modo gpu continua com áudio ativo.

| SMB3, três pares por cenário | Antes (µs/quadro) | Depois (µs/quadro) | Redução |
|---|---:|---:|---:|
| uncapped, escalonamento normal | 2810,06 | 2711,93 | 3,49% |
| uncapped, afinidade fixa (máscara 4) | 3188,62 | 3094,83 | 2,94% |
| gpu, apresentação D3D12 | 2740,86 | 2674,98 | 2,40% |

A afinidade fixa reduziu a dispersão dos tempos. Compare as versões dentro
de cada linha, pois a frequência e o processador lógico podem variar entre
cenários. Em todos os pares a nova versão levou menos tempo por quadro.

Os hashes de áudio e vídeo coincidiram nos 1.800 quadros de cada modo
(camadas com limite de sprites e CPU com sprites ilimitados). A reprodução
de um estado antigo coincidiu por 70 quadros. O teste ppu-raster cobre
também restauração no meio de uma linha com sprites ativos e em espera.
As duas suítes passaram com 147/147 no AccuracyCoin.

## Notificações dos mappers

Ao criar o mapper, o cartucho identifica quais métodos de observação têm
implementação própria ou herdada de outro mapper. Assim pode omitir chamadas
vazias em leituras da CPU e da PPU, na indicação do tile de fundo e na troca
de contexto de leitura da PPU. A notificação de endereço para o MMC3 continua
em todos os acessos. O pré-cálculo dos bancos do MMC3 foi descartado após
uma pequena regressão no teste com afinidade fixa.

| SMB3, três pares por cenário | Antes (µs/quadro) | Depois (µs/quadro) | Redução |
|---|---:|---:|---:|
| uncapped, escalonamento normal | 2436,82 | 2362,98 | 3,03% |
| uncapped, afinidade fixa (máscara 4) | 3050,69 | 2994,59 | 1,84% |
| gpu, apresentação D3D12 | 2640,88 | 2602,24 | 1,46% |

A referência foi recompilada na rodada anterior, com a otimização dos sprites.
As medições antes e depois foram intercaladas, invertendo a ordem no segundo
par. A nova versão foi mais rápida nos nove pares. Os resultados de desempenho
se restringem a SMB3 (MMC3).

Os hashes de áudio e vídeo coincidiram nos 3.600 quadros com entrada e nos
70 quadros reproduzidos a partir do estado antigo. As suítes passaram com
147/147 no AccuracyCoin. Os testes cobrem o pulso de leitura do mapper 090
pelo cartucho e os endereços de fim de banco do T9552 após restauração.

## Leituras do barramento da CPU

A RAM interna é lida diretamente em seus quatro espelhos. Para PRG-ROM,
os mappers 0 e 3 usam páginas fixas de 8 KiB. O mapper 4 usa sua tabela
ativa de bancos, exceto no T9552. Os derivados do MMC3 e demais mappers
mantêm a consulta ao mapper. As escritas seguem pelo caminho original.

| SMB3, três pares por cenário | Antes (µs/quadro) | Depois (µs/quadro) | Redução |
|---|---:|---:|---:|
| uncapped, escalonamento normal | 2362,72 | 2312,32 | 2,13% |
| uncapped, afinidade fixa (máscara 4) | 2985,98 | 2906,43 | 2,66% |
| gpu, apresentação D3D12 | 2601,08 | 2485,24 | 4,45% |

Os nove pares favoreceram a nova versão. No núcleo isolado, a média equivale
a 432 quadros/s. Uma coleta separada de 11.373 amostras em modo uncapped
atribuiu 53,82% à PPU, incluindo 42,78% em PPU::clock.

Os testes verificam os quatro espelhos de RAM, leituras de inspeção, DMA
e as extremidades de cada janela PRG nas seis variantes do mapper 4 após
troca de banco, reset e restauração. As duas suítes passaram com 147/147
no AccuracyCoin. Os hashes de vídeo e áudio coincidiram nos 3.600 quadros
de SMB3 com entrada e nos 70 quadros retomados do estado antigo.

## Repetição no PowerShell

Use MinGW x64 com Ninja, Python 3.9+ e binutils no PATH. O alvo é opcional.
O modo gpu requer a build com GUI e Direct3D 12. Para medir só o núcleo,
configure com -DR2NES_BUILD_GUI=OFF e use o executável em build/profile/bin.

~~~powershell
cmake -S . -B build/profile-gui -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_CXX_FLAGS_RELEASE=-O3 -DNDEBUG -g1"
cmake --build build/profile-gui --target frame-benchmark -j 8
$exe = "bin/frame-benchmark.exe"
foreach ($i in 1..3) {
    & $exe roms/smb3.nes gpu
    & $exe roms/smb3.nes layers "build/profile-gui/run$i.txt"
    & $exe roms/smb3.nes cpu
    & $exe roms/smb3.nes uncapped
}
Get-Content build/profile-gui/run[123].txt | Set-Content -Encoding ascii build/profile-gui/all.txt
python tests/FrameProfile.py $exe build/profile-gui/all.txt 3033.793 4.343 20.386 39.438 0.587
~~~

Substitua os cinco números pelas médias em µs de core, copy, PPUGPU, SDL
e drain impressas pelo modo gpu. Use o mesmo binário que gerou as amostras
para resolver os símbolos. Para obter percentuais apenas do núcleo, passe
somente a média de uma execução sem amostragem do mesmo modo (cpu, layers ou uncapped).
Na referência, a coleta layers usou a build sem GUI com -g1 e a apresentação
usou a build com GUI em Release.
