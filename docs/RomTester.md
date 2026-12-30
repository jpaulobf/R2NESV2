# R2NESV2-Tester

O Tester executa o núcleo do R2NES sem abrir uma janela nem tocar áudio. Cada jogo recebe um console novo, sem cheats ou bateria do usuário. Os testes de controle usam estados temporários em memória. A lista de compatibilidade e os saves do emulador ficam intactos.

## Execução

Na raiz do projeto, com o CMake configurado, compile e execute pelo PowerShell.

```powershell
cmake --build build --target R2NESV2-Tester --config Release
.\bin\R2NESV2-Tester.exe
```

Em uma compilação com `R2NES_BUILD_GUI=OFF`, o executável fica em `bin` dentro da pasta de compilação.

| Conteúdo | Caminho padrão |
| --- | --- |
| ROMs | `E:\Entretenimento\Emuladores\Roms\NES` |
| Relatórios datados | `E:\Entretenimento\Emuladores\Roms\NES\output` |
| Capturas PNG | `E:\Entretenimento\Emuladores\Roms\NES\output\images` |

O programa percorre somente a pasta indicada, por ordem de nome. Aceita `.nes`, `.unf`, `.unif` e `.zip`. Cada ZIP usa a primeira entrada de ROM reconhecida pelo emulador. Cada arquivo externo conta separadamente, inclusive cópias do mesmo jogo.

```powershell
.\bin\R2NESV2-Tester.exe --limit 10 --seconds 10
.\bin\R2NESV2-Tester.exe --filter "Super Mario Bros. 3" --strategy observe
.\bin\R2NESV2-Tester.exe --rom-dir .\roms --output .\build\report --jobs 4
```

| Opção | Padrão | Efeito |
| --- | --- | --- |
| `--rom-dir` | Pasta de ROMs acima | Seleciona a origem |
| `--output` | `output` dentro da origem | Define a pasta dos HTMLs e cria `images` dentro dela |
| `--filter` | Todos | Procura um trecho no nome do arquivo externo |
| `--limit` | Todos | Limita o lote após a filtragem |
| `--seconds` | 90 | De 1 a 600 segundos emulados por arquivo |
| `--jobs` | 3 | De 1 a 16 jogos simultâneos |
| `--strategy` | `auto` | Aceita `auto`, `start`, `a`, `b` ou `observe` |

A estratégia automática usa Start, A e B e, a partir de 30 segundos, tenta avançar para a direita com ações. As três estratégias de botão único repetem o comando escolhido. Use `observe` para assistir à demonstração sem comandos.

## Leitura do relatório

Abra o HTML desde o início do lote e atualize a página para acompanhar o andamento. Para mover o relatório, mantenha os PNGs em `images` ao lado do HTML. Clique em uma imagem, use as setas para navegar pelas capturas visíveis e Esc para fechar.

O tester captura imagens de 256 × 240 pixels nos segundos 3, 10, 20, 30, 45, 60 e 90, até o limite escolhido, e sempre inclui o último segundo. Em testes curtos, preenche os maiores intervalos até obter sete capturas por jogo. Com `--seconds 10`, captura nos segundos 2, 3, 5, 7, 8, 9 e 10. Abaixo de sete segundos, captura uma vez por segundo.

- **Sem alertas** indica que as sondagens não encontraram sinais de problema. Verifique as capturas para avaliar a jogabilidade.
- **Revisar** aponta tela preta ou estática, possível loop da CPU, ausência de áudio ou resposta visual inconclusiva. Uma sondagem compara um segundo com e sem comandos a partir do mesmo estado. Menus e cenas silenciosas podem produzir alertas.
- **Falhas** reúne problemas de leitura, carregamento, execução e captura. Os filtros de mapper e placa UNIF mostram subconjuntos dessas falhas.

Expanda **Resultados por mapper** e clique no mapper desejado para ver seus jogos. O filtro **Mapper ausente** usa a decisão do carregador após as correções por CRC. Uma configuração de memória rejeitada em um mapper existente fica fora desse filtro. Os números de mapper NES 2.0 incluem os 12 bits e o submapper aparece em separado. Se o nome for desconhecido, o relatório preserva o número.

O filtro **Placa UNIF sem suporte** identifica a placa pelo campo MAPR. Quando há equivalência conhecida, o relatório também indica o número correspondente. O carregador pode aceitar o mapper em iNES e ainda rejeitar a placa em UNIF. O catálogo local segue a [lista de mappers](https://www.nesdev.org/wiki/List_of_mappers) e a [tabela de equivalências UNIF](https://www.nesdev.org/wiki/UNIF_to_NES_2.0_Mapping) da NESdev. A execução funciona offline.

Os FPS medem o tempo da execução principal, incluindo a produção de áudio. O teste exclui a cópia neutra, os PNGs e a escrita do relatório dessa medição. Use `--jobs 1` para reduzir a concorrência ao comparar desempenho. O Tester usa PAL quando o cabeçalho informa PAL no byte 9 de iNES ou no byte 12 de NES 2.0. Nos demais casos usa NTSC.

O processo retorna sucesso quando conclui o lote, mesmo com falhas individuais. Erros de argumentos, pasta vazia ou impossibilidade de gravar o relatório retornam erro.
