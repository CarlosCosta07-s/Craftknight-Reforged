# Community Mods

## Design rule

Craftknight Reforged has two separate layers:

- **Native PC features** are part of the game executable: COMMAND, Options, difficulty, widescreen, mouse navigation, the PC presentation path, and other first-party improvements. They work without any mod installed.
- **Community Mods** are optional packages installed by the player. They must not be required to make the PC version complete, and they must not replace or take ownership of native settings.

The intended direction follows the separation used by [Eidos](https://github.com/Project-Holon/eidos): a clear package format, a bounded mod surface, a manager for the player, and a stable interface rather than arbitrary changes to the game's core.

## Package format currently enabled

The PC launcher and the in-game **COMMAND → Community Mods** screen can install a standard **ZIP archive** (`.zip`) with a root `manifest.toml`. The runtime now accepts `.zip` as the primary extension and retains `.gbamod` as a legacy compatibility extension.

```text
my-community-mod.zip
├── manifest.toml
├── README.md (optional)
├── LICENSE (optional)
└── CHANGELOG.md (optional)
```

The manifest is plain TOML. The package identity must target this game and the supported USA ROM:

```toml
format_version = 1
id = "community.example"
version = "1.0.0"
name = "Community Example"
author = "Mod Author"
description = "A community package."
license = "MIT"
resolver = "declarative"
save_compatibility = "shared"

[[target]]
game_id = "swordcraft2"
rom_sha1 = "cbc4382b1fff2e1b2d3112ae8fbf290aec662121"

[[feature]]
id = "example-cheat"
name = "Example cheat"
description = "An optional community cheat."
group = "Cheats"
default_enabled = false

[[cheat]]
feature = "example-cheat"
format = "codebreaker"
# Replace this placeholder with valid CodeBreaker Advance code lines.
codes = []
```

The engine understands declarative CodeBreaker Advance cheat records. The community builder in this repository currently accepts only those cheat features and optional documentation files; plugin declarations and required-asset declarations are rejected until Craftknight has a real, reviewed resource/event adapter. Packages cannot smuggle executable code into the game.

The archive loader validates ZIP structure and CRCs, rejects encrypted entries and unsafe paths, limits archives to 4,096 entries and 256 MiB expanded data, stages extraction, and publishes an installed version only after validation succeeds. Packages are selected and committed before Play. The active ROM's game ID and SHA-1 are checked against each package target.

## File types and current limitations

**Usable now:** `.zip` package archives and `.toml` manifests for CodeBreaker Advance cheat features. The repository includes a package template and a validator/ZIP builder, so creators do not need a custom archiver. The current builder intentionally accepts only cheat packages and optional documentation files; it rejects PNG/audio folders and unsupported manifest sections instead of silently packaging files that the game will not load.

Create a package by copying `templates/community-mod`, editing `manifest.toml` and adding valid CodeBreaker Advance codes to its `[[cheat]]` record, then run:

```sh
python tools/build_community_mod.py \
  --source path/to/your-mod-folder \
  --output dist/your-mod.zip
```

The builder checks the package identity against the supported USA game image, requires every cheat feature to default to disabled, checks CodeBreaker line shape, and creates a standard ZIP with `manifest.toml` at its root. The game runtime still performs the authoritative CodeBreaker validation before activation.

**Not yet supported as community overrides:** `.png` sprites/backgrounds, `.wav` or `.ogg` audio, `.json` data tables, and IPS-style patch files. They are good candidates for later resource adapters, but the current builder rejects them and the game will not load them merely because they are inside a ZIP. The port still needs a verified asset map, safe runtime replacement points, format/dimension validation, conflict handling, and rollback to original assets.

A preparation-only tool now converts static PNGs to a documented `.gbaobj` interchange format with tiled GBA OBJ data, BGR555 palettes, 4bpp/8bpp support and strict transparency/dimension limits. It is **not** a package feature and is **not** loaded by the game. See [GBA OBJ sprite interchange format](GBA_OBJ_ASSET_FORMAT.md). This keeps the conversion work useful without falsely claiming the runtime can replace an original sprite yet.

The initial package surface is intentionally data-only. Packages cannot contain or load `.dll`, `.so`, `.exe`, native symbols, or arbitrary library paths. That boundary protects the executable and keeps mods portable. A later scripting/event API can provide more expressive gameplay mods without handing downloaded packages unrestricted native execution.

## Installation and management

1. Open **COMMAND → Community Mods** while playing the PC version.
2. Choose **Import ZIP** (or press **I**) and select a community package. The native file dialog filters `.zip` and legacy `.gbamod` archives.
3. The runtime validates and installs the archive, then stages every feature in that newly imported package as **OFF** before committing it.
4. Review its description and diagnostics. Select a feature and use **Configure** (or press **C**) to edit its declared boolean, choice, and integer options. Changes remain staged until **Apply changes**; **Discard / back** restores both feature activation and option values.

Packages can also be installed from the PC launcher's **Mods** page before starting the game. The in-game import path refreshes the current session immediately; packages added externally in the launcher while a game is already running are visible after restarting that game.

A package is not automatically trusted merely because it is a ZIP. It must pass the manifest, target, feature, cheat-interpreter, and archive checks. Cheat features are always off by default. The engine also supports backup-required save compatibility declarations; creators must document whether a cheat can affect a save.

The launcher and the in-game COMMAND menu share the same feature provider. Open **COMMAND → Community Mods** to inspect installed features, read package descriptions, toggle features, configure each feature's boolean/choice/integer options, apply the selection, discard pending changes, or remove a community package. Leaving with unapplied changes asks for confirmation instead of silently discarding them. To remove a package, disable every feature it provides, apply that change, then use **Remove package** and confirm. The action is available by clicking the in-game button or pressing the configured **Select** control; the engine rejects removal while any package feature remains enabled. The in-game manager uses the engine's existing validation, archive extraction, diagnostic, and commit paths. It imports ZIP packages directly but does not yet replace game assets. When the engine marks a feature as potentially changing the save, the in-game manager displays that warning and requires confirmation before staging activation. It also displays the engine's specific validation diagnostics for a selected feature, including resource conflicts and other rejected conditions. Native PC options are never presented as removable mods.

## Planned format expansion

The next modding stages should be implemented only when the title has concrete resource adapters:

- `.png` for approved sprite, portrait, background, and UI replacements.
- `.wav` and `.ogg` for audio replacements, with sample-rate/channel/loop metadata in TOML or JSON.
- `.json` for structured text, balance, and resource mapping tables where a schema can be versioned.
- An IPS-style patch path only where exact ROM identity, byte ranges, native-code coverage, and save compatibility can be verified.

Every future format needs a versioned schema, size limits, path traversal protection, a documented load order, conflict diagnostics, and a safe fallback to the original game asset. No feature should claim support before it is connected to an actual runtime resource path and covered by tests.
