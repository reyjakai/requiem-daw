#!/usr/bin/env python3
"""
RequiemDAW — Lyria AI Metal Drum Machine Forge
==============================================
Turns downloaded Google Lyria audio clips (WAV/MP3/M4A/OGG/FLAC) into a
multi-velocity, round-robin `.prismkit` (`PRMKIT01`) Metal Drum Machine that
loads directly inside RequiemDAW's GM Metal Drum Kit Roll (pitches 36..53)!

Zero GPU required — pure CPU NumPy + ffmpeg (< 1 second per kit).

Modes:
  1. Per-piece folder (best studio control — multi-velocity + round-robin):
       python tools/lyria_drum_forge.py --dir ./my_lyria_hits --name "Lyria_Metal_Kit"

  2. Single-clip auto-classifier (drop 1 Lyria drum soundcheck or drum loop):
       python tools/lyria_drum_forge.py --auto-classify ./lyria_drums.mp3 --name "Lyria_Auto_Metal"

  3. Wild AI SFX Machine (turn gunshots, anvils, sword clashes, explosions into a kit!):
       python tools/lyria_drum_forge.py --sfx-machine ./lyria_sfx_folder --name "Lyria_Scrapyard_SFX"

Options:
  --out <path.prismkit>  Output path (default: %APPDATA%/RequiemDAW/kits/<name>.prismkit)
  --metal-polish         Apply metal drum mastering (30Hz HPF, transient snap, soft tape sat)
  --demo-wav <out.wav>   Render a 180 BPM double-kick + breakdown demo beat using the forged kit!
  --export-wavs <dir>    Also dump every individual sliced & cleaned hit as a .wav file
"""

from __future__ import annotations

import argparse
import json
import math
import os
import re
import struct
import subprocess
import sys
import wave
from dataclasses import dataclass
from pathlib import Path
from typing import Dict, List, Optional, Tuple

import numpy as np

SR = 44100
AUDIO_EXTS = {".wav", ".mp3", ".m4a", ".ogg", ".flac", ".aac", ".webm", ".opus", ".aiff"}

# Exact GM Pitch Map matching RequiemDAW's Drum Kit Roll (core/model.blood: 36..53)
GM_PIECES: List[Tuple[int, str, str, float, List[str]]] = [
    # (midi_note, key, label, max_dur_sec, filename_keywords)
    (36, "kick",        "M.Kick",   0.55, ["kick", "bd", "bassdrum", "doublekick", "double_kick", "subkick", "trigger"]),
    (37, "kick808",     "808",      0.95, ["808", "sub808", "subdrop", "sub_drop"]),
    (38, "snare",       "M.Snare",  0.65, ["snare", "sd", "rimshot", "rim", "gunshot", "crack"]),
    (39, "clap",        "Clap",     0.45, ["clap", "handclap", "slap"]),
    (40, "esnare",      "E.Snare",  0.50, ["esnare", "tight_snare", "ghost", "sidestick"]),
    (41, "tom_floor",   "FlrTom",   0.95, ["floor", "floortom", "lowtom", "low_tom", "tom3", "tom_low"]),
    (42, "hat_closed",  "ClHat",    0.22, ["closed", "clhat", "chh", "hihat_c", "hat_c", "hihat", "hh"]),
    (43, "tom_mid",     "RkTom",    0.75, ["rack", "midtom", "mid_tom", "tom2", "tom_mid", "tom"]),
    (44, "chip_kick",   "8bKick",   0.35, ["chipkick", "8bit_kick", "nes_kick", "pedal"]),
    (45, "tom_hi",      "HiTom",    0.65, ["hitom", "hi_tom", "hightom", "high_tom", "tom1", "tom_hi"]),
    (46, "hat_open",    "OpHat",    0.85, ["open", "ophat", "ohh", "hihat_o", "hat_o", "sizzle"]),
    (47, "chip_snare",  "8bSnr",    0.35, ["chipsnare", "8bit_snare", "anvil", "clang", "metallic"]),
    (48, "chip_hat",    "8bHat",    0.25, ["chiphat", "8bit_hat", "chain", "chainsaw", "scrape"]),
    (49, "crash",       "Crash",    2.20, ["crash", "cymbal", "splash", "swell"]),
    (50, "laser",       "Laser",    0.60, ["laser", "zapper", "sword", "shing", "sfx", "fx"]),
    (51, "ride",        "Ride",     1.60, ["ride", "bell", "ping"]),
    (52, "china",       "China",    1.40, ["china", "trash", "stack", "smash"]),
    (53, "boom",        "Boom",     2.20, ["boom", "impact", "drop", "thunder", "explosion", "boss", "cannon"]),
]

GM_BY_NOTE = {p[0]: p for p in GM_PIECES}


@dataclass
class SlicedHit:
    audio: np.ndarray        # shape (N, 2), float32 [-1, 1]
    peak: float
    rms: float
    sub_ratio: float         # 20..120 Hz energy fraction
    lowmid_ratio: float      # 120..450 Hz energy fraction
    crack_ratio: float       # 450..3500 Hz energy fraction
    air_ratio: float         # 3500..18000 Hz energy fraction
    centroid_hz: float
    decay_sec: float
    source_name: str


def decode_audio_ffmpeg(path: Path) -> np.ndarray:
    """Decode any audio file (WAV/MP3/M4A/OGG/FLAC) to 44.1 kHz stereo float32 via ffmpeg."""
    cmd = [
        "ffmpeg", "-v", "error", "-i", str(path),
        "-f", "f32le", "-acodec", "pcm_f32le", "-ac", "2", "-ar", str(SR), "pipe:1",
    ]
    proc = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE, check=False)
    if proc.returncode != 0 or len(proc.stdout) < 16:
        raise RuntimeError(f"ffmpeg failed decoding {path}: {proc.stderr.decode(errors='ignore')}")
    raw = np.frombuffer(proc.stdout, dtype=np.float32)
    frames = len(raw) // 2
    return raw[: frames * 2].reshape(frames, 2).copy()


def one_pole_hpf(x: np.ndarray, cutoff_hz: float) -> np.ndarray:
    """Fast stereo 1-pole highpass filter to strip DC offset & sub-30Hz mud."""
    rc = 1.0 / (2.0 * math.pi * cutoff_hz)
    dt = 1.0 / SR
    alpha = rc / (rc + dt)
    out = np.empty_like(x)
    y_l = 0.0
    y_r = 0.0
    prev_l = float(x[0, 0])
    prev_r = float(x[0, 1])
    out[0] = 0.0
    xl = x[:, 0]
    xr = x[:, 1]
    ol = out[:, 0]
    or_ = out[:, 1]
    for i in range(1, len(x)):
        cl = float(xl[i])
        cr = float(xr[i])
        y_l = alpha * (y_l + cl - prev_l)
        y_r = alpha * (y_r + cr - prev_r)
        prev_l = cl
        prev_r = cr
        ol[i] = y_l
        or_[i] = y_r
    return out


def analyze_slice(audio: np.ndarray, source_name: str) -> SlicedHit:
    """Compute spectral fingerprint + decay time for velocity ranking & auto-classification."""
    mono = 0.5 * (audio[:, 0] + audio[:, 1])
    peak = float(np.max(np.abs(audio))) + 1e-9
    rms = float(np.sqrt(np.mean(mono * mono))) + 1e-9

    # FFT on the first 4096 samples (captures attack + body cleanly)
    n_fft = 4096
    seg = np.zeros(n_fft, dtype=np.float32)
    take = min(len(mono), n_fft)
    seg[:take] = mono[:take] * np.hanning(take).astype(np.float32)
    spec = np.abs(np.fft.rfft(seg)) ** 2
    freqs = np.fft.rfftfreq(n_fft, 1.0 / SR)
    total_e = float(np.sum(spec)) + 1e-12

    sub_e = float(np.sum(spec[(freqs >= 20) & (freqs < 120)]))
    lm_e = float(np.sum(spec[(freqs >= 120) & (freqs < 450)]))
    cr_e = float(np.sum(spec[(freqs >= 450) & (freqs < 3500)]))
    air_e = float(np.sum(spec[(freqs >= 3500) & (freqs < 18000)]))
    centroid = float(np.sum(freqs * spec) / total_e)

    # Effective decay time: where rolling 10ms RMS drops below -26 dB of peak
    hop = 220
    env = np.array([
        float(np.sqrt(np.mean(mono[i : i + hop] ** 2)))
        for i in range(0, max(1, len(mono) - hop), hop)
    ])
    thresh = (float(np.max(env)) if len(env) else peak) * 0.05
    above = np.where(env >= thresh)[0]
    decay_sec = float((above[-1] + 1) * hop / SR) if len(above) > 0 else len(mono) / SR

    return SlicedHit(
        audio=audio,
        peak=peak,
        rms=rms,
        sub_ratio=sub_e / total_e,
        lowmid_ratio=lm_e / total_e,
        crack_ratio=cr_e / total_e,
        air_ratio=air_e / total_e,
        centroid_hz=centroid,
        decay_sec=decay_sec,
        source_name=source_name,
    )


def detect_onsets(audio: np.ndarray, min_gap_sec: float = 0.14, sensitivity: float = 1.45) -> List[int]:
    """Dual-band Spectral-Flux + Fast-RMS transient detector for crisp drum hit slicing."""
    mono = 0.5 * (audio[:, 0] + audio[:, 1])
    if len(mono) < 512:
        return [0]

    hop = 128
    win = 512
    n_frames = max(1, (len(mono) - win) // hop)
    hann = np.hanning(win).astype(np.float32)

    prev_mag = np.zeros(win // 2 + 1, dtype=np.float32)
    flux = np.zeros(n_frames, dtype=np.float32)
    rms_env = np.zeros(n_frames, dtype=np.float32)

    for i in range(n_frames):
        s = i * hop
        frame = mono[s : s + win] * hann
        mag = np.abs(np.fft.rfft(frame))
        diff = np.maximum(mag - prev_mag, 0.0)
        flux[i] = float(np.sum(diff))
        rms_env[i] = float(np.sqrt(np.mean(frame * frame)))
        prev_mag = mag

    # Normalize & combine spectral flux with positive RMS derivative
    flux /= float(np.max(flux)) + 1e-9
    rms_diff = np.maximum(np.diff(rms_env, prepend=rms_env[0]), 0.0)
    rms_diff /= float(np.max(rms_diff)) + 1e-9
    odf = 0.65 * flux + 0.35 * rms_diff

    # Adaptive local threshold
    win_loc = 18
    min_gap_frames = max(1, int(min_gap_sec * SR / hop))
    global_rms_floor = float(np.max(rms_env)) * 0.08
    onsets: List[int] = []

    for i in range(1, n_frames - 1):
        if odf[i] < odf[i - 1] or odf[i] < odf[i + 1]:
            continue
        if rms_env[i] < global_rms_floor:
            continue
        lo = max(0, i - win_loc)
        hi = min(n_frames, i + win_loc + 1)
        local_med = float(np.median(odf[lo:hi]))
        local_mean = float(np.mean(odf[lo:hi]))
        thresh = max(local_med * sensitivity + 0.04, local_mean * 1.15 + 0.03)
        if odf[i] >= thresh:
            if not onsets or (i - onsets[-1]) >= min_gap_frames:
                onsets.append(i)
            elif odf[i] > odf[onsets[-1]]:
                onsets[-1] = i

    if not onsets:
        # Single isolated one-shot clip: locate first sample exceeding -34 dB of peak
        pk = float(np.max(np.abs(mono)))
        nz = np.where(np.abs(mono) >= pk * 0.02)[0]
        return [int(nz[0]) if len(nz) else 0]

    # Snap each frame index backward to exact attack start (zero-crossing just before attack!)
    sample_onsets: List[int] = []
    for f_idx in onsets:
        rough = f_idx * hop
        lookback = max(0, rough - 440)
        seg = mono[lookback : min(len(mono), rough + 256)]
        local_pk = float(np.max(np.abs(seg))) + 1e-9
        # Find earliest sample reaching 6% of this hit's peak
        hits = np.where(np.abs(seg) >= local_pk * 0.06)[0]
        start = lookback + (int(hits[0]) if len(hits) else 0)
        # Walk back up to 64 samples to nearest zero-crossing for click-free trigger
        best = start
        for k in range(start, max(0, start - 64), -1):
            if k > 0 and ((mono[k] >= 0.0 and mono[k - 1] < 0.0) or (mono[k] <= 0.0 and mono[k - 1] > 0.0)):
                best = k
                break
        if not sample_onsets or best - sample_onsets[-1] >= int(min_gap_sec * SR):
            sample_onsets.append(best)
    return sample_onsets


def polish_hit(audio: np.ndarray, metal_polish: bool, max_dur_sec: float) -> np.ndarray:
    """Trim silence tail, apply optional metal punch DSP, fade cleanly, and preserve stereo."""
    max_frames = int(max_dur_sec * SR)
    x = audio[:max_frames].copy()
    if len(x) < 128:
        return x

    # Strip DC + rumble below 28 Hz
    x = one_pole_hpf(x, 28.0)

    # Trim dead tail silence after -54 dB
    pk = float(np.max(np.abs(x))) + 1e-9
    env_abs = np.max(np.abs(x), axis=1)
    loud = np.where(env_abs >= pk * 0.002)[0]
    if len(loud) > 0:
        end_ix = min(len(x), int(loud[-1]) + int(0.035 * SR))
        x = x[: max(end_ix, 256)]

    if metal_polish:
        # Subtle metal attack punch (first 14 ms) + warm console tape saturation
        atk_n = min(len(x), int(0.014 * SR))
        if atk_n > 32:
            env_boost = 1.0 + 0.35 * np.exp(-np.linspace(0.0, 4.5, atk_n, dtype=np.float32))
            x[:atk_n] *= env_boost[:, None]
        x = np.tanh(x * 1.28) / math.tanh(1.28)

    # Normalize cleanly to -0.8 dBFS (0.91) so hits slap hard without clipping
    pk2 = float(np.max(np.abs(x))) + 1e-9
    x = x * (0.91 / pk2)

    # Micro 1.5 ms fade-in + 18 ms exponential fade-out (zero pops)
    fi = min(len(x) // 4, int(0.0015 * SR))
    if fi > 2:
        ramp = np.linspace(0.0, 1.0, fi, dtype=np.float32)[:, None]
        x[:fi] *= ramp
    fo = min(len(x) // 2, int(0.022 * SR))
    if fo > 4:
        ramp_out = np.linspace(1.0, 0.0, fo, dtype=np.float32)[:, None] ** 1.5
        x[-fo:] *= ramp_out

    return np.clip(x, -0.99, 0.99).astype(np.float32)


def slice_clip_to_hits(path: Path, max_dur_sec: float, metal_polish: bool, min_gap: float = 0.14) -> List[SlicedHit]:
    raw = decode_audio_ffmpeg(path)
    onsets = detect_onsets(raw, min_gap_sec=min_gap)
    hits: List[SlicedHit] = []
    for idx, st in enumerate(onsets):
        nxt = onsets[idx + 1] if idx + 1 < len(onsets) else len(raw)
        # Leave 6 ms margin before next hit to avoid bleeding next transient into tail
        end = min(nxt - int(0.006 * SR) if idx + 1 < len(onsets) else len(raw), st + int(max_dur_sec * SR))
        if end - st < 400:
            continue
        seg = raw[st:end].copy()
        # Measure raw hit energy BEFORE normalization so velocity sorting knows soft vs hard hits!
        raw_info = analyze_slice(seg, f"{path.stem}_{idx + 1:02d}")
        if raw_info.peak < 0.015:
            continue
        polished = polish_hit(seg, metal_polish=metal_polish, max_dur_sec=max_dur_sec)
        raw_info.audio = polished
        hits.append(raw_info)
    return hits


def match_piece_from_filename(stem: str) -> Optional[int]:
    """Match a filename like `lyria_metal_snare_01` to its GM MIDI note (36..53)."""
    low = re.sub(r"[^a-z0-9_]+", "_", stem.lower())
    # Check specific multi-word keywords first
    for note, key, _lbl, _md, kws in GM_PIECES:
        for kw in sorted(kws, key=len, reverse=True):
            if kw in low:
                # Disambiguate open vs closed hat and hi/mid/floor tom cleanly
                if note == 42 and ("open" in low or "ophat" in low or "ohh" in low):
                    continue
                if note == 43 and ("floor" in low or "low" in low or "hi_" in low or "hitom" in low or "high" in low):
                    continue
                return note
    return None


def classify_hit_to_gm_note(h: SlicedHit) -> int:
    """Classify an unlabeled transient hit into a GM Metal Drum note by 4-band spectral fingerprint."""
    if h.sub_ratio >= 0.34:
        if h.decay_sec > 0.65:
            return 53  # Boss Sub Boom / Impact
        return 36      # Metal Trigger Kick
    if h.air_ratio >= 0.48:
        if h.decay_sec < 0.16:
            return 42  # Closed Hi-Hat
        if h.decay_sec < 0.45:
            return 46  # Open Hi-Hat
        if h.crack_ratio > 0.28:
            return 52  # Trash China Cymbal
        return 49      # Crash Cymbal
    if h.crack_ratio >= 0.30 and h.air_ratio >= 0.14:
        return 38      # Metal Gunshot Snare
    if h.lowmid_ratio >= 0.32:
        if h.centroid_hz < 280.0:
            return 41  # Floor Tom
        if h.centroid_hz < 520.0:
            return 43  # Rack Tom
        return 45      # High Tom
    if h.centroid_hz > 2800.0:
        return 51      # Ride Bell
    return 38          # Default Snare / Hit


def assign_velocity_layers_and_rr(hits: List[SlicedHit], max_rr: int = 4) -> List[Tuple[float, float, SlicedHit]]:
    """
    Sort hits by original pre-normalization peak energy into up to 3 velocity bands
    (Ghost/Soft, Medium, Slam) with up to `max_rr` Round-Robin samples per band!
    """
    if not hits:
        return []
    ordered = sorted(hits, key=lambda h: h.rms * 0.6 + h.peak * 0.4)
    n = len(ordered)
    out: List[Tuple[float, float, SlicedHit]] = []
    if n <= max_rr:
        for h in ordered:
            out.append((0.0, 1.0, h))
    elif n <= max_rr * 2:
        mid = n // 2
        for h in ordered[:mid][:max_rr]:
            out.append((0.0, 0.62, h))
        for h in ordered[mid:][:max_rr]:
            out.append((0.62, 1.0, h))
    else:
        t1 = n // 3
        t2 = (2 * n) // 3
        for h in ordered[:t1][:max_rr]:
            out.append((0.0, 0.45, h))
        for h in ordered[t1:t2][:max_rr]:
            out.append((0.45, 0.78, h))
        for h in ordered[t2:][:max_rr]:
            out.append((0.78, 1.0, h))
    return out


def write_prismkit(
    out_path: Path,
    kit_name: str,
    note_buckets: Dict[int, List[SlicedHit]],
    source_tag: str = "Lyria AI Metal Drum Forge",
) -> Tuple[int, int]:
    """Pack all velocity-layered + round-robin slices into a binary `PRMKIT01` `.prismkit` file."""
    regions = []
    pcm_chunks: List[np.ndarray] = []
    frame_cursor = 0

    for note in sorted(note_buckets.keys()):
        hits = note_buckets[note]
        if not hits:
            continue
        layered = assign_velocity_layers_and_rr(hits, max_rr=4)
        for lo_vel, hi_vel, hit in layered:
            frames = len(hit.audio)
            regions.append({
                "root_note": int(note),
                "lo_note": int(note),
                "hi_note": int(note),
                "lo_vel": round(float(lo_vel), 3),
                "hi_vel": round(float(hi_vel), 3),
                "one_shot": True,
                "sample_rate": SR,
                "frame_offset": int(frame_cursor),
                "frame_count": int(frames),
                "loop_start": None,
                "loop_end": None,
                "free_ring": note in (49, 51, 52, 53),
            })
            i16 = np.clip(np.round(hit.audio * 32767.0), -32768, 32767).astype("<i2")
            pcm_chunks.append(i16.reshape(-1))
            frame_cursor += frames

    if not regions:
        raise RuntimeError("No drum hits were sliced — check input audio files!")

    manifest = {
        "name": kit_name,
        "source_plugin": source_tag,
        "is_drum_kit": True,
        "release_secs": 0.06,
        "ref_velocity": 0.85,
        "regions": regions,
    }
    json_bytes = json.dumps(manifest, separators=(",", ":")).encode("utf-8")
    pcm_bytes = np.concatenate(pcm_chunks).tobytes()

    out_path.parent.mkdir(parents=True, exist_ok=True)
    with open(out_path, "wb") as f:
        f.write(b"PRMKIT01")
        f.write(struct.pack("<I", len(json_bytes)))
        f.write(json_bytes)
        f.write(pcm_bytes)

    return len(regions), frame_cursor


def save_wav_stereo(path: Path, audio: np.ndarray) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    i16 = np.clip(np.round(audio * 32767.0), -32768, 32767).astype("<i2")
    with wave.open(str(path), "wb") as wf:
        wf.setnchannels(2)
        wf.setsampwidth(2)
        wf.setframerate(SR)
        wf.writeframes(i16.tobytes())


def render_demo_metal_beat(out_wav: Path, note_buckets: Dict[int, List[SlicedHit]], bpm: float = 180.0) -> None:
    """Render a quick 4-bar 180 BPM Double-Kick + Breakdown demo beat using the forged AI kit!"""
    sec_per_beat = 60.0 / bpm
    total_beats = 16.0
    total_frames = int((total_beats * sec_per_beat + 1.4) * SR)
    mix = np.zeros((total_frames, 2), dtype=np.float32)

    avail = sorted(note_buckets.keys())
    if not avail:
        return

    def pick_note(preferred: List[int]) -> int:
        for p in preferred:
            if p in note_buckets and note_buckets[p]:
                return p
        return avail[0]

    n_kick = pick_note([36, 37, 53, 41])
    n_snare = pick_note([38, 40, 39, 47])
    n_hat = pick_note([42, 51, 46, 48])
    n_cym = pick_note([52, 49, 51, 46])
    n_tom1 = pick_note([45, 43, 41, n_snare])
    n_tom2 = pick_note([41, 43, 45, n_kick])
    rr_idx: Dict[int, int] = {}

    def trig(note: int, beat: float, vel: float) -> None:
        bucket = note_buckets[note]
        layered = assign_velocity_layers_and_rr(bucket, max_rr=4)
        cands = [h for lo, hi, h in layered if lo - 0.01 <= vel <= hi + 0.01] or [h for _, _, h in layered]
        k = rr_idx.get(note, 0)
        hit = cands[k % len(cands)]
        rr_idx[note] = k + 1
        st = int(beat * sec_per_beat * SR)
        n = min(len(hit.audio), total_frames - st)
        if n > 0:
            mix[st : st + n] += hit.audio[:n] * (0.35 + 0.65 * vel)

    for bar in range(4):
        bb = bar * 4.0
        if bar < 2:
            # Relentless 16th-note metal double-kick + snare on 2&4 + crash/hat
            for s in range(16):
                trig(n_kick, bb + s * 0.25, 0.95 if s % 2 == 0 else 0.80)
            trig(n_snare, bb + 1.0, 0.98)
            trig(n_snare, bb + 3.0, 1.00)
            trig(n_cym, bb, 0.88)
            for h in range(8):
                trig(n_hat, bb + h * 0.5, 0.72 if h % 2 == 0 else 0.50)
        elif bar == 2:
            # Half-time breakdown groove with china + syncopated kicks
            for ko in [0.0, 0.5, 0.75, 1.5, 2.25, 2.5, 3.25, 3.75]:
                trig(n_kick, bb + ko, 0.96)
            for q in range(4):
                trig(n_cym, bb + q, 0.85 if q == 0 else 0.70)
            trig(n_snare, bb + 2.0, 1.0)
        else:
            # Descending tom fill + double-kick slam finish!
            for q in range(2):
                trig(n_kick, bb + q, 0.95)
            trig(n_snare, bb + 1.0, 0.98)
            for idx, p in enumerate([n_tom1, n_tom1, n_tom2, n_tom2, n_kick, n_kick, n_snare, n_cym]):
                trig(p, bb + 2.0 + idx * 0.25, 0.88 + idx * 0.015)

    mix = np.tanh(mix * 0.85) * 0.95
    save_wav_stereo(out_wav, mix)


def default_kits_dir() -> Path:
    appdata = os.environ.get("APPDATA")
    if appdata:
        return Path(appdata) / "RequiemDAW" / "kits"
    return Path.home() / ".config" / "RequiemDAW" / "kits"


def collect_audio_files(target: Path) -> List[Path]:
    if target.is_file():
        return [target]
    files = [p for p in sorted(target.rglob("*")) if p.is_file() and p.suffix.lower() in AUDIO_EXTS]
    return files


def main() -> int:
    ap = argparse.ArgumentParser(description="RequiemDAW — Google Lyria AI Metal Drum Machine Forge")
    grp = ap.add_mutually_exclusive_group(required=True)
    grp.add_argument("--dir", type=Path, help="Folder of per-piece Lyria clips (named kick, snare, hat_closed, crash, china, etc.)")
    grp.add_argument("--auto-classify", type=Path, help="Single Lyria clip (or folder) to auto-slice & spectrally classify into GM drums")
    grp.add_argument("--sfx-machine", type=Path, help="Turn ANY wild AI SFX clips (anvils, gunshots, thunder, swords) into a GM 36-53 drum machine!")
    ap.add_argument("--name", default="Lyria_Metal_Drum_Kit", help="Kit display name inside RequiemDAW")
    ap.add_argument("--out", type=Path, default=None, help="Output .prismkit path (default: RequiemDAW Browser kits folder)")
    ap.add_argument("--metal-polish", action="store_true", help="Apply tight HPF + transient attack punch + warm tape saturation")
    ap.add_argument("--export-wavs", type=Path, default=None, help="Optional folder to also save every sliced hit as a standalone .wav")
    ap.add_argument("--demo-wav", type=Path, default=None, help="Optional path to render a 180 BPM metal demo beat using the forged kit")
    args = ap.parse_args()

    note_buckets: Dict[int, List[SlicedHit]] = {}

    if args.dir is not None:
        files = collect_audio_files(args.dir)
        if not files:
            print(f"[error] No audio files found in {args.dir}", file=sys.stderr)
            return 1
        print(f"Forging per-piece Metal Kit '{args.name}' from {len(files)} file(s)...")
        for fp in files:
            note = match_piece_from_filename(fp.stem)
            max_dur = GM_BY_NOTE[note][3] if note is not None else 1.2
            hits = slice_clip_to_hits(fp, max_dur_sec=max_dur, metal_polish=args.metal_polish)
            if note is not None:
                note_buckets.setdefault(note, []).extend(hits)
                print(f"  [{GM_BY_NOTE[note][2]:7s} MIDI {note}] {fp.name} -> {len(hits)} sliced hit(s)")
            else:
                for h in hits:
                    cn = classify_hit_to_gm_note(h)
                    note_buckets.setdefault(cn, []).append(h)
                print(f"  [AUTO-CL       ] {fp.name} -> {len(hits)} classified hit(s)")

    elif args.auto_classify is not None:
        files = collect_audio_files(args.auto_classify)
        if not files:
            print(f"[error] No audio files found at {args.auto_classify}", file=sys.stderr)
            return 1
        print(f"Auto-slicing & spectrally classifying '{args.name}' from {len(files)} clip(s)...")
        for fp in files:
            hits = slice_clip_to_hits(fp, max_dur_sec=1.5, metal_polish=args.metal_polish)
            for h in hits:
                cn = classify_hit_to_gm_note(h)
                note_buckets.setdefault(cn, []).append(h)
            print(f"  {fp.name} -> {len(hits)} transient hit(s) extracted")

    else:
        # --sfx-machine: slice all wild AI sound effects and map from deepest sub (36) to sharpest clang (53)!
        files = collect_audio_files(args.sfx_machine)
        if not files:
            print(f"[error] No audio files found at {args.sfx_machine}", file=sys.stderr)
            return 1
        all_hits: List[SlicedHit] = []
        for fp in files:
            hits = slice_clip_to_hits(fp, max_dur_sec=1.6, metal_polish=args.metal_polish, min_gap=0.18)
            all_hits.extend(hits)
            print(f"  {fp.name} -> {len(hits)} SFX hit(s)")
        # Sort by spectral centroid ascending (deepest sub impacts -> metallic crunches -> shrieking clashes!)
        all_hits.sort(key=lambda h: h.centroid_hz - h.sub_ratio * 1200.0)
        gm_slots = [p[0] for p in GM_PIECES]
        for idx, h in enumerate(all_hits):
            slot_ix = min(int((idx * len(gm_slots)) / max(len(all_hits), 1)), len(gm_slots) - 1)
            note_buckets.setdefault(gm_slots[slot_ix], []).append(h)

    safe_stem = re.sub(r"[^A-Za-z0-9_\-]+", "_", args.name).strip("_") or "Lyria_Metal_Kit"
    out_path = args.out if args.out is not None else (default_kits_dir() / f"{safe_stem}.prismkit")

    num_regions, total_frames = write_prismkit(out_path, args.name, note_buckets)
    print("\n=== FORGED AI METAL DRUM MACHINE SUMMARY ===")
    for note in sorted(note_buckets.keys()):
        lbl = GM_BY_NOTE[note][2] if note in GM_BY_NOTE else f"Note{note}"
        print(f"  MIDI {note:2d} ({lbl:7s}): {len(note_buckets[note]):2d} hit(s) -> velocity-layered & round-robin")
    print(f"Packed {num_regions} regions ({total_frames / SR:.2f}s stereo audio) -> {out_path}")
    print("Open RequiemDAW -> Browser -> Portable Kits (click Ref if already open) -> Load onto a track!")

    if args.export_wavs is not None:
        args.export_wavs.mkdir(parents=True, exist_ok=True)
        for note, hits in note_buckets.items():
            lbl = GM_BY_NOTE[note][1] if note in GM_BY_NOTE else f"n{note}"
            for i, h in enumerate(hits):
                save_wav_stereo(args.export_wavs / f"{note:02d}_{lbl}_{i + 1:02d}.wav", h.audio)
        print(f"Exported individual sliced WAVs -> {args.export_wavs}")

    if args.demo_wav is not None:
        render_demo_metal_beat(args.demo_wav, note_buckets, bpm=180.0)
        print(f"Rendered 180 BPM Metal Demo Beat -> {args.demo_wav}")

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
