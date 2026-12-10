#!/usr/bin/env python3
"""Keo WAV tu thiet bi va phan tich RMS/peak/DC/clipping/SNR tung kenh mic."""

import argparse
import math
import os
import struct
import subprocess
import wave


def analyze_wav(path):
    with wave.open(path, "rb") as w:
        nch = w.getnchannels()
        sampwidth = w.getsampwidth()
        rate = w.getframerate()
        nframes = w.getnframes()
        raw = w.readframes(nframes)

    if sampwidth != 2 or nframes == 0:
        return {"rate": rate, "nch": nch, "frames": nframes, "channels": []}

    total_samples = nframes * nch
    samples = struct.unpack(f"<{total_samples}h", raw[: total_samples * 2])
    block_frames = max(1, int(rate * 0.02))  # block 20 ms
    channels = []

    for ch in range(nch):
        ch_data = samples[ch::nch]
        n = len(ch_data)
        dc = sum(ch_data) / n
        sq_sum = 0.0
        peak = 0
        clips = 0
        for s in ch_data:
            v = abs(s)
            if v > peak:
                peak = v
            if v >= 32760:
                clips += 1
            d = s - dc
            sq_sum += d * d
        rms = math.sqrt(sq_sum / n)
        rms_db = 20.0 * math.log10(rms / 32768.0) if rms > 0 else -120.0
        peak_db = 20.0 * math.log10(peak / 32768.0) if peak > 0 else -120.0

        # Uoc luong noise floor bang percentile 10 cua RMS theo block 20 ms
        block_dbs = []
        for start in range(0, n - block_frames + 1, block_frames):
            blk = ch_data[start : start + block_frames]
            bsq = sum((x - dc) * (x - dc) for x in blk) / len(blk)
            brms = math.sqrt(bsq)
            block_dbs.append(20.0 * math.log10(brms / 32768.0) if brms > 0 else -120.0)
        block_dbs.sort()
        noise_db = block_dbs[max(0, len(block_dbs) // 10)] if block_dbs else rms_db
        snr_db = rms_db - noise_db

        status = "OK"
        if rms_db < -70.0:
            status = "SILENT"
        elif peak_db > -1.0 or clips > 0:
            status = "CLIP"

        channels.append({
            "ch": ch,
            "rms_db": round(rms_db, 2),
            "peak_db": round(peak_db, 2),
            "noise_db": round(noise_db, 2),
            "snr_db": round(snr_db, 2),
            "dc": round(dc, 1),
            "clips": clips,
            "status": status,
        })

    return {"rate": rate, "nch": nch, "frames": nframes, "channels": channels}


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--serial", default="172.30.1.24:5555")
    ap.add_argument("--remote", default="/data/local/tmp/miccheck")
    ap.add_argument("--out", default="/tmp/miccheck_pull")
    ap.add_argument("--no-pull", action="store_true")
    ap.add_argument("--report", default="")
    args = ap.parse_args()

    os.makedirs(args.out, exist_ok=True)
    if not args.no_pull:
        subprocess.run(["adb", "-s", args.serial, "pull", args.remote, args.out], check=True)
        local_dir = os.path.join(args.out, os.path.basename(args.remote.rstrip("/")))
        if not os.path.isdir(local_dir):
            local_dir = args.out
    else:
        local_dir = args.out

    wavs = sorted(f for f in os.listdir(local_dir) if f.endswith(".wav"))
    lines = ["| File | Ch | Rate | Frames | RMS (dBFS) | Peak (dBFS) | Noise (dBFS) | SNR (dB) | DC | Clips | Status |",
             "|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---|"]

    for w in wavs:
        info = analyze_wav(os.path.join(local_dir, w))
        for c in info["channels"]:
            lines.append(
                f"| {w} | {c['ch']} | {info['rate']} | {info['frames']} | "
                f"{c['rms_db']:.2f} | {c['peak_db']:.2f} | {c['noise_db']:.2f} | "
                f"{c['snr_db']:.2f} | {c['dc']:.1f} | {c['clips']} | {c['status']} |"
            )

    table = "\n".join(lines)
    print(table)
    if args.report:
        with open(args.report, "w", encoding="utf-8") as fp:
            fp.write(table + "\n")


if __name__ == "__main__":
    main()
