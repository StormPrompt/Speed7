<p align="center"><img src="speed7.jpg" alt="Speed7" width="180"></p>

<h1 align="center">Speed7</h1>

<p align="center">
  <strong>A Switch 1 homebrew for getting you as fast as possible from Stock Switch 2 to kaiHEN.</strong>
</p>

> **Fork Notice (GPLv3):** Speed7 is an unofficial, LLM-assisted fork of [Herbrax/Seed7](https://github.com/Herbrax/Seed7) by **StormPrompt** (modified December 10, 2026). All original upstream history, licensing, and credits are preserved.

---

## What's Changed from Seed7

* **SpeedUI-only default flow:** Launches straight into the guided 4-step Civ 7 workflow (`1. Connect` -> `2. Inject` -> `3. Reconnect` -> `4. Send`) with Classic UI removed.
* **Built-in Switch 1 Local AP:** Hosts an offline hotspot (`SSID: Speed7`, `Password: speed7ap`) with automatic Nintendo-domain DNS blocking and fast port `9026` probing — no router required.
* **20-stage Read-Only Preview (`L` / `R`):** Step through visual previews of every stage across all 4 SpeedUI steps without touching live radios, with **X** enabled to read each step's explanation.
* **Clickable Original Tools (`ZL` / `ZR`):** Opens an interactive **Original Tools** overview (with a *Don't show this again* option) to jump directly into or cycle through Civ 7 LDN, RemoteJSLoader, Seedsow Artemis, Scripts, and Live Input.
* **Streamlined UI:** Removed the Webapp tab/QR screen, added a custom Speed7 icon, and moved default payload storage to `sdmc:/switch/Speed7/` with `.Speed7` files (existing `.Seed7` and `.js` payloads remain fully supported).

---

## Requirements

**Switch 1 (Sender)**
* Atmosphère CFW and Homebrew Menu (`hbmenu`).
* Launch **Speed7** in **Applet Mode** (Album) or over **Civilization VII** (required for Local Wireless / LDN).

**Switch 2 (Target — Speed7 / kaiHEN Workflow)**
* **Firmware 23.0.1** (required for the bundled `20261201` kaiHEN chain; Speed7 itself is only the Switch 1 sender, while the actual firmware requirement is set by the kaiHEN payload and matching Switch 2 SD Express files).
* **Civilization VII** cartridge (Switch 1 version) with an LDN lobby open.
* Matching **`20261201`** release files on your Switch 2 SD Express card.

---
## Installation

1. Download **`speed7.nro`** from [Releases](https://github.com/StormPrompt/Speed7/releases/latest).
2. Copy `speed7.nro` to `/switch/` on your Switch 1 SD card.
3. Launch **Speed7** from the Homebrew Menu in **Applet Mode** (Album) or over **Civilization VII** (required for Local Wireless / LDN).
4. On first launch, Speed7 unpacks its bundled `.Speed7` payloads and guides into `sdmc:/switch/Speed7/`.

---

## Controls

| Button | Action |
|---|---|
| **A / B** | Confirm / Back |
| **X** | Open *Explain This Step* & *How Speed7 Works* |
| **L / R** | Preview all 20 SpeedUI stages (read-only) |
| **ZL / ZR** | Open **Original Tools** / cycle between tools |
| **-** | Open **Speed7 Settings** (Local AP Channel, Startup Disclaimer, Original Tools Popup, About, Help) |
| **Hold +** | Exit Speed7 |

---

## Building from Source

Requires **devkitPro (`switch-dev`)** and **Python 3**.

```bash
make deps
make -j$(nproc)
# Output: speed7.nro
```

---

## Disclaimer & Credits

Speed7 is provided **as-is**, with no warranty of any kind. See [DISCLAIMER.md](DISCLAIMER.md) before use.

* **Upstream project:** Fork of [Herbrax/Seed7](https://github.com/Herbrax/Seed7).
* **Community credits:** Gezine, s8n, alula, and everyone listed in [CREDITS.md](CREDITS.md).
* **License:** GNU General Public License v3.0 — see [LICENSE](LICENSE) and [LICENSES.md](LICENSES.md).

*Just a cherry on top of other people's incredible work.*

## Additional Credits
- **JmpCallPoo** — [NX2 Local Updater AIO](https://github.com/JmpCallPoo) (GPLv2), used for the Switch 2 Firmware Updater (LDN Host) and Switch 2 exFAT Installer (Local AP Host) integration in `source/nx2/`.
