# Google Lyria — AI Metal Drum Machine Prompt Pack

Copy-paste these prompts directly into **Google Lyria** to generate isolated studio metal drum hits AND wild AI sound effects, then feed the downloaded `.mp3` / `.wav` clips into **`tools/lyria_drum_forge.py`** to forge a playable, multi-velocity, round-robin **`.prismkit`** drum machine inside **RequiemDAW**!

> **Pro Tip:** Naming each downloaded file with its piece keyword (like `kick.mp3`, `snare.mp3`, `china.mp3`, `boom.mp3`) automatically maps it to the exact GM pitch (`36–53`) in RequiemDAW's Drum Kit Roll, slices every hit to the exact zero-crossing attack, sorts soft → hard hits into **3 velocity layers**, and enables **Round-Robin** anti-machine-gun playback!

---

## Kit A: Studio Modern Metal / Djent Drum Kit (Per-Piece Prompts)

Download each clip into a folder (e.g. `lyria_metal_kit/`) using the filename shown, then run:
```powershell
python tools/lyria_drum_forge.py --dir .\lyria_metal_kit --name "Lyria_Modern_Metal" --metal-polish --demo-wav preview.wav
```

| Filename | GM Note | Paste Into Google Lyria |
| --- | --- | --- |
| `kick.mp3` | `36` M.Kick | `Isolated modern metal bass drum soundcheck, single triggered kick drum hits spaced one second apart, clicky plastic beater attack and tight sub punch, dry studio booth, no other instruments, no melody, no bass, no guitar, no vocals.` |
| `snare.mp3` | `38` M.Snare | `Isolated heavy metal steel snare drum soundcheck, single loud rimshot and crack snare hits spaced one second apart ranging from soft ghost notes to crushing slams, crisp snare wires, tight studio room, solo drum only, no music, no bass, no vocals.` |
| `hat_closed.mp3` | `42` ClHat | `Isolated tight closed metal hi-hat soundcheck, crisp dry metallic chick hits spaced half a second apart, sharp stick attack, studio close mic, solo cymbal only, no kick, no snare, no music, no vocals.` |
| `hat_open.mp3` | `46` OpHat | `Isolated heavy metal open hi-hat cymbal soundcheck, loud washing sizzle hits spaced two seconds apart letting each hit ring out, bright aggressive metal cymbals, solo cymbal only, no music, no vocals.` |
| `tom_hi.mp3` | `45` HiTom | `Isolated metal high rack tom drum soundcheck, punchy resonant single tom hits spaced one second apart, heavy stick attack, dry studio close mic, solo drum only, no music, no vocals.` |
| `tom_mid.mp3` | `43` RkTom | `Isolated metal medium rack tom drum soundcheck, deep thunderous single tom hits spaced one second apart, tight studio room, solo drum only, no music, no vocals.` |
| `tom_floor.mp3` | `41` FlrTom | `Isolated massive metal floor tom drum soundcheck, booming low-tuned single floor tom strikes spaced two seconds apart, powerful attack and resonant decay, solo drum only, no music, no vocals.` |
| `crash.mp3` | `49` Crash | `Isolated heavy metal crash cymbal soundcheck, explosive single cymbal crashes spaced three seconds apart letting each decay cleanly, bright shimmering stereo overhead mics, no other drums, no music, no vocals.` |
| `china.mp3` | `52` China | `Isolated metalcore trash china cymbal soundcheck, aggressive raw trashy metallic china cymbal hits spaced two seconds apart, fast explosive bite, close stereo studio mics, solo cymbal only, no music, no vocals.` |
| `ride.mp3` | `51` Ride | `Isolated heavy metal ride cymbal bell soundcheck, piercing glassy ping hits on the ride bell spaced one second apart, metallic ring, solo cymbal only, no music, no vocals.` |
| `boom.mp3` | `53` Boom | `Isolated cinematic sub-bass drop and boss impact boom sound effects spaced three seconds apart, massive low-frequency punch and dark rumble, solo sound effects only, no melody, no vocals.` |

---

## Kit B: "Scrapyard Hell" — Wild AI Sound-Effects Metal Drum Machine

Want something truly crazy (Mick Gordon / Doom / Nine Inch Nails industrial metal)? Generate **non-drum sound effects** and turn them into a playable metal drum kit! Save into `lyria_sfx_kit/` and run:
```powershell
python tools/lyria_drum_forge.py --sfx-machine .\lyria_sfx_kit --name "Lyria_Scrapyard_SFX" --metal-polish --demo-wav sfx_preview.wav
```
Or name them `kick_cannon.mp3`, `snare_anvil.mp3`, `china_sword.mp3`, `boom_thunder.mp3` and use `--dir` to pin each sound effect to an exact drum pad!

- **Kick (`kick_cannon.mp3`)**: `Isolated heavy industrial hydraulic press slams and distant artillery cannon thumps spaced one second apart, huge sub-bass impact, punchy dry sound effects only, no music, no vocals.`
- **Snare (`snare_anvil.mp3`)**: `Isolated blacksmith hammer striking a heavy steel anvil and shotgun blast cracks spaced one second apart, ferocious metallic crack and ring, dry foley sound effects only, no music, no vocals.`
- **Hi-Hat (`hat_closed_chain.mp3`)**: `Isolated sharp metallic chain whips, knife scrapes, and ratchet clicks spaced half a second apart, crisp high-frequency percussive foley sound effects only, no music, no vocals.`
- **China / Crash (`china_sword.mp3`)**: `Isolated dramatic broadsword clashes, smashing scrap sheet metal, and industrial steel girder drops spaced two seconds apart, harsh bright metallic impacts, foley sound effects only, no music, no vocals.`
- **Boss Drop (`boom_thunder.mp3`)**: `Isolated massive thunderclap cracks and seismic explosion bass drops spaced three seconds apart, raw cinematic foley sound effects only, no music, no vocals.`

---

## Kit C: 1-Clip Speedrun Shortcut (`--auto-classify`)

Only want to generate **ONE** clip in Google Lyria? Use this prompt, download the clip, and let the spectral auto-classifier split every piece for you:

> `Solo modern heavy metal acoustic drum kit soundcheck demonstration. Isolated individual hits with silence between them: four punchy triggered kick drums, four loud crack snare drums, three descending rack and floor toms, four crisp hi-hats, two explosive crash cymbals, two trashy china cymbals. Dry studio mix, drums only, no guitar, no bass, no synth, no vocals.`

Then run:
```powershell
python tools/lyria_drum_forge.py --auto-classify .\lyria_soundcheck.mp3 --name "Lyria_Quick_Metal" --metal-polish --demo-wav quick_preview.wav
```

---

## Using Your Forged Kit in RequiemDAW

1. The forge automatically saves your `.prismkit` straight into `%APPDATA%\RequiemDAW\kits\`.
2. In **RequiemDAW**, click **`Ref`** in the top-left **Browser** → open **Portable Kits** → click **`+`** (or load it on a VST/Kit track).
3. Your Piano Roll automatically switches to the **18-piece GM Metal Drum Pad Roll** (`M.Kick`, `M.Snare`, `FlrTom`, `ClHat`, `RkTom`, `HiTom`, `OpHat`, `Crash`, `Ride`, `China`, `Boom`), with **Round-Robin** anti-machine-gun playback, **3-layer velocity response**, **Hi-Hat Choke**, and 1-click **Double-Kick / Blast Beat / Breakdown / Tom Fill** grooves!
