# RequiemDAW `v2.0.0`

An obsidian-and-crimson native digital audio workstation written in the **[Blood](https://github.com/anomalyco/blood)** systems programming language (`v0.0.26`) with a zero-dependency **C23** audio, GPU, MIDI I/O, and plugin bridge — engineered from the ground up for **video game music (VGM)**, **retro chiptune**, and **modern metal** production.

> See [CHANGELOG.md](CHANGELOG.md) for the full `v2.0.0` release notes.

## Why RequiemDAW?

- **Single Native Binary, Zero Electron Bloat, Zero D3D12** — Dynamic **Vulkan 1.3** GPU presentation (`vulkan-1.dll` on Windows / `libvulkan.so.1` on Linux, zero Vulkan SDK required, ClearType DPI typography, custom machined vector knobs, vertical faders, segmented LED VU meters, live **Header Master Oscilloscope**, stereo **Goniometer**, and **Phase Correlation** meter).
- **VGM + Metal First-Class Tooling** — Go straight from 7/8 progressive metal guitars through a built-in Neural Amp Modeler (`.nam`) and Dual-Cab IR blender to a hardware-accurate **10-voice Sega Genesis `.vgm` v1.70** export in the same DAW.
- **Portable & Crash-Safe** — **Collect All & Save** project bundles, automatic crash-recovery autosave, and verified open-source sound packs.

---

## Core Feature Set (`v2.0.0`)

### What's New in `v2.0.0`
- **Physical Modeling Instruments (`dsp/phys_model.blood`)** — 8-voice **Extended Karplus-Strong Electric Guitar & Picked Metal Bass** (fractional delay tuning, comb pick-position filtering, Palm Mute / Dead-Ghost / Pinch Harmonic articulations) and a 12-voice **9-Drawbar Cathedral Pipe & B3 Rock Organ** with a dual-speed stereo **Leslie Rotary Speaker** (`Slow 0.8 Hz` / `Fast 6.2 Hz`).
- **Studio FX V2 (`dsp/studio_fx_v2.blood`)** — 40-tap **Sparse Velvet-Noise Convolution Hall Reverb** (`Gothic Cathedral`, `Scoring Stage`, `80s Gated Room`, `VGM Cavern`), 2-band LR4 **Harmonic Mastering Exciter**, and an **8-Band ZDF SVF Cyber Vocoder / Formant Talk-Box**, plus **8 One-Click Studio Track FX Chains**.
- **Hardware Tracker Importers (`core/tracker_import.blood`)** — Zero-dependency pure-Blood binary importers for **Amiga ProTracker `.mod`** (4/6/8-channel M.K./FLT4/6CHN/8CHN) and **FastTracker II `.xm`** (RLE-packed patterns, tempo/BPM commands, multi-track note extraction).
- **Music Theory, Twin-Guitar Scale Harmonizer & Playable ASCII Guitar Tab Exporter (`core/music_theory.blood`)** — Diatonic scale harmonizer (`+3rd` / `+6th`), **6 VGM/Metal Progression Generators** (`JRPG Boss`, `Gothic Baroque`, `Melodeath`, `Djent Poly`, `Power Metal`, `Cyber Synthwave`), one-click **Humanize** (per-track & full-song velocity/timing/gate), and playable 6/7/8-string **ASCII Guitar Tablature (`.txt`) export** with articulation markers (`PM`, `x`, `<n>`).
- **Hardware MIDI Output & Live DSP CPU Telemetry** — Cross-platform C23 **Hardware MIDI Output** (`winmm midiOut` / ALSA RawMIDI) with per-track MIDI channel routing (`Ch 1–16`) and a live microsecond-timed **DSP CPU % meter** in the studio header bar.
- **3 Flagship V2 Artist Demo Songs (`core/presets_v2.blood`)** — *Nocturne Gothic V2* (148 BPM, E Harmonic Minor — Baroque Organ, SNES Dark Cavern, Dual-Cab Rhythm), *Chrono SNES Overworld V2* (116 BPM, 3/4 Waltz — Aether Harp, NES Triangle, GB DMG Wave & SNES Warm Hall), and *Cyber Industrial Boss V2* (138 BPM, E Phrygian — BFG Chainsaw Bass, Argent Djent, Polivoks Demon & 4× Ratchet Industrial Drums).

### Synthesizers & Retro Chiptune Engines
- **`RequiemSynth` — 64-Partial Additive + 4-Op FM + Argent Metal Hyper-Engine**
  - **64-Partial Harmor-Inspired Additive Core** with timbre morph, even/odd harmonic bias, harmonic slope, prism, harmonizer, pluck, unison detune/pan spread, and **WAV spectral resynthesis**.
  - **True Stereo 4-Operator FM Core** (`DX Dual`, `YM2612 4-Op Serial`, `Genesis Dual-Pair`, `OPL3 3-Mod -> Carrier`) with operator self-feedback.
  - **Argent Metal Hyper-Engine** featuring a 150 Hz parallel sub-bass split, hard-sync, ring modulation, pitch-drop envelope, Polivoks/ZDF multi-mode filter, 3-band morphing vowel formant bank, Serge wavefolder, Bode frequency-shifter horror effects, and a dual multi-wave LFO modulation matrix.
  - **46 Factory Presets** spanning modern metal, Argent industrial, physical modeling guitar/bass, cathedral/Leslie organs, cinematic brass/choir, and retro consoles, plus custom user preset saving.
- **Hardware-Accurate Sega Genesis `.vgm` v1.70 & DefleMask `.dmp` v11**
  - Full **10-voice Sega Genesis export**: 6-channel **YM2612 FM** + **Channel 6 8-bit PCM DAC** (with automatic 11,025 Hz custom WAV-to-DAC drum bank resampling) + **SN76489 PSG** 3-tone melodic overflow & noise channel + **GD3 UTF-16LE** metadata tags.
  - Native **DefleMask `.dmp` v11** FM patch **importer & exporter** for sharing patches directly with hardware trackers.
- **Real-Time SNES S-DSP Echo/BRR & NES 2A03 / Game Boy DMG Chip Engine (`dsp/retro_chip.blood`)**
  - **Sony S-DSP (SPC700) FX Module**: 4-bit BRR ADPCM block quantizer + 32 kHz 4-point Gaussian interpolation shimmer + **BIBO-stable 8-tap programmable FIR Stereo Echo** (`Warm Hall`, `Dark Cavern`, `Bright Arcade`, `Dreamy Comb`).
  - **8-Voice Polyphonic NES 2A03 + Game Boy DMG Chip Synth**: PolyBLEP NES Pulse (`12.5/25/50/75%`), 4-bit stepped Triangle bass, 15-bit LFSR Noise (white + 93-step metallic), 4-bit DMG Wave RAM, and 1-bit NES DPCM crunch (with FL Slide & Pitch-Bend/Mod-Wheel support), plus a hardware-clocked **60 Hz NTSC / 50 Hz PAL Chiptune Arpeggiator** (`0xy` tracker codes & live held-chord mode).
- **18-Piece Metal & VGM Drum Kit Roll + 20 Procedural Drum/SFX Voices**
  - Unified General MIDI drum roll (`36–53`) with hi-hat choke, per-voice expression, and 1-click metal grooves (**Double-Kick**, **Blast Beat**, **Breakdown**, **Tom Fill**).

### Guitar, Bass, Neural Amp & Studio Mixing Console
- **CryptAmp 4×, True Stereo Neural Amp Modeler (`.nam`) & Dual-Cab IR Blender**
  - **Zero-dependency C23 `.nam` inference engine** (`WaveNet` + `LSTM` for Tone3000 captures) with sample-rate matching and pre-NAM noise gate.
  - **4× Oversampled 5150 Tube Preamp** with TS808 boost, noise gate, and 3-band tone stack.
  - **Zero-Latency Dual-Cab FIR IR Blender** with built-in **Mesa OS 4×12 V30**, **Marshall 1960B Greenback**, and **Engl/Uberkab 4×12** IRs plus custom `.wav` IR loading, equal-power A/B blend, **True Stereo Split** (`L = Cab A`, `R = Cab B`), sub-sample micro-delay phase alignment (`0–2 ms`), and polarity flip (`Ø`).
- **CryptBass & Homemade Per-Track FX Rack**
  - **CryptBass** Darkglass-style 250 Hz split-band bass grit, **Live 32-Band FFT Spectrum + 4-Band Parametric EQ** (with **Dynamic 190 Hz Palm-Mute Mud-Tamer**), **Channel Strip Utility**, **Sidechain Kick Ducking**, **Stereo ADT Double-Tracker**, **VGM Bitcrusher**, **Drum Smash**, **Tempo-Synced Ping-Pong Delay**, and **Modulated FDN Gothic Hall Reverb**.
- **Broadcast-Grade Mastering & Sub-Mix Console**
  - Dedicated **Drum**, **Guitar** (with live Mud-Tamer GR meter), and **VGM/Synth** sub-mix buses plus shared Hall Reverb & Ping-Pong Delay aux returns.
  - **Exact ITU-R BS.1770-4 K-Weighted LUFS** (Momentary & Short-Term) + **12-tap 4× Kaiser-Sinc `dBTP` True-Peak Limiter** + **3-Band Master Dynamic Bus Sculptor** (`<180 Hz` sub tightener, `2.5–5 kHz` fizz tamer, `>8 kHz` VGM air limiter) with color-coded live GR telemetry, Mono/TV Mix-Check, and **Reference Track A/B Comparator**.

### VST2/VST3 Hosting, Macros, Automation & Guitar Keyswitches
- **Native 64-Bit VST2 & VST3 Instruments, FX Inserts, Live Parameter Discovery & 4 Macro Knobs**
  - Zero-dependency C23 host (`native/c/requiem_vst.c`) with editor GUIs on dedicated COM STA threads, lock-free audio-thread parameter automation (`IParameterChanges` / `IParamValueQueue`), **live parameter discovery**, **4 automatable Macro Knobs per track**, full plugin state persistence, odd-meter transport sync, and 1-click **Zero-Latency Track Freeze / Bounce-in-Place** (`F`).
- **Multi-Lane Automation with Tension Curves, Step/Hold, LFO & Pinned Playlist Clips**
  - Independent automation lanes per track (`Volume`, `Pan`, `Filter Cutoff`, `Drive / Amp`, `Reverb Mix`, `Delay Mix`, `Pitch Bend`, `Mod Wheel`, `Macro 1–4`, and live `VST Param`) with **Bezier tension curves**, **Step/Hold mode**, **tempo-synced LFO shapes** (`Sine / Tri / Saw / Square`), clip shifting, pinned Playlist curve overlays, and high-resolution live gesture recording.
- **Guitar Articulations & Pro Keyswitch Profiles**
  - Per-note articulations (**Normal / Palm Mute / Dead-Ghost / Pinch Harmonic**) with automatic keyswitch emission and Piano Roll highlights for **Standard (`C0`)**, **Ample Metal**, **Shreddage 3**, and **Odin II**, plus alternate-picking micro-humanization and MIDI export baking.

### Composition, Guitar Tab, Multi-Take Comping & File Importers
- **Piano Roll, Live Chord Detector, Note Ratchet/Probability, Step Sequencer & Guitar Tab Strip**
  - Draw, Select, Erase, Slice, **FL Slide Notes**, **Live Chord Name Detector** (`Em9`, `B7#9`, `C/E`, `E5`), per-note **Ratchet / Stutter Roll (`1x–8x`)** & **Note Probability (`5–100%`)**, **Scale Lock**, **Euclidean Polyrhythm & Chord/Riff Stampers**, ghost notes, 24-step Undo/Redo, **Power Tools**, and an interactive **Multi-Tuning Guitar Tab Strip**.
- **Odd-Meter Multi-Clip Playlist, Group Move/Glue & VGM Loop Audition**
  - True odd-meter bar-map & tempo/time-signature automation (`4/4`, `7/8`, `6/8`, `5/4`, `3/4`), Shift+Click **multi-clip selection & group move**, 1-click **Consolidate / Glue**, color-coded **Section Markers**, **Unique** pattern branching, 1-bar REC count-in, metronome, tap tempo, and **`LoopTest`**.
- **Multi-Take Loop Recording, Swipe Comping, WSOLA Warp & Audio→MIDI**
  - **Multi-Take Loop Recording** automatically stacks loop passes onto an `AudioClip` with **Swipe Comping** (5 ms raised-cosine micro-crossfades across comp seams), **Pitch-Locked WSOLA Time-Stretching**, **Transient AudioClip Slicer -> `.prismkit`**, **One-Click Audio→MIDI Riff Transcriber & Drum Trigger**, and a built-in **YIN Chromatic Guitar Tuner** (`45–1200 Hz`).
- **Native Importers & Verified Free Sound Packs**
  - Pure-Blood importers for **Guitar Pro 5 (`.gp5`)**, **FL Studio (`.flp` / Harmor `.fst`)**, **Standard MIDI (`.mid`)** (full odd-meter & CC/Pitch-Bend roundtrip), **SFZ v1/v2 (`.sfz`)**, and **`.prismkit`**.
  - 1-click HTTPS Sound Pack Manager ([PACKS.md](PACKS.md)) with **FIPS 180-4 SHA-256 verification**, Zip-Slip traversal protection, and audio-only allowlists.

### Portable Project Bundles & Multi-Format Export
- **Collect All & Save Portable Bundles (`core/bundle.blood`)**
  - Packages a self-contained project folder (`<project>.requiem`, `assets/`, and `bundle_manifest.json`) gathering every referenced Sampler WAV, AudioClip, custom Cab IR, `.nam` model, and portable `.prismkit` with path deduplication, collision-safe naming (`_2`, `_3`), and cross-platform Windows/Linux relative-path resolution (system `.vst3`/`.dll` binaries are never copied).
- **Studio & Game-Engine Export**
  - Pure-Blood encoders for **WAV 16/24/32-bit Float** (with RIFF `smpl` Sampler Loop Chunk for Unity/Unreal/FMOD/Wwise) and **AIFF 16-bit**, plus `ffmpeg` export to **MP3 (320k)**, **OGG Vorbis** (with `LOOPSTART`/`LOOPLENGTH` tags), **FLAC**, and **M4A**, including 1.0s tail wrap-mixing and **Split Stems**.

---

## Building & Running

### Prerequisites
- **[Blood `v0.0.26+`](https://github.com/anomalyco/blood/releases)** on `PATH`
- **LLVM Clang 16+ & `lld`** (`lld-link` on Windows)
- **Windows 10/11 (x64)** for native Vulkan 1.3 UI + `waveOut`/`waveIn`, or **Linux (x64)** with dynamic Vulkan 1.3 (`libvulkan.so.1`) + X11 (`libX11.so.6`) + ALSA/PipeWire (`libasound.so.2`) — zero link-time dev SDKs required
- Optional: **`ffmpeg`** on `PATH` for MP3 / OGG / FLAC / M4A export

### Build, Test & Launch
```powershell
blood check
blood test
blood build requiem_app.main -o requiem.exe
.\requiem.exe
```

### Headless CLI Renders & Verification
```powershell
.\requiem.exe --headless-render preview.png --frames 3
.\requiem.exe --render-wav cyberspace.wav
.\requiem.exe --render-boss boss_metal.wav
.\requiem.exe --render-export ogg boss_loop.ogg
```

## Project Layout

| Directory | Description |
| :--- | :--- |
| `core/` | Pure-Blood project model, JSON codec, **Collect All & Save** bundler, `.mod`/`.xm` tracker importers, `music_theory` harmonizer/tab exporter, `presets_v2`, `.vgm`/`.dmp`, `.gp5`, `.flp`/`.fst`, `.mid`, `.sfz`, `.prismkit`, and sound pack manifest |
| `dsp/` | Real-time audio engine, `RequiemSynth`, `phys_model` (Karplus Guitar/Bass & Pipe/Leslie Organ), `studio_fx_v2` (Velvet Hall / Exciter / Vocoder), CryptAmp/CryptBass, Dual-Cab IR convolver, WSOLA stretch, Audio→MIDI, BS.1770-4 LUFS & 4× Sinc True-Peak mastering |
| `native/` | Zero-dependency C23 bridges for dynamic Vulkan 1.3 UI (Windows & Linux), `waveOut`/`waveIn` & ALSA audio, MIDI I/O, VST2/VST3 host, and WaveNet/LSTM `.nam` inference |
| `app/` | Studio UI, Piano Roll, Guitar Tab Strip, Playlist, Mixer Console, FX Rack, and Export/Bundle workflows |
| `assets/` | Bundled demo projects and retro 16-bit/8-bit `.prismkit` suites |
