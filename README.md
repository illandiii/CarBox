# CarBox

An in-game phone app and modular add-on vehicle framework for **GTA VI Story Mode (build 1.0.2.1)**.
Buy modded cars with your real in-game bank balance, pick colours or full race liveries, and call any owned car to be delivered nearby.

![CarBox 23 modular add-on vehicles lineup](docs/images/cover.jpg)

![CarBox phone app](docs/images/app.jpg)

> **Release 3.3.1 (CarBox 0.8.0).** Offline Story Mode only. Tested on GTA VI **1.0.2.1**, Vodka **0.9.0**, VISE **0.9.8**, and vicerpf **0.2.4**. Always use a separate save.

## Highlights

- **In-game phone app (Chapter 4+):** downloads automatically onto Jason and Lucia's phones (~12 s after Chapter 4 starts).
- **23 modular add-on cars:** each car is an independent mod with its own toggle in Vodka. Install only the Base pack plus whichever cars you want.
- **Buy & Call anytime:** buy a car once from your bank account; afterwards, open its card, pick a colour or livery, and press **Call**. It spawns parked on a nearby road out of sight (or in front of you off-road). Calling the car you are currently using repairs it.
- **Zero Rockstar files distributed:** `CarBox-Setup.exe` generates the local private catalog (`packs.rpf`, `data.rpf`), vehicle table, and handling files directly from your own GTA VI installation (read-only; original game files are never modified).
- **13 languages:** follows the game's language setting automatically.
- **Keyboard & controller support.**

## Installation

1. Close GTA VI and Vodka.
2. Download **`CarBox-Base-v3.3.1.zip`** and extract it into Vodka's `app\mods\` folder.
3. Run **`CarBox-Setup.exe`** once (~1–3 minutes on first run; needs ~5.5 GB free disk space).
4. Download any individual car ZIPs (`CarBox-Car-*.zip`) you want and extract them into Vodka's `app\mods\` folder.
5. Enable **CarBox** and your chosen cars in Vodka and launch Story Mode.

Do not install a second copy of VISE or another archive provider (`vicerpf_mods.dll`, `s21carloader.dll`, `or_loader.dll`) alongside `VehicleAddons`.

## Repository Layout

- `package/carbox/` — CarBox phone app Luau scripts, assets, and manifest.
- `kit/` — Livery helper script (`livery.luau`) and source.
- `native/` — C++20 source for `phone-canvas.asi` and `livery-swap.asi`.
- `adapter/` — Vodka multi-mod loader (`entry.cpp`, `switched.hpp`) and `cadillac-engine.asi` source.
- `setup/` — `CarBox-Setup.exe` C++20 installer source (CBXP1 delta patcher + Zopfli/zlib).
- `vehicles/` — Shared vehicle scripts (`wing.luau`, `doors.luau`, `crash.luau`, `shop.luau`, `cadillac.luau`).
- `tests/` — Automated Luau simulation test suite (`python tests/run.py <luau.exe>`).
- `docs/` — [`ADD-A-CAR.md`](docs/ADD-A-CAR.md) and [`PHONE.md`](docs/PHONE.md).

## Building & Testing

See [`native/build.cmd`](native/build.cmd), [`setup/README.md`](setup/README.md), and [`adapter/compile.cmd`](adapter/compile.cmd). To run the simulated Luau test suite:

```bash
python tests/run.py path/to/luau.exe
```

## 3D Model Credits & Creative Commons Licences

All 23 vehicle models are adapted from Creative Commons models on Sketchfab. See **[`CREDITS-MODELS.md`](CREDITS-MODELS.md)** for the complete attribution table (model titles, authors, licence links, and modifications).

## Code Licences & AI Disclosure

- Code is licensed under **[GPL-3.0-or-later](LICENSE)**. See [`CREDITS.md`](CREDITS.md) for all upstream credits and third-party licences.
- AI assistants were used during development for scripting, C++/Python tooling, troubleshooting, documentation, and painting custom Cadillac race liveries.
- Not affiliated with Rockstar Games, Take-Two Interactive, or any vehicle manufacturer.
