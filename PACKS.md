# RequiemDAW Curated Free & Open-Source Sound Packs

RequiemDAW ships zero copyrighted third-party samples — instead, it loads **`.sfz`**, **`.nam`** (Neural Amp Modeler), **`.wav` Cabinet IRs**, and **`.prismkit`** packs natively.

Inside RequiemDAW, click **`Packs`** in the top bar (or **`File → Verified Free Packs...`**) to install any SHA-256-verified direct pack in 1 click, or browse official external hubs. You can also freely load your own local samples, packs, or folders via **`+ Folder`** in the left Browser.

## Security Model for Curated Downloads

1. **HTTPS-Only + Host Allowlist** — Direct downloads only connect over TLS 1.2/1.3 (`WinHTTP` on Windows, `libcurl` on Linux/macOS) to pinned immutable GitHub commit archives (`codeload.github.com`). Zero shell commands are ever executed.
2. **Cryptographic SHA-256 Pinning** — Every downloaded `.part` archive is hashed incrementally with FIPS 180-4 SHA-256 and compared in constant time against the pinned digest below **before** extraction. Any mismatch aborts immediately and deletes the temp file.
3. **Zip-Slip & Extension Allowlist** — Built-in RFC 1951 ZIP extraction rejects path traversal (`..`, absolute paths, drive prefixes), enforces a 600 MB zip-bomb cap, and only extracts safe audio/instrument/doc extensions (`.sfz`, `.wav`, `.flac`, `.ogg`, `.nam`, `.prismkit`, `.requiemkit`, `.txt`, `.md`, `LICENSE`).

---

## 1-Click Verified SFZ Packs (Pinned SHA-256)

| Pack | Category | License | Size | Pinned Archive SHA-256 |
| --- | --- | --- | --- | --- |
| [TicTokMen RetroDrums 1](https://github.com/sfzinstruments/TicTokMen.RetroDrums1) | VGM Drums (SFZ) | Open SFZ | 1.9 MB | `84a1743ce653fdcc6b8f7dda03248882f632087d57b9990f58d9496c450d56e7` |
| [Karoryfer Cowsynth](https://github.com/sfzinstruments/karoryfer.cowsynth) | Retro VGM Synth (17 SFZ) | CC0-1.0 | 14 MB | `7406ae9c39cbc0a6d072d6fc8676f910096faec84e1325eda777c936d7e198cb` |
| [Orgue Eglise](https://github.com/sfzinstruments/OrgueEglise) | Gothic Pipe Organ (5 SFZ) | Open SFZ | 28 MB | `2509a9455e0ecb562a96e24a22677f87d9dd7738f8bd3b2c95494b3041264a26` |
| [Karoryfer Emily Guitar](https://github.com/sfzinstruments/karoryfer.emilyguitar) | Electric Guitar DI (6 SFZ) | CC0-1.0 | 103 MB | `66d8bdf802842df23ee56edb265b8a1e5f8ac2686616b5d0a22eb5e85e5183f1` |
| [Karoryfer Growly Bass](https://github.com/sfzinstruments/karoryfer.growlybass) | Metal/Rock Bass DI (7 SFZ) | CC0-1.0 | 160 MB | `3571f2132189b0ab1f526f18d79b92c2cbc6774bb3dbd910b15f77ef1b5a53fe` |

---

## Official Community Hubs (Large Libraries, `.nam` Amps & `.wav` Cab IRs)

- **Metal & Rock Drums (`.sfz`)**
  - [SM Drums](https://sfzinstruments.github.io/drums/sm_drums/) (Public Domain, 2.2 GB WAV + SFZ) — deeply multi-sampled acoustic kit; slams through `Drum Smash`.
  - [DrumGizmo MuldjordKit SFZ](https://sfzinstruments.github.io/drums/muldjord_kit/) (CC-BY-4.0, 337 MB) — tight metal/punk kit with dual alternating kick drums.
  - [Karoryfer Big Rusty Drums & Frankensnare](https://github.com/sfzinstruments?q=karoryfer) (CC0-1.0) — raw oversized drums and piercing snare layers.
- **Bass, Guitars & VGM Orchestras (`.sfz`)**
  - [Karoryfer Growly Bass](https://github.com/sfzinstruments/karoryfer.growlybass) (CC0-1.0, 163 MB WAV + SFZ) — aggressive bass DI built to run into RequiemDAW's **CryptBass Grit**.
  - [VSCO 2 Community Edition (SFZ branch)](https://github.com/sgossner/VSCO-2-CE/tree/SFZ) (CC0-1.0, 2.3 GB) — chamber strings, brass, choir, harp & folk instruments for RPG VGM and symphonic metal.
  - [SFZ Instruments Open Directory](https://sfzinstruments.github.io/) — community-maintained open catalog.
- **Neural Amp Modeler Captures (`.nam`)**
  - [TONE3000](https://www.tone3000.com/) — community hub for free Peavey 5150/6505, Mesa Dual Rectifier, ENGL Savage, and Darkglass `.nam` captures (load straight into `CryptAmp 4× → Load Neural Amp (.nam)...`).
- **Classic Free Metal 4×12 Cabinet IRs (`.wav`)**
  - Search for **God's Cab (Signals Audio)** (700+ Mesa OS 4×12 V30 SM57/R121 IRs), **Catharsis Studio / Fredman IRs**, and **Wilkinson Audio Freddy** — drop any `.wav` into `CryptAmp 4× → Load Cab IR (.wav)...`.
