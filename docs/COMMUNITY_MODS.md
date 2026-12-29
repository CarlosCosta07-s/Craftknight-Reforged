# Community Mods

## Design rule

Craftknight Reforged has two separate layers:

- **Native PC features** are part of the game executable: COMMAND, Options, difficulty, widescreen, mouse navigation, the PC presentation path, and other first-party improvements. They work without any mod installed.
- **Community Mods** are optional packages installed by the player. They must not be required to make the PC version complete, and they must not replace or take ownership of native settings.

The intended direction follows the separation used by [Eidos](https://github.com/Project-Holon/eidos): a clear package format, a bounded mod surface, a manager for the player, and a stable interface rather than arbitrary changes to the game's core.

## Package format currently enabled

The launcher exposes the engine's community Mods page for this title. A package is a standard **ZIP archive** (`.zip`) with a root `manifest.toml`. The pinned engine also continues to accept the older `.gbamod` extension for compatibility, but the launcher file picker now presents the common `.zip` extension.

```text
my-community-mod.zip
├── manifest.toml
├── README.md
└── (optional package data)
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
id = "example"
name = "Example feature"
description = "An optional community feature."
default_enabled = false
```

A package can use only data-driven features already understood by the shared engine. This includes the declarative CodeBreaker Advance cheat record. A package that requests a trusted game-owned plugin will only resolve if that exact plugin was deliberately built into the title; the package itself cannot smuggle executable code into the game.

The archive loader validates ZIP structure and CRCs, rejects encrypted entries and unsafe paths, limits archives to 4,096 entries and 256 MiB expanded data, stages extraction, and publishes an installed version only after validation succeeds. Packages are selected and committed before Play. The active ROM's game ID and SHA-1 are checked against each package target.

## File types and current limitations

**Usable now:** `.zip` package archives and `.toml` manifests for CodeBreaker Advance cheat features. The repository includes a package template and a validator/ZIP builder, so creators do not need a custom archiver. The current builder intentionally accepts only cheat packages and optional documentation files; it rejects PNG/audio folders and unsupported manifest sections instead of silently packaging files that the game will not load.

Create a package by copying `templates/community-mod`, editing `manifest.toml` and adding only the supported cheat feature, then run:

```sh
python tools/build_community_mod.py \
  --source path/to/your-mod-folder \
  --output dist/your-mod.zip
```

The builder checks the package identity against the supported USA game image, requires every cheat feature to default to disabled, checks CodeBreaker line shape, and creates a standard ZIP with `manifest.toml` at its root. The game runtime still performs the authoritative CodeBreaker validation before activation.

**Not yet wired as automatic game-asset replacements:** `.png` sprites/backgrounds, `.wav` or `.ogg` audio, and standalone `.json` data tables. These are the preferred common formats for later resource adapters, but placing them inside a ZIP does not make the game load them today. The port still needs to map each supported resource to a verified game asset and validate dimensions, palette/format constraints, and provenance where applicable.

The initial package surface is intentionally data-only. Packages cannot contain or load `.dll`, `.so`, `.exe`, native symbols, or arbitrary library paths. That boundary protects the executable and keeps mods portable. A later scripting/event API can provide more expressive gameplay mods without handing downloaded packages unrestricted native execution.

## Installation and management

1. Open the **Mods** page in the PC launcher.
2. Choose **Install .zip** and select a community package.
3. Review its description and features, then enable only the feature you intend to use.
4. Press **Play** to validate the selected package set and commit it for that session.

A package is not automatically trusted merely because it is a ZIP. It must pass the manifest, target, feature, and archive checks. Save-changing mods must declare their compatibility policy; the engine supports backup-required features.

The launcher manager is the first management surface. An in-game **Mod Manager** is a separate planned slice: it should live within the game's own menu flow, show installed community packages, and explain that package changes take effect on the next launch. It must not expose native PC options as removable mods.

## Planned format expansion

The next modding stages should be implemented only when the title has concrete resource adapters:

- `.png` for approved sprite, portrait, background, and UI replacements.
- `.wav` and `.ogg` for audio replacements, with sample-rate/channel/loop metadata in TOML or JSON.
- `.json` for structured text, balance, and resource mapping tables where a schema can be versioned.
- An IPS-style patch path only where exact ROM identity, byte ranges, native-code coverage, and save compatibility can be verified.

Every future format needs a versioned schema, size limits, path traversal protection, a documented load order, conflict diagnostics, and a safe fallback to the original game asset. No feature should claim support before it is connected to an actual runtime resource path and covered by tests.
