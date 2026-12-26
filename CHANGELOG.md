# Changelog

All notable changes to **RequiemDAW** are documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

---

## [2.0.0]

### Added

#### Hardware Tracker Importer
- **Amiga ProTracker (`.mod`) & FastTracker II (`.xm`) Importer** — Native Pure-Blood parser converting multi-channel hardware tracker modules (patterns, notes, BPM/tempo, and tracker commands) directly into editable RequiemDAW projects.

#### Physical-Modeling Instruments
- **Karplus-Strong Physical-Modeling Guitar & Bass Engine** — Real-time plucked-string waveguide synthesis with pick-position excitation, damping, palm-mute absorption, and expressive metal/VGM string dynamics.
- **9-Drawbar Cathedral & Leslie Rotary Organ** — Additive tonewheel/pipe drawbar organ engine with built-in dual-rotor Leslie speaker cabinet modulation (chorale/tremolo speed morphing).

#### Next-Generation Studio DSP FX
- **Velvet-Noise Convolution Reverb** — Ultra-dense, low-CPU sparse velvet-noise impulse response reverb for lush halls, cathedrals, and scoring stages.
- **Harmonic Mastering Exciter** — Frequency-selective even/odd harmonic air and presence enhancer for mix buses and final mastering.
- **Cyber Vocoder** — Multi-band spectral envelope follower and carrier vocoder for industrial, synthwave, and sci-fi boss sound design.

#### Composition & Guitar Tab Power Tools
- **Twin-Guitar Scale Harmonizer** — One-click diatonic `+3rd` and `+6th` twin-lead harmony generator locked to the active song key and scale.
- **Chord Progression Generator** — Scale-aware VGM, gothic, and metal chord progression stamper for rapid arrangement sketching.
- **ASCII Guitar Tab Exporter** — Exports track/pattern guitar parts directly to clean, readable 6/7/8-string ASCII guitar tablature aligned to the active tuning.

#### Hardware I/O & Live Performance Telemetry
- **Hardware MIDI Out** — Real-time external MIDI output routing for driving hardware synthesizers, retro sound modules, and outboard rigs.
- **Live DSP CPU Telemetry** — Real-time audio-thread DSP load percentage and headroom monitoring directly in the studio transport header.

#### V2 Artist Templates & One-Click Studio FX Chains
- **3 Brand-New V2 Artist Demo Projects** (`core/presets_v2.blood`):
  - **Castlevania Gothic V2 (148 BPM, 4/4)** — `Boss Organ` with SNES S-DSP `Dark Cavern` 8-tap FIR Echo, `CryptAmp Rhythm` with Palm Mute & Pinch Harmonic articulations + Dual-Cab Stereo Split, `Metal Bass` with CryptBass Darkglass grit, 18-piece `Metal Drum Kit` with Cathedral Intro / Double-Kick / Blast Beat sections, and `Cathedral Intro` / `Vampire Shred` / `Boss Climax` section markers.
  - **Chrono SNES Overworld V2 (116 BPM, 3/4)** — Nostalgic 16-bit JRPG waltz featuring `Aether Harp`, `Cathedral Elysium`, `NES 4-Bit Triangle Bass`, and `Game Boy DMG Wave Lead` bathed in SNES S-DSP `Warm Hall` 8-tap FIR Echo and 4-bit BRR shimmer.
  - **Cyber Industrial Boss V2 (138 BPM, 4/4)** — Argent industrial showcase combining `BFG Chainsaw Bass`, `Argent Djent`, `Polivoks Demon`, 4x `Note.ratchet` stutter fills, 75% `Note.probability` glitch hi-hats, and tempo-synced `AutomationLane` LFO filter wobble.
- **8 One-Click Studio Track FX Chain Presets (`TrackChainKind`)** — `5150 Djent Tight`, `Dual-Cab Stereo Shred`, `Darkglass Clank Bass`, `SNES Chrono Warm Hall`, `SNES Gothic Dark Cavern`, `Metal Drum Smash Bus`, `VGM 8-Bit Arcade Crunch`, and `Mastering Clean Polish`.

---

## [1.0.0]

### Added

#### Native Studio Core & GPU Interface
- **Single Native Blood + C23 Binary** — Direct3D 12 + DirectWrite GPU UI with 2x Retina DPI typography, custom machined vector knobs, vertical faders, segmented LED VU meters, live Header Master Oscilloscope, Stereo Goniometer, and Phase Correlation meter.
- **Cross-Platform Audio Backends** — Windows `waveOut`/`waveIn` and Linux ALSA/PipeWire (`libasound.so.2`) audio support plus headless CLI rendering (`--headless-render`, `--render-wav`, `--render-boss`, `--render-export`).

#### Synthesizers & Retro Chiptune Engines
- **`RequiemSynth`** — 64-partial Harmor-inspired additive core (with WAV spectral resynthesis), true stereo 4-Operator FM core (`DX Dual`, `YM2612 4-Op Serial`, `Genesis Dual-Pair`, `OPL3`), and Argent Metal Hyper-Engine (150 Hz parallel sub-bass split, hard-sync, ring mod, Polivoks/ZDF multi-mode filter, 3-band vowel formant bank, Serge wavefolder, Bode frequency shifter, dual LFO matrix) with **42 factory presets** and custom preset saving.
- **Sega Genesis `.vgm` v1.70 & DefleMask `.dmp` v11** — Full 10-voice hardware export (6-channel YM2612 FM + Channel 6 8-bit 11,025 Hz PCM DAC + SN76489 PSG + GD3 UTF-16LE metadata tags) and native `.dmp` v11 FM patch import/export.
- **SNES S-DSP Echo/BRR & NES 2A03 / Game Boy DMG Chip Engine** — 4-bit BRR ADPCM + 32 kHz 4-point Gaussian shimmer + BIBO-stable 8-tap FIR Stereo Echo (`Warm Hall`, `Dark Cavern`, `Bright Arcade`, `Dreamy Comb`), 8-voice NES/DMG chip synth, and hardware-clocked 60 Hz NTSC / 50 Hz PAL `0xy` arpeggiator.
- **18-Piece Metal & VGM Drum Kit + 20 Procedural Drum/SFX Voices** — Unified GM drum roll (`36–53`) with hi-hat choke and 1-click metal grooves (`Double-Kick`, `Blast Beat`, `Breakdown`, `Tom Fill`).

#### Guitar, Bass, Neural Amp & Broadcast Mastering Console
- **CryptAmp 4x, True Stereo Neural Amp Modeler (`.nam`) & Dual-Cab IR Blender** — Zero-dependency C23 `.nam` (`WaveNet` + `LSTM`) engine, 4x oversampled 5150 preamp + TS808 boost, and zero-latency Dual-Cab FIR IR Blender (Mesa OS 4x12 V30, Marshall 1960B Greenback, Engl/Uberkab 4x12, custom `.wav` IRs, True Stereo Split, `0–2 ms` phase alignment, and polarity flip).
- **Per-Track Studio FX Rack** — CryptBass 250 Hz split-band bass grit, live 32-band FFT + 4-band Parametric EQ with Dynamic 190 Hz Palm-Mute Mud-Tamer, Channel Strip Utility, Sidechain Kick Ducking, Stereo ADT Double-Tracker, VGM Bitcrusher, Drum Smash, Tempo-Synced Ping-Pong Delay, and Modulated FDN Gothic Hall Reverb.
- **Broadcast-Grade Mastering & Sub-Mix Console** — Drum, Guitar, and VGM/Synth sub-mix buses, shared Hall Reverb & Ping-Pong Delay aux returns, exact ITU-R BS.1770-4 K-Weighted LUFS metering, 12-tap 4x Kaiser-Sinc `dBTP` True-Peak Limiter, 3-Band Master Dynamic Bus Sculptor, Mono/TV Mix-Check, and Reference Track A/B Comparator.

#### VST2/VST3 Hosting, Automation & Guitar Articulations
- **Native 64-Bit VST2/VST3 Host** — Dedicated COM STA editor windows, lock-free parameter automation, live parameter discovery, 4 automatable Macro Knobs per track, plugin state persistence, odd-meter transport sync, and Zero-Latency Track Freeze / Bounce-in-Place.
- **Multi-Lane Automation** — Bezier tension curves, Step/Hold mode, tempo-synced LFO shapes (`Sine / Tri / Saw / Square`), clip shifting, pinned Playlist overlays, and 1/32-beat live MIDI gesture recording.
- **Guitar Articulations & Pro Keyswitch Profiles** — Normal, Palm Mute, Dead/Ghost, and Pinch Harmonic articulations with automatic keyswitches for Standard (`C0`), Ample Metal, Shreddage 3, and Odin II plus alternate-picking humanization.

#### Composition, Recording, Importers & Portable Bundles
- **Piano Roll & Guitar Tab Strip** — FL Slide notes, Live Chord Name Detector, Note Ratchet (`1x–8x`), Note Probability (`5–100%`), Scale Lock, Euclidean Polyrhythm & Chord/Riff Stampers, Power Tools, 24-step Undo/Redo, and interactive multi-tuning Guitar Tab Strip.
- **Odd-Meter Multi-Clip Playlist** — True multi-meter bar map (`4/4`, `7/8`, `6/8`, `5/4`, `3/4`), multi-clip selection & group move, Consolidate/Glue, Section Markers, Make Unique, REC count-in, metronome, tap tempo, and `LoopTest`.
- **Multi-Take Loop Recording & Audio Tools** — Stacked audio takes with 5 ms raised-cosine Swipe Comping, pitch-locked WSOLA time-stretching, Transient Slicer to `.prismkit`, Audio-to-MIDI Riff Transcriber & Drum Trigger, and YIN Chromatic Guitar Tuner.
- **Native Importers & Verified Sound Packs** — Pure-Blood importers for `.gp5`, `.flp`/`.fst`, `.mid`, `.sfz`, and `.prismkit`, plus SHA-256 verified Sound Pack Manager.
- **Collect All & Save & Multi-Format Export** — Portable self-contained `.requiem` bundles (`core/bundle.blood`), pure-Blood WAV (16/24/32-bit float with RIFF `smpl` loop chunks) & AIFF export, plus MP3/OGG (`LOOPSTART`/`LOOPLENGTH`)/FLAC/M4A & Split Stems export.
