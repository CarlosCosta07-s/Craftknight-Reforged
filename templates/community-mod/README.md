# Example community package

Replace every example value in `manifest.toml` before building.

This initial package tool supports **CodeBreaker Advance cheat features only**.
Each cheat feature must stay disabled by default; the player enables it manually
from the Mods page. Do not include ROM images, executable files, DLLs, shared
libraries, or arbitrary nested assets.

Build the ZIP from the repository root:

```sh
python tools/build_community_mod.py \
  --source templates/community-mod \
  --output dist/community-example.zip
```

The package is checked against the Craftknight Reforged USA game identity. The
runtime performs its own strict CodeBreaker parsing before activation, so a ZIP
that this tool can package is not a guarantee that every code is valid or safe
for every save.
