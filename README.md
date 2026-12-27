# Craftknight-Reforged

Port nativo para PC de **Summon Night: Swordcraft Story 2** (GBA, versão USA)
por recompilação estática: o código ARM do cartucho é traduzido para C++ e
compilado junto com um runtime que implementa o hardware do GBA
([gbarecomp](https://github.com/RetroPortingToolKit/gbarecomp)).

**Este repositório não contém a ROM nem código gerado a partir dela.** Você
precisa do seu próprio dump (SHA-1 `cbc4382b1fff2e1b2d3112ae8fbf290aec662121`).
Não é necessário BIOS.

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

## Planejado (ainda não existe)

Widescreen 16:9, interface em HD, modo difícil, modo desafio e suporte a
dublagem. Cada um exige engenharia reversa específica deste jogo.

## Estrutura

| Arquivo | Para quê |
|---|---|
| `game.toml` | Endereços de funções e rotinas copiadas para a RAM |
| `tools/find_pointer_funcs.py` | Acha funções chamadas só por tabelas de ponteiros |
| `build.sh`, `BUILD-WINDOWS.bat` | Compilação |
| `patches/` | Correção no motor (CpuSet com ponteiro desalinhado) |
| `src/main.cpp` | Identificação do jogo para o runtime |

## Licenças

O motor `gbarecomp` usa a PolyForm Noncommercial 1.0.0 (com
[permissões adicionais](https://github.com/RetroPortingToolKit/gbarecomp/blob/main/PERMISSIONS.md)):
uso não comercial. `recomp-ui` é MIT. O jogo pertence aos seus donos
(Banpresto / Flight-Plan); este projeto não é afiliado a eles.
