# Craftknight-Reforged

Port nativo para PC de **Summon Night: Swordcraft Story 2** (GBA, versão USA)
por recompilação estática: o código ARM do cartucho é traduzido para C++ e
compilado junto com um runtime que implementa o hardware do GBA
([gbarecomp](https://github.com/RetroPortingToolKit/gbarecomp)).

**Este repositório não contém a ROM nem código gerado a partir dela.** Você
precisa do seu próprio dump (SHA-1 `cbc4382b1fff2e1b2d3112ae8fbf290aec662121`).
Não é necessário BIOS.

## Apresentação HD e escala correta

O pacote **Craftknight HD Presentation 1.1.0** ativa o **xBR (4x)** por padrão
em instalações novas, com **ScaleFX (3x)** como alternativa e a possibilidade
de desligar o filtro em **Mods → Graphics → HD Pixel Upscaling**.

- **xBR (4x):** produz uma imagem de apresentação quatro vezes maior, suavizando
  as bordas dos sprites e dos cenários.
- **ScaleFX (3x):** alternativa com resultado visual diferente.
- O filtro atua na imagem final apresentada pelo programa; não modifica a ROM,
  os dados do jogo, colisões, lógica, salvamentos ou assets originais.
- A janela mantém a proporção da imagem. Em telas com outra proporção, o jogo
  usa barras laterais ou superiores/inferiores em vez de esticar personagens.

O filtro melhora a apresentação em monitores HD, mas não cria detalhes que não
existem nos recursos originais do GBA. A imagem lógica continua em 240x160; a
opção 16:9 amplia para 284x160 somente nas cenas de exploração validadas.

Veja **[docs/HD_REMASTER.md](docs/HD_REMASTER.md)** para as regras de escala,
adaptação por tipo de cena e critérios de validação.

### Modernização de menus

A modernização completa dos menus será feita com os tiles, sprites, paletas,
fontes e elementos originais do jogo, extraídos localmente da ROM validada.
O objetivo é reorganizá-los para PC com navegação por mouse, teclado e controle,
sem mudar a lógica do jogo ou os dados do salvamento.

A auditoria tem três partes: scanner LZ77, pré-visualização de tiles em
4bpp/8bpp e captura do estado gráfico ao vivo pelo TCP de diagnóstico do runtime.
Os recursos decodificados, imagens de contato, capturas VRAM/paleta/OAM e
screenshots ficam em `build/`, nunca no Git. Os blocos candidatos ainda não
são considerados assets de menu até serem correlacionados com uma captura real.

Instale a dependência opcional de pré-visualização e rode a auditoria:

```sh
python -m pip install -r requirements-asset-audit.txt
python -m unittest discover -s tests -v
python tools/scan_gba_graphics.py caminho/para/SummonNight2.gba --out build/asset-audit --extract
python tools/render_gba_tile_atlas.py --index build/asset-audit/index.json --blocks build/asset-audit/blocks --out build/asset-audit/previews
```

O CMake oferece os alvos opcionais `CraftknightAssetAudit`,
`CraftknightAssetPreview` e `CraftknightAssetToolTests`; nenhum roda na
compilação normal.

Para mapear uma tela real, inicie o jogo com o servidor TCP de diagnóstico
habilitado (`debug.ini`, padrão `127.0.0.1:19842`), abra o menu que deseja
documentar e capture seu estado:

```sh
python tools/capture_gba_ui_state.py --label inventory
python tools/capture_gba_ui_state.py --label forge --include-ewram
python tools/render_gba_ui_capture.py build/ui-captures/inventory.json
```

A ferramenta salva screenshot, VRAM, paletas, OAM e registradores de vídeo em
`build/ui-captures/`. O renderer produz imagens separadas dos fundos de texto
e dos sprites não afins, usando a paleta original capturada. A composição
completa ainda requer os casos afins, janelas, mistura e prioridade exata.
Capture cada tela e seus estados de seleção; não envie esses arquivos ao
repositório.

### O que ainda não foi ativado

- **Menus PC redesenhados:** o redesenho visual ainda não foi feito. Já há
  controle por mouse (veja abaixo).
- Recursos que não combinam com o jogo — como Nuzlocke, estádios de batalha
  Pokémon ou modos de dificuldade próprios de Pokémon — não fazem parte deste port.

## Tela 16:9

Opção em **Mods → Graphics → Widescreen 16:9**, desligada por padrão. Nas cenas
de exploração o campo de visão vai de 240 para 284 pixels, com o cenário lido do
mapa completo do próprio jogo (nada é esticado). Combates, menus e abertura
ficam com barras pretas. Personagens fora da área original podem surgir só
quando entram nela. Testado apenas na primeira área, até o primeiro combate.

Notas de engenharia reversa: registros das camadas em `0x03002990`, `0x34` bytes
por fundo: `+0x00` flags, `+0x04` largura/altura do mapa, `+0x08` câmera,
`+0x1C` mapa completo, `+0x20` cópia do anel, `+0x24` endereço na VRAM.

## Modo difícil

Opção em **Mods → Gameplay → Hard Mode**, desligada por padrão. A ROM não é alterada.

| Nível | Dano que você recebe | Dano que os inimigos recebem |
|---|---|---|
| Hard | 150% | 75% |
| Very hard | 200% | 60% |

Testado no primeiro combate. Chefes e golpes especiais ainda não foram testados.
Os números de dano mostrados pelo jogo podem não refletir o ajuste.

Notas de engenharia reversa: `0x08036C30` aplica dano (`r0` = combatente,
`r1` = dano); vida atual em `+0xB0`, máxima em `+0xB4`; o jogador é o
combatente em `*(0x03006808) + 0x55C`, e os demais seguem a cada `0x32C` bytes.

## Mouse nos menus

Ligado por padrão (**Mods → Controls**). Apontar para um item move o cursor do
jogo, o botão esquerdo confirma, o direito volta e a roda sobe ou desce. Fora de
listas (diálogos), o botão esquerdo equivale a A. Com uma lista aberta, clicar
fora dos itens não faz nada. Testado no menu COMMAND, em Equipment e em Status;
loja, forja, combate e tela de nome ainda não foram testados.

Notas de engenharia reversa: registros das listas em `0x03003190`, `0x18C`
bytes cada: `+0x00` estado (3 = aceita entrada), `+0x02/+0x03` posição em
tiles, `+0x07` linhas visíveis, `+0x0A` primeiro item mostrado, `+0x0C` linha do
cursor, `+0x154` total de itens.

## Compilar no Windows

1. Baixe o projeto com `git clone` (o "Download ZIP" do GitHub não serve,
   porque não traz os submódulos).
2. Arraste a sua ROM para cima de `BUILD-WINDOWS.bat`.
3. O executável sai em `build\CraftknightReforged.exe`.

O script instala o MSYS2 (via `winget`) e as ferramentas, se preciso. Ele
**ainda não foi testado em um Windows real**.

## Compilar no Linux

Instale git, cmake, ninja, um compilador C++20, python3, zlib e o SDL2 de
desenvolvimento (`libsdl2-dev`), depois rode `./build.sh sua_rom.gba`.

## Sem interpretador

A compilação padrão não interpreta código do jogo: tudo é convertido antes.
Se o conversor tiver deixado alguma função de fora, o jogo **para** e informa o
endereço, em vez de continuar interpretando. Há autosave a cada 60 s.
Para compilar com o interpretador como reserva: `INTERPRETER=1 ./build.sh`.

## Recursos de PC

Vêm do motor e estão ligados: menu dentro do jogo, avanço rápido (até 10x),
rebobinar (30 s), estados salvos, autosave, tela cheia, janela redimensionável,
escala inteira, scanlines e suporte a controle. Só a inicialização e o jogo em
si foram testados; o menu e esses recursos ainda não.

## Controles (teclado)

| GBA / função | Tecla |
|---|---|
| Direcional | Setas |
| A / B | X / Z |
| L / R | C / V |
| Start / Select | Enter / Shift direito |
| Menu do jogo | Esc |
| Avanço rápido (segurar) | Tab |
| Pausa | Shift+P |
| Tela cheia | Alt+Enter |
| Carregar / salvar estado | F1–F9 / Shift+F1–F9 |

## Estado atual

Testado com entradas automáticas, em Linux sem tela física, na compilação sem
interpretador: logos, título, nome, diálogos, exploração e o primeiro combate
até a tela de recompensa.

Ainda não testado: forja, salvar/carregar dentro do jogo, áudio ouvido por uma
pessoa, Windows e o restante da campanha.

## Auditoria de assets

A auditoria da ROM USA confirmou SHA-1 e CRC32. O scanner encontrou 2.810
candidatos LZ77; 722 têm tamanho alinhado a tiles 4bpp e 139 também alinham a
tiles 8bpp na faixa de tamanhos usada para triagem. Esses números são filtros
estruturais, não uma identificação de 861 imagens nem de assets de menu. O
mapeamento final depende de capturas ao vivo de VRAM, paletas, OAM e tela.
## Estrutura

| Arquivo | Para quê |
|---|---|
| `game.toml` | Endereços de funções e rotinas copiadas para a RAM |
| `tools/find_pointer_funcs.py` | Acha funções chamadas só por tabelas de ponteiros |
| `tools/scan_gba_graphics.py` | Indexa recursos LZ77 da ROM local |
| `tools/render_gba_tile_atlas.py` | Gera folhas locais de tiles 4bpp/8bpp |
| `tools/capture_gba_ui_state.py` | Captura tela, VRAM, paletas, OAM e IO por TCP |
| `tools/render_gba_ui_capture.py` | Reconstrói BGs de texto e sprites OBJ de uma captura |
| `docs/MENU_ASSET_MAP.csv` | Inventário dos menus e campos para mapear cada asset |
| `docs/PC_MENU_REDESIGN.md` | Escopo, pipeline e critérios dos menus PC |
| `tests/` | Testes do scanner, captura TCP e renderização de BG/OBJ |
| `build.sh`, `BUILD-WINDOWS.bat` | Compilação |
| `patches/` | Correção no motor (CpuSet com ponteiro desalinhado) |
| `src/main.cpp` | Identificação do jogo e configuração do runtime |
| `src/hard_mode.cpp` | Modo difícil |
| `src/widescreen.cpp` | Tela 16:9 |
| `src/mouse_menu.cpp` | Mouse nos menus |
| `mods/preloaded/` | Pacote declarativo de melhorias visuais opcionais |

## Licenças

O motor `gbarecomp` usa a PolyForm Noncommercial 1.0.0 (com
[permissões adicionais](https://github.com/RetroPortingToolKit/gbarecomp/blob/main/PERMISSIONS.md)):
uso não comercial. `recomp-ui` é MIT. O jogo pertence aos seus donos
(Banpresto / Flight-Plan); este projeto não é afiliado a eles.
