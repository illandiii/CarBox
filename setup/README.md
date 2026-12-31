# CarBox-Setup

Standalone Windows installer that generates the private local catalog (`packs.rpf`, `data.rpf`),
vehicle table (`tables/23.bin`), and per-car handling metadata (`handling/*_handlinginfo.zmt`)
strictly from the player's own GTA VI 1.0.2.1 installation and compact binary delta patches.

No Rockstar Games files are stored in this repository or distributed in releases.

## Build

Requires Visual Studio 2022+ Build Tools (C++20, x64).

```powershell
git clone --depth 1 https://github.com/google/zopfli.git third_party/zopfli
git clone --depth 1 --branch v1.3.1 https://github.com/madler/zlib.git third_party/zlib
setup\build_setup.cmd
```

## Third-party libraries

- [Zopfli](https://github.com/google/zopfli) — Apache-2.0
- [zlib](https://github.com/madler/zlib) — zlib licence
