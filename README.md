# Craftknight-Reforged

Port nativo para PC de **Summon Night: Swordcraft Story 2** (GBA, versão USA)
por recompilação estática: o código ARM do cartucho é traduzido para C++ e
compilado junto com um runtime que implementa o hardware do GBA
([gbarecomp](https://github.com/RetroPortingToolKit/gbarecomp)).

**Este repositório não contém a ROM nem código gerado a partir dela.** Você
precisa do seu próprio dump (SHA-1 `cbc4382b1fff2e1b2d3112ae8fbf290aec662121`).
Não é necessário BIOS.

## Melhorias visuais

O port inclui uma opção de suavização de pixel art, instalada como recurso
opcional no launcher em **Mods → Graphics → Pixel Smoothing**:

- **xBR (4x):** suaviza contornos de sprites e elementos pixelados.
- **ScaleFX (3x):** oferece uma segunda opção de suavização, com resultado visual diferente.
- A opção vem desativada por padrão. A escolha é salva no estado de Mods.
- Os filtros atuam somente na imagem apresentada pelo programa; não alteram a
  ROM, os dados do jogo, colisões, lógica ou arquivos de origem.

Esses filtros são um tratamento de apresentação, não uma recriação de arte em
alta definição. A resolução original dos recursos do GBA permanece a mesma.

### O que ainda não foi ativado

- **Widescreen 16:9 real:** o runtime tem infraestrutura para isso, mas Swordcraft
  Story 2 ainda precisa de provedores próprios para preencher as áreas laterais
  com cenário válido e manter sprites, transições e HUD corretos. A opção fica
  oculta até essas telas serem verificadas. Esticar a imagem ou preencher as
  laterais com conteúdo incorreto não será tratado como widescreen concluído.
- **Interface interna em HD:** os menus e diálogos do jogo ainda usam os recursos
  originais. A interface do launcher é nativa, mas não substitui a UI interna.
- Recursos que não combinam com o jogo — como Nuzlocke, estádios de batalha
  Pokémon ou modos de dificuldade próprios de Pokémon — não fazem parte deste port.

## Compilar no Windows

1. Instale o [MSYS2](https://www.msys2.org/) e abra o terminal **MSYS2 MINGW64**.
2. Instale as ferramentas:
   ```sh
   pacman -S --needed git mingw-w64-x86_64-toolchain mingw-w64-x86_64-cmake \
       mingw-w64-x86_64-ninja mingw-w64-x86_64-SDL2 mingw-w64-x86_64-python
   ```
3. Clone e compile:
   ```sh
   git clone https://github.com/CarlosCosta07-s/Craftknight-Reforged.git
   cd Craftknight-Reforged
   ./build.sh "/c/caminho/para/sua_rom.gba"
   ```

## Compilar no Linux

Instale git, cmake, ninja, um compilador C++20, python3 e o SDL2 de
desenvolvimento (`libsdl2-dev`), depois rode `./build.sh sua_rom.gba`.

## Controles (teclado)

| GBA | Tecla |
|---|---|
| Direcional | Setas |
| A / B | X / Z |
| L / R | C / V |
| Start / Select | Enter / Shift direito |
| Carregar / salvar estado | F1–F9 / Shift+F1–F9 |
| Sair | Esc |

Controles (gamepad) também funcionam e podem ser remapeados no launcher.

## Estado atual

Testado com entradas automáticas, em Linux sem tela física:

- Logos, tela de título, entrada de nome, diálogos, exploração e menu funcionam.
- Nos trechos testados, 100% das instruções rodaram como código nativo.

Ainda não testado: combates, forja, salvar/carregar dentro do jogo, áudio
ouvido por uma pessoa, a compilação no Windows e o jogo completo. Os novos
filtros visuais também precisam de validação em uma sessão gráfica real.

## Estrutura

| Arquivo | Para quê |
|---|---|
| `game.toml` | Endereços de funções e rotinas copiadas para a RAM |
| `tools/find_pointer_funcs.py` | Acha funções chamadas só por tabelas de ponteiros |
| `patches/` | Correção no motor (CpuSet com ponteiro desalinhado) |
| `src/main.cpp` | Identificação do jogo e configuração do runtime |
| `mods/preloaded/` | Pacote declarativo de melhorias visuais opcionais |

## Licenças

O motor `gbarecomp` usa a PolyForm Noncommercial 1.0.0 (com
[permissões adicionais](https://github.com/RetroPortingToolKit/gbarecomp/blob/main/PERMISSIONS.md)):
uso não comercial. `recomp-ui` é MIT. O jogo pertence aos seus donos
(Banpresto / Flight-Plan); este projeto não é afiliado a eles.
