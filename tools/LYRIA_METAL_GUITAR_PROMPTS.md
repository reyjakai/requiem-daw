# Google Lyria — AI Death Metal & Power Metal Guitar Prompt Pack

Generate studio-grade single-note guitar tones in **Google Lyria** (clean DI to run through RequiemDAW's **CryptAmp + 4×12 Cab + Stereo Double-Tracker**, OR pre-amped high-gain tones!), then run **`tools/lyria_guitar_forge.py`** to turn them into a **chromatic, pitch-detected, velocity-layered `.prismkit` guitar instrument**!

```powershell
python tools/lyria_guitar_forge.py --input .\my_lyria_guitars --name "Lyria_Death_Guitar" --style raw
```

> **Pro Tip:** Use **`--style raw`** with clean/lightly-driven DI Lyria notes so you can stack power chords cleanly and run them through RequiemDAW's live **CryptAmp + 4×12 Metal Cab + Stereo Double-Tracker** without intermodulation mud!

---

## Rig A: Death Metal 7/8-String Guitar (Drop-G / Drop-A / E-Standard)

- **Clean DI Single Notes (Best for CryptAmp!)** (`death_di_notes.mp3`):
  > `Isolated solo electric guitar direct input soundcheck, active humbucker bridge pickup, slow single sustained notes ascending chromatically from low E2 to high E4 with two seconds of silence between each note, crisp heavy pick attack, completely dry studio DI signal, no drums, no bass, no reverb, no backing track, no vocals.`
- **Heavy Palm-Muted Chugs** (`death_palm_chugs.mp3`):
  > `Isolated solo high-gain death metal 7-string electric guitar soundcheck, tight percussive palm-muted single low notes on E2, F2, G2, A2, and B2 spaced one second apart, crushing scooped modern metal distortion through 4x12 cabinet, solo guitar only, no drums, no bass, no vocals.`
- **Brutal Pinch Harmonics & Squeals** (`death_pinch.mp3`):
  > `Isolated heavy metal electric guitar pinch harmonic squeals on E4, G4, A4, and B4 spaced two seconds apart, screaming high-gain tube amp sustain, solo electric guitar only, no drums, no bass, no vocals.`

---

## Rig B: Power Metal Rhythm & Neoclassical Shred Lead Guitar

- **Bright Crunch Rhythm Notes** (`power_rhythm.mp3`):
  > `Isolated solo power metal electric guitar soundcheck through bright British tube amplifier, crisp sustained single notes from E2 up to E4 spaced two seconds apart with tight pick attack and harmonic sustain, solo electric guitar only, no drums, no bass, no synth, no vocals.`
- **Soaring Neoclassical Shred Lead** (`power_lead.mp3`):
  > `Isolated solo power metal lead electric guitar soundcheck, singing neck and bridge pickup single sustained notes from E3 to E5 spaced two seconds apart with smooth expressive vibrato and creamy high-gain overdrive, solo electric guitar only, no drums, no bass, no vocals.`

---

## Using Your Forged AI Guitar in RequiemDAW

1. Run `python tools/lyria_guitar_forge.py --input .\your_clips --name "Lyria_Power_Guitar" --style raw`.
2. In **RequiemDAW**, click **`Ref`** in Browser → **Portable Kits** → load onto a track.
3. Click **`FX`** on the track → enable **CryptAmp (Metal + 4×12)** + dial **`Double Track`** to `0.65` for an instant dual-tracked wall-of-sound rhythm guitar (or add **`Ping-Pong Delay` + `Hall Reverb`** for soaring Power Metal leads!).
