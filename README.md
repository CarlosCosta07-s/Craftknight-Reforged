# Craftknight-Reforged

Port nativo para PC de **Summon Night: Swordcraft Story 2** (GBA, versão USA)
por recompilação estática: o código ARM do cartucho é traduzido para C++ e
compilado junto com um runtime que implementa o hardware do GBA
([gbarecomp](https://github.com/RetroPortingToolKit/gbarecomp)).

**Este repositório não contém a ROM nem código gerado a partir dela.** Você
precisa do seu próprio dump (SHA-1 `cbc4382b1fff2e1b2d3112ae8fbf290aec662121`).
Não é necessário BIOS.

## Mods da comunidade

Pacotes comunitários são opcionais e separados dos recursos nativos do port.
Durante o jogo, abra **COMMAND → Community Mods** e use **Import ZIP**
(ou pressione **I**) para instalar pacotes `.zip` diretamente. Também é possível
instalá-los pela página **Mods** do launcher antes de iniciar o jogo. O menu do
jogo permite consultar, ativar/desativar, configurar opções booleanas/de escolha/
numéricas, aplicar e remover pacotes. As opções nativas de PC continuam em
**COMMAND → Options** e nunca dependem de mods.

A ferramenta `tools/build_community_mod.py` cria pacotes ZIP validados. Nesta
primeira versão, o empacotador aceita mods de cheats CodeBreaker Advance e
documentação do pacote. Substituição de sprites, áudio e tabelas ainda depende
de adaptadores de recursos que serão adicionados ao runtime. A ferramenta
`tools/encode_gba_sprite.py` já prepara PNGs em dados OBJ 4bpp/8bpp
(`.gbaobj`), mas esse formato é apenas uma etapa técnica offline: ainda não é
carregado pelo jogo nem aceito nos pacotes comunitários. Veja
**[docs/COMMUNITY_MODS.md](docs/COMMUNITY_MODS.md)** e
**[docs/GBA_OBJ_ASSET_FORMAT.md](docs/GBA_OBJ_ASSET_FORMAT.md)** para o formato
e as limitações atuais.

## Apresentação HD com pixel art nítida

A apresentação pixel-perfect é parte do executável nativo do port. A
ampliação usa amostragem pelo pixel mais próximo (*nearest-neighbor*), mantendo
as bordas dos pixels nítidas sem misturar as cores vizinhas.

- **Escala inteira:** ligada por padrão. Em janela, usa o maior múltiplo
  inteiro que cabe; em tela cheia, mantém a amostragem nearest-neighbor e
  preenche a área do monitor.
- **Filtro linear:** desligado por padrão; pixels vizinhos não são misturados.
- **Widescreen:** ligado por padrão e controlado em **Options → Video & Audio
  → Aspect ratio**. Nas cenas de exploração com mapas validados, a área lógica
  284x160 tem proporção 16:9.

Em tela cheia 16:9, a área de apresentação não deixa bordas externas. Quando
uma cena não possui margens de mapa verificadas e permanece em 240x160, o
fallback horizontal ocupa o monitor com nearest-neighbor, mas os pixels ficam
mais largos que altos. Para pixels geometricamente quadrados, use o campo
284x160 validado. Em janela, a escala inteira estrita continua preservando os
blocos quadrados e pode deixar espaço livre ao redor.

O renderer não redesenha os recursos do GBA nem inventa detalhes que não
existem na arte original. A ROM, lógica, colisões e salvamentos permanecem
inalterados. As preferências do port são gravadas em
`craftknight-settings.ini`, separadas do save do jogo.

Veja **[docs/HD_REMASTER.md](docs/HD_REMASTER.md)** para os critérios e limites
da apresentação pixel-perfect.

## Modos de jogo

O port terá dois modos independentes:

- **Original Mode:** o port atual, preservado como modo estável e padrão. Continua sendo a experiência disponível mesmo que o remaster experimental não esteja pronto.
- **Experimental Remaster Mode:** experiência alternativa 2.5D com cenários 3D, personagens em pixel art nítida, câmera widescreen, iluminação e sombras dinâmicas e interface baseada na identidade de Summon Night.

Os modos são **dois executáveis independentes**, não uma alternância gráfica dentro do mesmo processo:

- `CraftknightReforged`: executável estável Original Mode. Não compila nem inicializa módulos do remaster.
- `CraftknightRemaster`: executável experimental separado, compilado sob demanda. Usa a mesma configuração do jogo e o mesmo código de gameplay, mas possui seu próprio ponto de entrada e inclui o host de apresentação 2.5D.

Os dois alvos geram o código recompilado a partir do mesmo `game.toml` e da ROM local. Isso evita manter duas versões divergentes da lógica do jogo. O caminho padrão de salvamento continua associado ao arquivo ROM; qualquer caminho personalizado do launcher ainda precisa passar pelos testes de compatibilidade entre os executáveis.

O remaster é opt-in e não participa da compilação padrão. Para gerar o executável experimental em uma configuração de desenvolvimento:

```sh
cmake -S . -B build/remaster-app -DCMAKE_BUILD_TYPE=Release -DGBARECOMP_ROM=/path/to/your/SummonNight2.gba -DCRAFTKNIGHT_BUILD_EXPERIMENTAL_REMASTER_APP=ON
cmake --build build/remaster-app --target CraftknightRemaster --parallel
```

No MSYS2/Windows, também existe o arquivo `BUILD-REMASTER-WINDOWS.bat`: arraste sua ROM USA para ele. Para Linux ou MSYS2, `BUILD_REMASTER=only ./build.sh caminho/para/SummonNight2.gba` constrói somente o executável experimental; `BUILD_REMASTER=both ./build.sh caminho/para/SummonNight2.gba` compila os dois executáveis independentes em uma única configuração. Sem essa variável, `build.sh` continua construindo somente `CraftknightReforged`.

A opção fica desligada por padrão. O launcher ainda não oferece um seletor entre os dois executáveis; isso só será adicionado depois da validação de inicialização, renderização, fallback e compatibilidade dos saves. Se o remaster falhar, o executável Original Mode continua independente e disponível. Dentro do executável experimental, cenas sem reconstrução válida continuam mostrando o framebuffer original.

Consulte **[docs/MODES_AND_ISOLATION.md](docs/MODES_AND_ISOLATION.md)** e **[docs/GRAPHICS_REMASTER.md](docs/GRAPHICS_REMASTER.md)** para as regras de separação e a direção gráfica.

O inventário estrutural da ROM USA validada está documentado em **[docs/ROM_ASSET_AUDIT.md](docs/ROM_ASSET_AUDIT.md)**. Ele registra os contêineres gráficos encontrados sem publicar ROM ou imagens extraídas.

**Regra obrigatória de arte:** todo elemento visual do remaster — sprites,
cenários, texturas, fontes, ícones, interface, padrões e decoração — deve vir
exclusivamente de Summon Night: Swordcraft Story 2. Não serão usados assets de
Eastward, de outros jogos, de bancos externos, modelos baixados, pacotes de
textura ou arte substituta gerada por IA. Eastward é referência apenas para
técnicas. Geometria nova reconstrói formas confirmadas nas capturas/mapas do
jogo; bump maps e máscaras são derivados de texturas originais identificadas.
O validador de procedência abaixo é obrigatório para cada cena.

A base experimental evolui para um pipeline 3D com perspectiva 2D,
inspirado nas técnicas de produção descritas pela equipe de Eastward:
assets de cenário separados em camadas naturais, geometria própria, albedo em
pixel art e bump/normal maps pintados para responder à iluminação. A câmera e
a lógica visual de cada tipo de cena continuam seguindo Summon Night. Os
personagens permanecem texturas RGBA em planos 3D, com UV, alpha, flips,
âncora nos pés e amostragem nearest-neighbor.

O módulo `surface_shading.*` está integrado ao rasterizador CPU das
malhas: cada triângulo seleciona um material, interpola UVs e sampleia albedo/
normal maps em nearest-neighbor, aplicando luz direcional/local, emissão e
neblina. Sprites ficam em uma passagem separada, sem receber essas alterações
de cor. O fluxo de captura também registra BGs e sprites OBJ originais em um
manifesto com hashes do screenshot, VRAM, paleta, OAM, IO e metadados de
renderização. O rasterizador CPU também recorta triângulos de cenário contra o plano próximo
da câmera antes da projeção, preservando as partes visíveis de paredes e
terreno que atravessam o limite de profundidade. Sprites continuam em uma
passagem separada, com planos voltados para a câmera. O backend ainda não está
integrado à janela do jogo e não possui renderer GPU deferred. A última validação completa passou com 9 suítes CTest e
111 testes Python (commit `01cfa4f`). Isso valida o renderer CPU, os pacotes
de textura/tilemap, a montagem calibrada de cenas e a comparação de capturas;
ainda não valida uma cena executando na janela do jogo.
Veja **[docs/EASTWARD_TECHNICAL_ADAPTATION.md](docs/EASTWARD_TECHNICAL_ADAPTATION.md)**.

Cada cena remasterizada deverá passar pelo validador de procedência antes de
ser carregada:

```sh
python tools/validate_remaster_asset_manifest.py build/remaster-scenes/town/manifest.json
python -m unittest discover -s tests -p 'test_validate_remaster_asset_manifest.py' -v
```

O manifesto exige capturas originais, hashes, texturas derivadas com seus pais
identificados e geometria reconstruída a partir dessas fontes. Veja o contrato
em **[docs/EASTWARD_TECHNICAL_ADAPTATION.md](docs/EASTWARD_TECHNICAL_ADAPTATION.md)**.

Mapas de altura e normais podem ser derivados de uma textura albedo original já
registrada no manifesto. O processo não usa arte externa: calcula luminância e
gradientes Sobel dos próprios pixels, preservando a resolução e a transparência.

```sh
python tools/derive_remaster_surface_maps.py build/remaster-scenes/town/manifest.json --source-asset house_wall_albedo --material-id house_wall --normal-strength 1.6
python tools/validate_remaster_asset_manifest.py build/remaster-scenes/town/manifest.json
```

A ferramenta adiciona os mapas derivados e seus hashes ao manifesto, liga-os
ao material indicado e mantém todos os arquivos em `build/`. O modo padrão
estima altura pela luminância. Para sprites ou elementos com transparência,
`--height-source alpha_silhouette` cria um chanfro raso usando apenas a máscara
alpha original; `--alpha-depth-pixels 4` controla a profundidade em texels.
Esse modo ignora as cores internas e não altera o albedo, mas também não
reconstrói volume real: é somente um perfil de borda derivado da silhueta.
Ambos os métodos devem ser revisados por asset contra a arte original antes
de serem aprovados.

Para compilar e testar o núcleo isolado, sem SDL ou dependência do motor (o blockout sintético é somente depuração e não representa a arte final):

```sh
cmake -S src/remaster -B build/remaster-prototype -DCMAKE_BUILD_TYPE=Release
cmake --build build/remaster-prototype --target CraftknightRemasterPrototypeCheck
```

No CMake principal, o alvo também pode ser ativado com
`-DCRAFTKNIGHT_BUILD_EXPERIMENTAL_REMASTER_RENDERER=ON`; a opção é OFF por
padrão e o protótipo não é vinculado ao executável estável. Consulte
**[docs/RENDERER_PROTOTYPE.md](docs/RENDERER_PROTOTYPE.md)**, o roteiro de
captura da primeira área em **[docs/REMSTER_FIRST_SLICE.md](docs/REMSTER_FIRST_SLICE.md)**
e a pesquisa de integração gráfica em **[docs/RENDER_BACKEND_RESEARCH.md](docs/RENDER_BACKEND_RESEARCH.md)**.


### Launcher para PC

A janela inicial está sendo reformulada como uma página do jogo, com fundo preto/grafite, azul para seleção e navegação e verde para a ação principal. A primeira etapa usa uma composição responsiva: capa e informações do jogo à esquerda; controle do jogador e painéis disponíveis à direita. Em janelas menores, o launcher mantém o layout compartilhado original.

A composição é gerada a partir do renderer da versão fixada de `recomp-ui`; o submódulo não é alterado no checkout. O launcher cuida da identificação/seleção da ROM, configuração do controle, preferências gerais de inicialização e início do jogo. A página **Mods** é separada e destinada exclusivamente a pacotes criados pela comunidade, distribuídos como arquivos ZIP com manifesto TOML. As opções nativas de gameplay, widescreen, dificuldade e navegação por mouse continuam controladas dentro do próprio jogo — nunca dependem de mods.

Consulte **[docs/LAUNCHER_REDESIGN.md](docs/LAUNCHER_REDESIGN.md)**. A capa pode ser colocada localmente em `assets/launcher/SummonNight2_BoxArt.tga`; ela não é incluída no repositório público.

### Modernização de menus

A modernização completa dos menus será parte do executável nativo e será feita
com tiles, sprites, paletas, fontes e elementos originais do jogo, extraídos
localmente da ROM validada.

**Exceção autorizada:** os menus PC (COMMAND e Options) usam a fonte
[Jersey 15](third_party/jersey15/OFL.txt) (SIL Open Font License), por decisão do
dono do projeto. Molduras, fundos, sprites e cursor continuam vindo do jogo. A
exceção vale só para o texto desses menus, não para o remaster.
O objetivo é reorganizá-los para PC com navegação por mouse, teclado e controle,
sem mudar a lógica do jogo ou os dados do salvamento. COMMAND, Options,
widescreen, dificuldade e navegação por mouse são recursos compilados no port:
não exigem pacote, mod ou plugin instalado. A página Mods instala apenas
conteúdo comunitário compatível; ela não ativa nem substitui esses recursos
nativos. Consulte **[docs/COMMUNITY_MODS.md](docs/COMMUNITY_MODS.md)** e use
`tools/build_community_mod.py` para validar e empacotar mods da comunidade.

A auditoria agora reconhece os contêineres SC4/SC8 (dados de tela) e
CG4/CG8 (tiles e paletas BGR555), valida cabeçalhos, tamanhos e limites e
extrai hipóteses de layout para mapas de tiles 8×8. O visualizador usa a área
de tiles e as paletas reais dos contêineres CG4/CG8, em vez de tratar cabeçalhos
e paletas como pixels. Para CG4, `--palette-bank` escolhe o banco a visualizar.
A ferramenta de correlação usa uma captura real para exigir correspondência
exata no endereço de mapa e nos blocos de caracteres/paleta indicados pelos
registradores BG ativos. Ela também cruza tiles CG com a região OBJ da VRAM e
as entradas OAM regulares, incluindo bancos de paleta e mapeamento 1D/2D.
O resultado é uma lista de candidatos, não uma declaração definitiva de
ownership. A ferramenta de prévia composta renderiza um par SC/CG somente
quando ele aparece no relatório de captura e valida as referências de tile e
paleta; affine OBJ, composição completa da cena e relações de animação ainda
exigem revisão.

Os recursos decodificados, imagens de contato, capturas VRAM/paleta/OAM e
screenshots ficam em `build/`, nunca no Git. Consulte
**[docs/GBA_RESOURCE_FORMATS.md](docs/GBA_RESOURCE_FORMATS.md)** para a leitura
dos contêineres e os limites atuais.

Instale a dependência opcional de pré-visualização e rode a auditoria:

```sh
python -m pip install -r requirements-asset-audit.txt
python -m unittest discover -s tests -v
python tools/scan_gba_graphics.py caminho/para/SummonNight2.gba --out build/asset-audit --extract
python tools/render_gba_tile_atlas.py --index build/asset-audit/index.json --blocks build/asset-audit/blocks --out build/asset-audit/previews --mode both --palette-bank 0
python tools/capture_gba_ui_state.py --label title-screen
python tools/match_gba_graphics_capture.py --index build/asset-audit/index.json --blocks build/asset-audit/blocks --capture build/ui-captures --out build/asset-audit/title-screen-matches.json
# Choose the SC offset, CG offset and BG number from the match report.
python tools/render_gba_resource_pair.py --index build/asset-audit/index.json --blocks build/asset-audit/blocks --matches build/asset-audit/title-screen-matches.json --screen-rom-offset 0x... --graphics-rom-offset 0x... --bg 0 --out build/asset-audit/title-screen-pair.png
```

O CMake oferece os alvos opcionais `CraftknightAssetAudit`,
`CraftknightAssetPreview` e `CraftknightAssetToolTests`; nenhum roda na
compilação normal. O subprojeto experimental também tem o teste
`CraftknightGbaSpriteCatalogTests`, executado junto do alvo
`CraftknightRemasterPrototypeCheck`.

Para mapear uma tela real, inicie o jogo com o servidor TCP de diagnóstico
habilitado (`debug.ini`, padrão `127.0.0.1:19842`), abra o menu que deseja
documentar e capture seu estado:

```sh
python tools/capture_gba_ui_state.py --label town-player-idle --include-ewram
python tools/capture_gba_animation_sequence.py --label town-player-walk --frames 8 --interval-ms 250
python tools/render_gba_ui_capture.py build/ui-captures/town-player-idle.json --export-obj-catalog --export-bg-tiles
python tools/build_remaster_capture_manifest.py \
  --capture build/ui-captures/town-player-idle.json \
  --render build/ui-captures/town-player-idle-rendered/town-player-idle.render.json \
  --rom /path/to/your/SummonNight2.gba \
  --out build/remaster-scenes/town-player-idle/manifest.json
python tools/pack_remaster_textures.py \
  build/remaster-scenes/town-player-idle/manifest.json \
  --out build/remaster-scenes/town-player-idle/textures.snrtx \
  --tilemap-out build/remaster-scenes/town-player-idle/tilemaps.sntm

cmake -S src/remaster -B build/remaster-preview -DCMAKE_BUILD_TYPE=Release
cmake --build build/remaster-preview --target CraftknightRemasterScenePreview
```

A ferramenta salva screenshot, VRAM, paletas, OAM e registradores de vídeo em
`build/ui-captures/`. Com `--export-obj-catalog`, também grava um catálogo
`.objtex` e arquivos PNG individuais não espelhados de sprites OBJ
regulares, além dos metadados OAM (posição, dimensões, prioridade, tile,
profundidade de cor e flips). O manifesto registra as camadas BG renderizadas
e cada textura OBJ com sua referência de tiles/OAM. Ele também exige hashes
dos arquivos brutos capturados, não apenas do JSON que os descreve. O argumento
`--rom` aponta para sua cópia local: a ferramenta lê apenas o arquivo para
confirmar o SHA-1 USA, nunca o copia para o projeto.
Com `--export-bg-tiles`, a ferramenta também grava cada tile BG visível
como PNG RGBA 8×8 não espelhado e registra no `.render.json` a grade da
tilemap carregada na VRAM, incluindo scroll, dimensões, banco de paleta e flips
de cada célula. Esse é o mapa de hardware presente na captura, não uma
afirmação de que todo o mapa do mundo/área foi recuperado.

A captura de sequência cria arquivos `<label>-0000`, `<label>-0001` etc. e um
`<label>.sequence.json` com a ordem, horário, duração de cada leitura e SHA-256
do screenshot, manifesto e dumps brutos de cada amostra. O intervalo é uma
pausa após terminar cada captura completa; portanto, não é uma taxa fixa nem
sincronização com os frames do GBA. São aceitas de 2 a 120 amostras, todas
dentro de `build/`. Uma falha posterior deixa o índice marcado como
`partial`, preservando a lista de amostras concluídas.

Gere as trilhas OAM em um único comando:

```sh
python tools/analyze_gba_animation_sequence.py \
  build/ui-captures/town-player-walk.sequence.json --render-missing
```

Com `--render-missing`, o analisador renderiza cada captura que ainda não
possui manifesto e textura OBJ, reutiliza diretórios de renderização completos
e recusa diretórios parciais para não sobrescrever arquivos. Ele valida hashes,
referências de captura e dimensões das texturas. Acompanha o mesmo índice OAM
em amostras consecutivas e guarda tile, paleta, posição, tamanho, prioridade e
flips por frame. A ausência de um slot quebra a trilha. Isso é continuidade de
um slot de hardware, não identificação semântica de personagem; partes com
índices OAM diferentes continuam em trilhas separadas. O relatório não inventa
frames nem estima FPS.

Empacote as trilhas elegíveis para o runtime C++:

```sh
python tools/pack_gba_animation_tracks.py \
  build/ui-captures/town-player-walk.animation-tracks.json \
  --rom /path/to/your/SummonNight2.gba \
  --out build/remaster-scenes/town-player-walk.sna \
  --frame-duration-ms 120
```

O packer exige uma sequência completa, confere novamente o SHA-1 da ROM USA,
os hashes dos manifestos, screenshots, dumps brutos, renderizações e texturas
e liga cada amostra aos metadados OAM originais. Só inclui trilhas consecutivas
de OBJ regular opaco com textura em todos os frames; trilhas sem textura
semitransparente/afim não são empacotadas. O parâmetro `--frame-duration-ms`
é uma duração de reprodução explicitamente escolhida, não uma inferência do
intervalo de captura. O formato binário local é `SNANIM01 v1` e fica em `build/`.

O leitor `src/remaster/remaster_sprite_animation.*` carrega esse pack,
seleciona a amostra por tempo decorrido e cria um `PixelSprite` usando o
`ScreenWorldMapping` calibrado da cena. A reprodução pode repetir em loop ou
manter o último frame; os pixels RGBA, flips, prioridade e índice OAM são
preservados, sem iluminação, fog, mistura entre frames ou interpolação. Essa
ponte já está testada no renderer CPU isolado, mas ainda não está conectada à
janela nem ao relógio do jogo.

Para compor um personagem a partir de vários slots OAM, declare explicitamente
os índices das trilhas e IDs estáveis dos sprites:

```cpp
RemasterSpriteAnimationActorDefinition actor;
actor.actor_id = 1;
actor.parts = {{0, 1001}, {1, 1002}}; // track_index, sprite_id

RemasterSpriteAnimationActorPose pose;
if (update_remaster_sprite_animation_actor(
        animation_catalog, actor, elapsed_ms, true,
        scene_mapping, &pose, &error)) {
    apply_remaster_sprite_animation_actor_pose(&scene, pose, &error);
}
```

O controlador atualiza todos os slots com o mesmo relógio e só aceita trilhas
com a mesma faixa de frames de origem e as mesmas durações por amostra. Ele
não deduz quais slots formam um personagem: essa associação deve vir de uma
captura e perfil verificados.

Para alternar entre estados do mesmo ator, crie um catálogo de clipes
identificados pelo projeto (`idle`, `walk` ou `attack`). Cada clipe
aponta para seu próprio catálogo `SNANIM01`, mantém a mesma lista de IDs
estáveis das partes e declara se repete em loop. A seleção de outro clipe
reinicia sua posição; selecionar o clipe ativo com `restart=false` preserva
o tempo atual. Não há cross-fade: a troca é direta entre amostras capturadas.

Antes do loop de apresentação, chame
`prepare_remaster_sprite_animation_actor_clip_library` uma única vez e
mantenha o `RemasterSpriteAnimationActorClipLibrary` resultante. A preparação
valida os clipes e calcula suas durações; os overloads que recebem essa
biblioteca evitam revalidar toda a lista a cada quadro. Use essa API preparada
para selecionar clipes, avançar o ator e atualizar a cena CPU. As sobrecargas
que recebem diretamente um vetor permanecem disponíveis para ferramentas e
testes, mas são menos eficientes porque preparam os dados novamente.

A função `update_remaster_sprite_animation_actor_scene` reúne avanço e aplicação
na cena CPU. Ela só confirma o novo relógio quando a pose também foi aplicada
com sucesso.

A camada `remaster_gameplay_animation_bridge.*` traduz uma observação explícita
do gameplay para um clipe do personagem. O perfil associa rótulos verificados
(`idle`, `walk`, `attack` etc.) a IDs de clipes, possui um estado de fallback
e reinicia a reprodução quando a chave da cena muda. Cada observação inclui o
número de frame do jogo e `delta_ms` medido pelo chamador; frames repetidos ou
fora de ordem são recusados. A alteração do jogador e o cursor de observação
só são confirmados quando a cena CPU aceita a pose. Essa ponte não deduz estado
a partir de teclas, proximidade OAM, pixels ou endereços de RAM não verificados.

O patch versionado
`patches/0004-title-presentation-frame-observer.patch` expõe esse observador
ao port por `RunOptions::presentation_frame`. O callback recebe uma
`PresentationFrameInfo` com frame do PPU e ponteiros `const` para EWRAM,
IWRAM, IO, VRAM, OAM e paleta. Os ponteiros são emprestados e só podem ser lidos
durante a chamada; o callback não pode guardá-los, bloquear ou alterar a
memória do jogo. `presentation_restored` informa reset ou restauração de
savestate para invalidar cursores do sampler. O script `build.sh` aplica o
patch automaticamente à revisão fixada do submódulo, e o CI verifica que ele
continua aplicável.

O módulo `remaster_gameplay_memory_state.*` é o avaliador genérico
desse sampler: permite declarar regras ordenadas, cada uma com condições AND
sobre campos de 8, 16 ou 32 bits em EWRAM, IWRAM ou IO. Máscaras e offsets são
validados, leituras fora dos spans fornecidos são recusadas e um estado de
fallback é usado quando nenhuma regra corresponde. Nenhum endereço ou valor
de Swordcraft Story 2 vem preenchido como suposição.

Para encontrar candidatos a estado com a ROM USA correta, faça capturas
repetidas enquanto cada estado estiver ativo. O depurador TCP deve estar
habilitado na build; mantenha o personagem parado durante as amostras de
`idle`, andando continuamente durante `walk` e executando a mesma ação
durante `attack`. As capturas não são sincronizadas ao frame do GBA, então
use intervalos moderados e evite transições durante cada grupo:

```bash
python tools/capture_gba_animation_sequence.py --label idle --frames 6 --interval-ms 350 --include-ewram --include-iwram
python tools/capture_gba_animation_sequence.py --label walk --frames 6 --interval-ms 350 --include-ewram --include-iwram
python tools/capture_gba_animation_sequence.py --label attack --frames 6 --interval-ms 350 --include-ewram --include-iwram
```

Depois compare duas ou mais capturas por rótulo. O analisador valida a
identidade da ROM e procura valores de 8, 16 e 32 bits constantes dentro de
cada grupo e diferentes entre grupos:

```bash
python tools/analyze_gba_gameplay_state_candidates.py --sample idle=build/ui-captures/idle-0000.json --sample idle=build/ui-captures/idle-0001.json --sample walk=build/ui-captures/walk-0000.json --sample walk=build/ui-captures/walk-0001.json --sample attack=build/ui-captures/attack-0000.json --sample attack=build/ui-captures/attack-0001.json
```

O relatório `build/gameplay-state-candidates.json` inclui região, endereço,
largura e valores observados por rótulo. Ele contém apenas candidatos
correlacionados — não copia os dumps para o relatório, não altera o perfil C++
e não confirma por si só o significado do campo. As capturas brutas, imagens
e dados derivados ficam em `build/` e nunca devem ser commitados ou
redistribuídos.

A ponte de animação ainda não está ligada a um detector de movimento/ação
específico: faltam regras validadas para identificar os estados reais de
Swordcraft Story 2. O callback oferece o ponto seguro e o avaliador oferece o
mecanismo, mas a seleção automática de `idle`, `walk` ou `attack` continua
desativada até cada condição ser verificada por capturas e comportamento
observável. O remaster permanece isolado da simulação original e dos saves.


O importador C++ em `src/remaster/gba_sprite_catalog.*` lê o catálogo OBJ e
converte a âncora inferior central em posição 3D somente com uma transformação
tela→mundo calibrada para a cena. Uma escala única por texel preserva a
proporção original da textura. O catálogo estático `.snrtx` continua
representando um único instante; sequências completas de OBJ regulares são
empacotadas separadamente em `SNANIM01 v1` para o leitor
`remaster_sprite_animation.*`. OBJ semitransparentes e afins continuam fora
do runtime de animação até haver suporte fiel à mistura e transformação GBA.

O pacote `.snrtx` (formato `SNRTX001 v2`) contém pixels RGBA originais
de BG/OBJ e metadados de origem, incluindo posições OAM assinadas. O arquivo
companheiro `.sntm` (formato `SNTMAP01 v2`) guarda a tilemap BG capturada,
prioridade de camada e referências de cada célula à textura/paleta correta.
Os leitores C++ em `src/remaster/remaster_texture_catalog.*` e
`src/remaster/remaster_tilemap.*` verificam a identidade SHA-1 da ROM USA e
a consistência dessas referências. `remaster_scene_builder.*` junta as
camadas BG e sprites OBJ em uma `Scene` CPU usando os mapeamentos de mundo
calibrados da cena. A composição compara primeiro a profundidade 3D e, em
empate, aplica as prioridades GBA: OBJ à frente de BG na mesma prioridade,
menor índice OAM entre OBJ e menor índice BG entre camadas.

O leitor da tilemap também pode gerar um mesh plano alinhado à grade, mas
somente após receber origem, vetores mundo-por-tile e normal frontal
explicitamente calibrados. O mapa de tela/VRAM não determina automaticamente
a orientação nem a escala do mundo, e essa base plana não cria paredes,
telhados ou outros volumes 3D. Esses elementos ainda dependem de reconstrução
confirmada nas capturas originais. Os arquivos `.snrtx` e `.sntm` ficam em
`build/` e não são enviados ao repositório.

Para gerar uma prévia CPU, crie `build/remaster-scenes/town-player-idle/preview.cfg`
com as calibrações medidas para a cena e execute o alvo
`CraftknightRemasterScenePreview`. O arquivo deve declarar câmera, resolução,
origem/eixos do plano de tela dos sprites e, para cada `bgN.enabled=true`,
origem, eixo X/Y por tile e normal frontal. `sprite_pixel_x` e
`sprite_pixel_y` descrevem o deslocamento no chão por pixel da tela e podem
ter comprimentos diferentes devido à inclinação da câmera. Já
`sprite_texel_scale` define separadamente o tamanho quadrado de cada texel
do personagem no mundo. A ferramenta rejeita vetores colineares ou
calibração incompleta e só lê/grava arquivos em
`build/`; a saída é um `.ppm` local. Consulte
`docs/REMSTER_FIRST_SLICE.md` para o formato completo. Esse preview é
isolado do jogo e não ativa o modo remaster na janela.

Para comparar a saída com a captura original, use:

```sh
python tools/compare_remaster_preview.py \
  --reference build/ui-captures/town-player-idle.png \
  --preview build/remaster-scenes/town-player-idle/preview.ppm \
  --out build/remaster-scenes/town-player-idle/comparison.png
```

A comparação amplia a captura GBA por nearest-neighbor, preserva a proporção
e coloca as duas imagens lado a lado. Ela não estica, corta nem calcula uma
nota de semelhança artificial.

### O que ainda não foi ativado

- **Menus PC redesenhados:** só COMMAND e Options foram refeitos (veja abaixo);
  os demais têm apenas controle por mouse.
- Recursos que não combinam com o jogo — como Nuzlocke, estádios de batalha
  Pokémon ou modos de dificuldade próprios de Pokémon — não fazem parte deste port.

## Tela 16:9

**Options → Video & Audio → Aspect ratio** controla o Widescreen 16:9 nativo.
Ele vem ligado por padrão. Na exploração, quando os mapas completos passam na
validação, o campo de visão vai de 240 para 284 pixels e revela conteúdo lateral
real do jogo. Em cenas sem margem segura, o renderer mantém o conteúdo nativo;
em tela cheia a saída preenche o monitor com nearest-neighbor, o que pode
alargar pixels horizontalmente nesse fallback. A expansão ainda precisa de
validação visual em mais áreas.

Notas de engenharia reversa: registros das camadas em `0x03002990`, `0x34` bytes
por fundo: `+0x00` flags, `+0x04` largura/altura do mapa, `+0x08` câmera,
`+0x1C` mapa completo, `+0x20` cópia do anel, `+0x24` endereço na VRAM.

## Modo difícil

Opção nativa em **Options → Gameplay → Difficulty**. Normal é o padrão; Hard e
Very Hard são modos oficiais do port. A ROM não é alterada.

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

Recurso nativo do port, configurável em **COMMAND → Options → Controls**.
Apontar para um item move o cursor do jogo, o botão esquerdo confirma, o direito
volta e a roda sobe ou desce. Fora de listas (diálogos), o botão esquerdo equivale
a A. Com uma lista aberta, clicar fora dos itens não faz nada. Testado no menu
COMMAND, em Equipment e em Status; loja, forja, combate e tela de nome ainda não
foram testados.

Notas de engenharia reversa: registros das listas em `0x03003190`, `0x18C`
bytes cada: `+0x00` estado (3 = aceita entrada), `+0x02/+0x03` posição em
tiles, `+0x07` linhas visíveis, `+0x0A` primeiro item mostrado, `+0x0C` linha do
cursor, `+0x154` total de itens.

## Menu COMMAND para PC

Tela nativa obrigatória do port. Substitui o menu COMMAND do campo por uma tela
1280x720 com as dez opções e o status do personagem. Fundo, molduras, martelo e
bloco de status são copiados da imagem do próprio jogo; o texto usa Jersey 15
(veja a exceção acima). O menu do jogo continua rodando por baixo e é comandado
só pelos botões dele, sem escrever na memória. As telas internas (Equipment,
Status etc.) continuam as originais.

## Menu Options para PC

Tela nativa obrigatória do port, aberta pela opção Options no menu COMMAND.
Substitui a tela Options original por quatro abas, trocadas com `Q`/`E`, L/R
do controle ou clique:

| Aba | Conteúdo |
|---|---|
| Game | Opções originais: volumes (BGM, SE, VOICE), andar/correr, cor, brilho e restaurar |
| Video & Audio | Janela/tela cheia, 3:2 ou 16:9, escala inteira, suavização, scanlines, FPS, volume geral |
| Controls | Remapear A, B, L, R, Start e Select (teclado e controle), velocidade do avanço rápido, mouse nos menus, restaurar controles |
| Gameplay | Dificuldade (Normal, Hard, Very Hard) |

As opções da aba Game são alteradas pelos botões do próprio jogo e continuam no
salvamento dele. As do PC valem na hora e ficam em `craftknight-settings.ini`; as
teclas vão para `keybinds.ini`. Os filtros de pixel ficaram de fora porque não têm
efeito com o renderizador na placa de vídeo.

Testado no Linux em tela virtual, com teclado e mouse, logo após o primeiro
combate. **Não testados:** controle físico (inclusive remapear botões), tela cheia,
a protagonista Aera e o executável em um Windows real.

Notas de engenharia reversa: personagem em `0x02001000` (`+0x01` nível, `+0x04`
nome em Shift-JIS, `+0x1E` HP máximo, `+0x20` HP, `+0x22/+0x2C/+0x36`
ATK/DEF/AGL, `+0x4C` EXP, `+0x50` próximo nível); dinheiro em `0x02001524`;
local em `0x02001528`; fonte do jogo (1bpp) em `0x08945550` (`A`), 24 bytes por letra;
o registro da lista guarda em `+0x178` a tabela da página (`0x084FCA44` e
`0x084FCA64`); opções bloqueadas usam a paleta 1 no BG2. Tela Options: volumes
u16 em `0x02000180/82/84` (cópias em `0x03000386/88/8A`), movimento `0x020003EC`,
cor `0x020003CF`, brilho `0x020003D0`, linha do cursor `0x03000372`.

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

A auditoria da ROM USA confirmou SHA-1 e CRC32 e encontrou 2.810
candidatos LZ77. Entre eles, 774 contêineres SC4, 36 SC8, 612 CG4 e 32 CG8
passaram pelas verificações estruturais. Os 810 recursos SC têm tamanhos
compatíveis com layouts candidatos de mapa BG; os 644 recursos CG têm contagem
de tiles e limites de paleta coerentes. Isso identifica estruturas de dados,
não 1.454 sprites ou menus. O pareamento SC↔CG e o uso em cena dependem de
capturas ao vivo de VRAM, paletas, OAM e tela.
## Estrutura

| Arquivo | Para quê |
|---|---|
| `game.toml` | Endereços de funções e rotinas copiadas para a RAM |
| `tools/find_pointer_funcs.py` | Acha funções chamadas só por tabelas de ponteiros |
| `tools/scan_gba_graphics.py` | Indexa recursos LZ77 da ROM local |
| `tools/render_gba_tile_atlas.py` | Gera prévias coloridas CG4/CG8 com paleta BGR555 |
| `tools/capture_gba_ui_state.py` | Captura tela, VRAM, paletas, OAM e IO por TCP |
| `tools/match_gba_graphics_capture.py` | Correlaciona recursos SC/CG com BG, OBJ, paletas e OAM da captura |
| `tools/render_gba_resource_pair.py` | Renderiza a prévia de um par SC/CG validado pela captura |
| `tools/capture_gba_animation_sequence.py` | Captura sequências ordenadas de snapshots com hashes e índice local |
| `tools/analyze_gba_animation_sequence.py` | Valida capturas e gera trilhas de continuidade por índice OAM |
| `tools/pack_gba_animation_tracks.py` | Empacota trilhas OBJ completas para o runtime C++ de animação |
| `tools/render_gba_ui_capture.py` | Exporta tiles BG, tilemap capturada e texturas OBJ originais |
| `tools/build_remaster_capture_manifest.py` | Registra assets e hashes de evidência para uma cena remaster |
| `tools/pack_remaster_textures.py` | Empacota texturas `.snrtx` e tilemaps `.sntm` validadas |
| `tools/compare_remaster_preview.py` | Compara captura GBA e prévia CPU lado a lado sem distorção |
| `src/remaster/remaster_tilemap.*` | Valida tilemaps capturadas e constrói mesh plano com mapeamento calibrado |
| `src/remaster/remaster_sprite_animation.*` | Lê e reproduz trilhas OAM `SNANIM01` com duração explícita por frame |
| `src/remaster/remaster_gameplay_animation_bridge.*` | Liga estados de gameplay verificados a clipes capturados, com fallback e relógio transacional |
| `src/remaster/remaster_gameplay_memory_state.*` | Avalia regras explícitas e somente leitura em EWRAM/IWRAM/IO, sem adivinhar endereços do jogo |
| `tools/analyze_gba_gameplay_state_candidates.py` | Encontra campos de memória estáveis e distintos entre capturas rotuladas; gera relatório somente em `build/` |
| `docs/MENU_ASSET_MAP.csv` | Inventário dos menus e campos para mapear cada asset |
| `docs/PC_MENU_REDESIGN.md` | Escopo, pipeline e critérios dos menus PC |
| `tests/` | Testes do scanner, captura TCP e renderização de BG/OBJ |
| `build.sh`, `BUILD-WINDOWS.bat` | Compilação |
| `patches/` | Ajustes no motor: BIOS, escala inteira, telas do jogo, observador de apresentação e configurações em tempo real |
| `src/main.cpp` | Identificação do jogo e configuração do runtime |
| `src/hard_mode.cpp` | Modo difícil |
| `src/widescreen.cpp` | Tela 16:9 |
| `src/mouse_menu.cpp` | Mouse nos menus |
| `src/command_menu.cpp` | Menu COMMAND para PC |
| `src/settings_menu.cpp` | Menu Options para PC |
| `src/ui/` | Desenho e ponteiro compartilhados pelos menus PC |
| `patches/0008-native-pc-feature-runtime.patch` | Integração dos sistemas nativos do título ao runtime |

## Licenças

O motor `gbarecomp` usa a PolyForm Noncommercial 1.0.0 (com
[permissões adicionais](https://github.com/RetroPortingToolKit/gbarecomp/blob/main/PERMISSIONS.md)):
uso não comercial. `recomp-ui` é MIT. O jogo pertence aos seus donos
(Banpresto / Flight-Plan); este projeto não é afiliado a eles.
