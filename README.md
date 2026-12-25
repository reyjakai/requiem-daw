# RequiemDAW

An obsidian-and-crimson native digital audio workstation written in the **[Blood](https://github.com/anomalyco/blood)** systems programming language (`v0.0.22`) with a zero-dependency C23 audio/plugin bridge — engineered from the ground up for **video game music (VGM)** and **metal** production.

## Highlights

- **Native Direct3D 12 + DirectWrite GPU UI** — ~80 µs median GPU frame submission (`~2.3 MB` single native executable), 2× Retina DPI typography, machined vector hardware knobs, vertical faders, segmented LED VU meters, live glowing **Header Master Oscilloscope**, momentary **LUFS** loudness metering, and persistent window maximize state.
- **Real Live VST2 & VST3 Plugin Hosting (Audio + MIDI + State + Same-Instance Native GUI)** — zero-dependency C23 host (`native/c/requiem_vst.c`) supporting 64-bit VST2 (`.dll`) and VST3 (`.vst3` files & bundles like Odin III, MLDrums, Ample Bass, Kontakt, Opus) on dedicated per-instance COM STA threads with non-blocking audio callbacks, real-time MIDI, state recall, and floating native editors, plus portable `.prismkit` (`PRMKIT01`) multi-sample playback.
- **Native FL Studio Harmor `.flp` & `.fst` Patch Decoder** — reverse-engineered binary container parser automatically translating Harmor patches (Part A/B timbre, unison, filter, distortion, chorus, 3-band EQ, compression) directly into `RequiemSynth` + FX Rack, plus automatic FL Studio Registry path detection and user `.fst` preset browsing.
- **7 Homemade Studio Per-Track FX Plugins + Master Bus Mastering Chain**:
  - **CryptAmp (Metal + 4×12 Cab)** — noise gate, pre-tightening HPF, asymmetric dual-stage tube clipping, 3-band tone stack (`Bass`, `Mid Scoop`, `Treble`), and dual-pole 4×12 cabinet simulation.
  - **Stereo Metal Double-Tracker** — 14 ms Haas wall-of-sound rhythm guitar/lead widener with right-side tone variance to prevent mono comb hollowing.
  - **VGM Crusher (Retro 8-Bit)** — adjustable bit-depth crusher (`3–16 bit`), sample-rate decimator (`1–24×`), and wet/dry mix.
  - **Drum Smash** — transient attack punch shaper, parallel bus smash compressor, and tight studio drum room reverb.
  - **3-Band Studio EQ**, **Tempo-Synced Stereo Ping-Pong Delay** (`1/8`, `3/16.` dotted, `1/4`, `1/2`), and **Gothic Hall Stereo Reverb**.
  - **Master Bus Chain (`Mst` tab / click `MASTER` strip)** — SSL-style Glue Compressor, Mastering Low/High Tilt EQ, M/S Stereo Width Imager (`0%` mono check → `160%` wide), True-Peak Ceiling Limiter, and 1-click presets (`Metal Master`, `VGM Arcade`, `Flat`).
- **64-Partial Additive + 16-Bit Sega Genesis FM Synthesizer (`RequiemSynth`) & 16 Factory Presets** — includes `Genesis FM Bass`, `Bloodlines FM Lead`, `Boss Organ`, `Metal Chug Synth`, `Shred Lead`, `8-Bit Pulse Lead`, `FM Synth Brass`, `Dark Choir Pad`, `Cyber Lead`, `Cyber Bass`, `Punch Bass`, `Electric Piano`, `Nocturne Pad`, `Chiptune Square`, `Cathedral Bell`, and `Requiem Lead`, plus WAV spectral resynthesis and custom user preset saving.
- **Single-Track 18-Piece Metal & VGM Drum Kit Roll + 20 Procedural Drum/SFX Voices**:
  - Unified GM drum roll (`36–53`: Metal Kick, 808, Metal Snare, Clap, E.Snare, Floor Tom, Closed Hat, Rack Tom, 8-Bit Kick, Hi-Tom, Open Hat, 8-Bit Snare, 8-Bit Hat, Crash, Laser SFX, Ride Bell, China Cymbal, Boss Impact Boom) with color-coded pad rows and 1-click metal grooves (**Double-Kick**, **Blast Beat**, **Breakdown**, **Tom Fill**).
- **FL-Studio-Style Piano Roll & Power Tools**:
  - Draw, Select (marquee + `Ctrl+Drag`), Erase, Slice, **FL Slide Notes** (smooth pitch glides + corner ramp badge), double-click **Note Properties** popup (`Velocity`, `Pan`, `Fine Pitch`, `Slide`, `Start/Duration`), cross-track `Ctrl+C`/`Ctrl+V`, 24-step Undo/Redo, neutral grey Ghost Notes (double-click any ghost note to jump to that track), mouse-anchored `Ctrl+Wheel` horizontal zoom, `Alt+Wheel` vertical row zoom, and **Power Tools**: **Arpeggiate** (`Ctrl+Shift+A`), **Strum** (`Ctrl+Shift+S`), **Humanize** (`Ctrl+Shift+R`), **Legato** (`Ctrl+L`), and **Metal Power Chord** (`Ctrl+Shift+P`).
- **True Multi-Pattern Playlist + Tempo & Time-Signature Automation**:
  - Paint, select, drag, and right-click delete independent pattern clips (`+Pat`, `Unique` to clone/branch Chorus/Breakdown variations), drop **Tempo & Time-Signature Markers** (`4/4`, `7/8`, `6/8`, `3/4`, `5/4`) directly onto the bar ruler, and draw per-track **Automation Curves**.
- **Live Audio Input Monitoring & Recording + Playlist Waveform Audio Clips**:
  - Real-time hardware capture (`waveIn` on Windows, dynamic ALSA `libasound.so.2` on Linux) routed directly through your track's **CryptAmp & FX Rack** (`Mon`), recording takes automatically into `.wav` files rendered as crisp **Waveform Clips** on the Playlist alongside imported `.wav` stems.
- **Multi-Format Studio & VGM Loop Export Modal**:
  - Pure-Blood encoders for **WAV 16-bit**, **WAV 24-bit**, **WAV 32-bit Float** (with RIFF `smpl` Sampler Loop Chunk for Unity/Unreal/FMOD/Wwise), and **AIFF 16-bit**, plus automatic `ffmpeg` transcoding to **MP3 (320k)**, **OGG Vorbis** (with `LOOPSTART`/`LOOPLENGTH` tags!), **FLAC Lossless**, and **M4A (AAC)** — including **1.0s tail wrap-mixing** for seamless VGM loops and **Split Stems** in any format.
- **Custom Browser Data Sources (`+ Folder`) & Cross-Platform Audio**:
  - Pin custom sample/project folders persisted across sessions, plus real-time **Windows `waveOut`/`waveIn`** and **Linux ALSA/PipeWire** (`dlopen("libasound.so.2")`) audio support and automated GitHub Releases CI (`.github/workflows/release.yml`).

## Building & Running

Prerequisites:
- [Blood `v0.0.22+`](https://github.com/anomalyco/blood/releases)
- LLVM Clang 16+ & `lld` (`lld-link.exe` on Windows)
- Optional: `ffmpeg` on `PATH` for MP3 / OGG / FLAC / M4A export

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
.\requiem.exe --render-export ogg boss_loop.ogg
```
