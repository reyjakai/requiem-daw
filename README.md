# RequiemDAW

An obsidian-and-crimson digital audio workstation written natively in the **[Blood](https://github.com/anomalyco/blood)** systems programming language (`v0.0.22`).

- **Native Direct3D 12 + DirectWrite GPU UI** (`pkg/ui` + `pkg/ui/app`) — sub-millisecond frame submission, 2x Retina DPI typography, custom vector hardware knobs, vertical faders, segmented LED VU meters, and zero panel drift.
- **64-Partial Harmor-Inspired Additive Synthesizer (`RequiemSynth`)** — pure-Blood fixed-point phase accumulators, saw/square morph, even/odd harmonic tilt, spectral filter + resonance + envelope, Prism inharmonic scatter, Harmonizer, Pluck, spectral Phaser, 7x stereo unison, WAV spectral resynthesis, drive, stereo chorus, and Schroeder reverb.
- **8 Procedural Drum Voices + PCM WAV Sampler** — Dance Kick, 808 Sub Kick, Acoustic Kick, Punch Snare, Tight Electro Snare, 909 Clap, Closed Hat, Open Hat, plus 8/16/24/32-bit PCM & 32-bit float WAV loading with Catmull-Rom cubic interpolation.
- **Full Studio Arrangement Workflow** — FL-style Browser sidebar, Tracks rack (`GUI`/`M`/`S`/`x`), Playlist timeline with bar ruler & mini note previews, full Piano Roll (`Draw`/`Select`/`Del`/`Slice`, Snap, neutral translucent grey Ghost Notes, Scale highlights, marquee selection, Velocity stem lane, Ctrl+Wheel zoom, auto-untethering `Follow`), Right Inspector, Bottom Mixer Console, and floating `RequiemSynth` hardware rack overlay.
- **Native Project & Interop Formats** — `.requiem.json` (backward-compatible with `.prism.json`), Standard MIDI File (`.mid`) import/export, FL Studio `.flp` binary import (including Fruity Wrapper TLV VST detection), stereo 16-bit WAV export, native Win32 file dialogs, lock-free ring-buffered `waveOut` stereo audio playback, and dedicated COM STA Win32 VST2 editor hosting.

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

Headless GPU verification render:
```powershell
.\requiem.exe --headless-render preview.png --frames 2
```
