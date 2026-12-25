# RequiemDAW

An obsidian-and-crimson native digital audio workstation written in the **[Blood](https://github.com/anomalyco/blood)** systems programming language (`v0.0.22`) with a zero-dependency C23 audio/plugin bridge — engineered from the ground up for **video game music (VGM)** and **metal** production.

## Highlights

- **Native Direct3D 12 + DirectWrite GPU UI** — ~80 µs median GPU frame submission (`~2.3 MB` single native executable), 2× Retina DPI typography, machined vector hardware knobs, vertical faders, segmented LED VU meters, live glowing **Header Master Oscilloscope**, momentary **LUFS** loudness metering, and persistent window maximize state.
- **Real Live VST2 & VST3 Instruments *and* Audio FX Inserts + Track Freeze + Native `.sfz` Loader** — zero-dependency C23 host (`native/c/requiem_vst.c`) supporting 64-bit VST2 (`.dll`) and VST3 (`.vst3` files & bundles like Odin III, MLDrums, Ample Bass, Kontakt, Opus, Neural DSP, Valhalla, FabFilter) as both **instrument tracks** and **per-track stereo Audio FX inserts** (`FX GUI` popups on dedicated COM STA threads), one-click **Track Freeze / Bounce-in-Place** (`F`) for near-zero CPU playback of heavy VSTs, plus a pure-Blood **SFZ v1/v2 loader** (`core/sfz.blood`) with `#include`, velocity layers, round-robin cycling, and hi-hat choke.
- **Native FL Studio Harmor `.flp` & `.fst` Patch Decoder** — reverse-engineered binary container parser automatically translating Harmor patches (Part A/B timbre, unison, filter, distortion, chorus, 3-band EQ, compression) directly into `RequiemSynth` + FX Rack, plus automatic FL Studio Registry path detection and user `.fst` preset browsing.
- **Verified Free & Open-Source Sound Packs (`Packs` modal + [PACKS.md](PACKS.md))** — 1-click TLS 1.2/1.3 HTTPS installer for pinned CC0/open-source SFZ packs (*RetroDrums 1*, *Karoryfer Cowsynth*, *Orgue Eglise*, *Karoryfer Emily Guitar DI*, *Karoryfer Growly Bass DI*) with **FIPS 180-4 SHA-256 verification before unzip**, Zip-Slip path-traversal protection, and an audio-only extension allowlist (zero executables), plus safe links to official hubs (*SM Drums*, *MuldjordKit*, *VSCO 2 Orchestra*, *TONE3000 .nam*) and unrestricted `+ Folder` local library support.
- **Full Studio Mixing Console, Sub-Buses & 9 Homemade Per-Track FX Plugins**:
  - **Live 32-Band FFT Spectrum Analyzer + Interactive 4-Band Parametric EQ Curve** — real-time 256-point Radix-2 FFT spectrum with draggable Mid-Bell curve (`HPF Low-Cut`, `Low Shelf`, sweepable `Mid Bell`, `High Shelf`, `LPF Hi-Cut`) and 1-click metal/VGM presets (`Gtr Carve`, `Bass Pkt`, `VGM Air`).
  - **CryptAmp 4× (5150 / Neural Amp Modeler `.nam` + Real FIR 4×12 Cab IR Convolver)** — noise gate, **TS808 overdrive tight boost**, **4× oversampled** 3-stage cascaded 12AX7/6L6 5150 tube preamp with anti-alias filtering, built-in **zero-dependency C23 `.nam` inference engine** (`WaveNet` + `LSTM` for Tone3000 amp captures), 3-band tone stack (`Bass`, `Mid Scoop`, `Treble`), and a **zero-latency FIR stereo cabinet IR convolver** with built-in 256-tap **Mesa OS 4×12 V30** and **Marshall 1960B Greenback** IRs plus custom `.wav` IR loading (up to 512 taps).
  - **CryptBass (Darkglass-Style Split-Band Metal Bass Grit)** — 250 Hz crossover locking sub-bass clean & mono while saturating upper harmonics with asymmetric MOSFET clank (`Grind`, `Sub/Grit Blend`, `Clank Tone`).
  - **Sidechain Kick Ducking / Pump Compressor**, **Channel Strip Utility** (`Pre-Gain`, `Ø Phase Invert`, `Mono <120Hz`, `Stereo Width`), **Stereo Metal Double-Tracker**, **VGM Crusher (Retro 8-Bit)**, **Drum Smash**, **Tempo-Synced Ping-Pong Delay**, and **Gothic Hall Reverb**.
  - **Sub-Mix Buses (`Drum Bus`, `Guitar Bus`, `VGM Bus`), Shared Aux Returns & Master Reference A/B** — dedicated per-bus glue compressors, shared scoring-stage Hall Reverb & Ping-Pong Delay aux returns, SSL-style Master Glue + Tilt EQ + M/S Imager + True-Peak Limiter, live **Stereo Phase Correlation Meter (`-1..+1`)**, and a **Reference Track A/B Comparator** with loudness trim.
- **64-Partial Additive + 16-Bit Sega Genesis FM Synthesizer (`RequiemSynth`) & 16 Factory Presets** — includes `Genesis FM Bass`, `Bloodlines FM Lead`, `Boss Organ`, `Metal Chug Synth`, `Shred Lead`, `8-Bit Pulse Lead`, `FM Synth Brass`, `Dark Choir Pad`, `Cyber Lead`, `Cyber Bass`, `Punch Bass`, `Electric Piano`, `Nocturne Pad`, `Chiptune Square`, `Cathedral Bell`, and `Requiem Lead`, plus WAV spectral resynthesis and custom user preset saving.
- **Single-Track 18-Piece Metal & VGM Drum Kit Roll + 20 Procedural Drum/SFX Voices**:
  - Unified GM drum roll (`36–53`: Metal Kick, 808, Metal Snare, Clap, E.Snare, Floor Tom, Closed Hat, Rack Tom, 8-Bit Kick, Hi-Tom, Open Hat, 8-Bit Snare, 8-Bit Hat, Crash, Laser SFX, Ride Bell, China Cymbal, Boss Impact Boom) with color-coded pad rows and 1-click metal grooves (**Double-Kick**, **Blast Beat**, **Breakdown**, **Tom Fill**).
- **FL-Studio-Style Piano Roll & Power Tools**:
  - Draw, Select (marquee + `Ctrl+Drag`), Erase, Slice, **FL Slide Notes** (smooth pitch glides + corner ramp badge), double-click **Note Properties** popup (`Velocity`, `Pan`, `Fine Pitch`, `Slide`, `Start/Duration`), cross-track `Ctrl+C`/`Ctrl+V`, 24-step Undo/Redo, neutral grey Ghost Notes (double-click any ghost note to jump to that track), mouse-anchored `Ctrl+Wheel` horizontal zoom, `Alt+Wheel` vertical row zoom, and **Power Tools**: **Arpeggiate** (`Ctrl+Shift+A`), **Strum** (`Ctrl+Shift+S`), **Humanize** (`Ctrl+Shift+R`), **Legato** (`Ctrl+L`), and **Metal Power Chord** (`Ctrl+Shift+P`).
- **True Multi-Pattern Playlist, Section Markers, VGM Loop Audition & Tempo Automation**:
  - Paint, select, drag to move, drag right edge to **trim**, **Split** at playhead, **Dup**, **Unique** (branch independent Chorus/Breakdown patterns), drop color-coded **Section Markers** (`+Sec`: *Intro / Verse / Pre-Chorus / Chorus / Breakdown / Solo / Boss Phase 2 / Outro*) & **Tempo/Time-Signature Markers** (`4/4`, `7/8`, `6/8`, `3/4`, `5/4`), 1-click **`LoopTest`** to audition VGM loop seams (`2 bars before wrap -> seamless loop`), and automatic crash-safe **Auto-Save Recovery** (`File -> Recover Autosave`).
- **Live Audio Input Monitoring, Chromatic Guitar Tuner & Playlist Waveform Clips**:
  - Real-time hardware capture (`waveIn` on Windows, dynamic ALSA `libasound.so.2` on Linux) with a built-in **YIN Chromatic Guitar Tuner** (`45 Hz` Drop-G 7-string to `1200 Hz`, live cents meter) routed directly through your track's **CryptAmp / `.nam` / VST3 FX Rack** (`Mon`), plus **Guitar Articulation Keyswitches** (`Sust / PM / Harm / Dead`) in the Piano Roll and automatic `.wav` recording into Playlist Waveform Clips.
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
