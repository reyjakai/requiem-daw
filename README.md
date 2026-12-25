# RequiemDAW

An obsidian-and-crimson digital audio workstation written natively in the **[Blood](https://github.com/anomalyco/blood)** systems programming language (`v0.0.22`), engineered from the ground up for **video game music (VGM)** and **metal** production.

## Highlights

- **Native Direct3D 12 + DirectWrite GPU UI** — ~75 µs median frame submission (`2.27 MB` single native executable), 2× Retina DPI typography, custom vector hardware knobs, vertical faders, segmented LED VU meters, momentary **LUFS** loudness metering, and persistent window maximize state.
- **6 Homemade Studio FX Plugins (Per-Track Insert Rack)** — click **FX** on any track or mixer channel to open the `Inst | FX Rack` inspector with one-click presets (`Metal Amp`, `Shred`, `8-Bit`, `Metal Drums`, `Bypass All`):
  - **CryptAmp (Metal + 4×12 Cab)** — noise gate, pre-tightening HPF, asymmetric dual-stage tube clipping, 3-band tone stack (`Bass`, `Mid Scoop`, `Treble`), and dual-pole 4×12 cabinet simulation.
  - **VGM Crusher (Retro 8-Bit)** — adjustable bit-depth crusher (`3–16 bit`), sample-rate decimator (`1–24×`), and wet/dry mix for NES / Game Boy / PS1 grit.
  - **Drum Smash** — transient attack punch shaper, parallel bus smash compressor, and tight studio drum room reverb.
  - **3-Band Studio EQ** — musical Low / Mid / High shelving & bell controls (`±12 dB`).
  - **Tempo-Synced Stereo Ping-Pong Delay** — locked to project BPM (`1/8`, `3/16` dotted, `1/4`, `1/2`).
  - **Gothic Hall Stereo Reverb** — lush stereo decay for cathedral leads, boss organs, and metal snares.
- **20 Procedural Metal, Electronic & VGM Drum / SFX Voices + PCM WAV & `.prismkit` Sampler**:
  - **Metal Kit**: Metal Trigger Kick, Metal Gunshot Snare, Metal Rack Tom, Metal Floor Tom, Metal Crash Cymbal, Trash China Cymbal, Heavy Ride Bell.
  - **VGM / Chiptune / SFX**: 8-Bit NES Kick, 8-Bit Noise Snare, 8-Bit Crisp Hat, VGM Laser SFX, Boss Impact Boom.
  - **Electronic / Classic**: Dance Kick, 808 Sub Kick, Acoustic Kick, Punch Snare, Tight Electro Snare, 909 Clap, Closed Hat, Open Hat.
  - Plus 8/16/24/32-bit PCM & 32-bit float WAV loading and pure-Blood `.prismkit` / `.requiemkit` (`PRMKIT01`) multi-sample playback.
- **64-Partial Additive Synthesizer (`RequiemSynth`) & 14 Factory Presets** — includes `Boss Organ`, `Metal Chug Synth`, `8-Bit Pulse Lead`, `FM Synth Brass`, `Dark Choir Pad`, `Shred Lead`, `Cyber Lead`, `Cyber Bass`, `Punch Bass`, `Warm Sub`, `Glass Pluck`, `Supersaw`, `Nocturne Pad`, and `Acid Lead` (plus custom user preset saving).
- **Full Studio Piano Roll, Automation & Live Recording**:
  - Click-and-drag **note Move** & **right-edge Resize**, **24-step Undo / Redo** (`Ctrl+Z` / `Ctrl+Y`), `Ctrl+A` Select All, `Ctrl+D` Duplicate, `Up`/`Down` semitone transpose (`Shift` = octave), `Left`/`Right` beat nudge, neutral translucent grey Ghost Notes, Phrygian Dominant & metal/VGM Scale highlights, Marquee select, Velocity stems, and auto-pitch centering.
  - **Per-Track Automation Curve Lane** (`Auto` toggle in Playlist) for live curves on `Volume`, `Pan`, `Filter Cutoff`, `Amp / Drive`, and `Reverb Mix`.
  - **Live Hardware USB MIDI Input** (`winmm`) + **2-Octave Typing-to-Piano (`Keys`)** with real-time **`REC`** quantized recording into the active pattern.
- **Native Project Interop & Multi-Track Stem Export** — `.requiem.json` (backward-compatible with `.prism.json`), Standard MIDI File (`.mid`) import/export, FL Studio `.flp` binary import (UTF-16LE channel names + Fruity Wrapper VST probing), stereo WAV export, **Multi-Track WAV Stem Export**, native Win32 dialogs & Browser right-click menus, and dedicated COM STA Win32 VST2 editor hosting.
- **3 Built-In Example Songs** — `Crimson Citadel Boss (180 BPM)` (Metal + VGM showcase), `Cyberspace (DP3Softworks)`, and `Nocturne Starter Beat`.

## Building & Running (Windows x86-64)

Prerequisites:
- [Blood `v0.0.22+`](https://github.com/anomalyco/blood/releases)
- LLVM Clang 16+ & `lld-link.exe`
- Visual Studio Build Tools + Windows 10/11 SDK

```powershell
blood check
blood test
blood build requiem_app.main -o requiem.exe
.\requiem.exe
```

Headless verification & offline CLI renders:
```powershell
.\requiem.exe --headless-render preview.png --frames 3
.\requiem.exe --render-wav cyberspace.wav
.\requiem.exe --render-boss boss_metal.wav
```
