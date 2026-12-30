#!/usr/bin/env python3
"""The PS1's sound layer (ports/ps1/sound) against the PC's, on the host: the same scripts, the sounds asked for at the same moments.
  events   what the program does, one by one and in the same order (notes, pitches, levels, ends): must be the same
           (as the set of sounds changes, the console loads: a song the new set lacks stops there, and the PC's is stopped with it. The
           music of what comes is asked for a few frames later: the console lacks the notes in between)
  sound    what is heard, the PS1's by a model of its chip: how loud each is, in bands, by moments of 50 ms
Usage: compare.py [--wav FOLDER] [--batches] [SCRIPT ...]     --batches: run from a timer as on the console (the events' times differ, so do
a few of them); --wav: keep both sounds, the PC's as NAME-pc.wav"""
import argparse
import subprocess
import sys
import tempfile
import wave
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[3]
PACK, BUILD = ROOT / "build/ps1pack", ROOT / "build/bin"
SCRIPTS = ROOT / "build/ps1test/scripts"
HOST = ROOT / "build/ps1sound/sound_host"
RATE, PC_RATE = 44100, 32552
BANDS = (40, 150, 400, 1000, 2500, 6000, 14000)


def program():
    here = Path(__file__).parent
    sources = [here / "sound_host.c", here / "spu_model.c", ROOT / "ports/ps1/sound/layer.c", PACK / "sound_ps1.c", *(ROOT / "src/sound").glob("*.c")]
    made_of = [*sources, *here.glob("*.h"), *(ROOT / "ports/ps1/sound").glob("*.h"), PACK / "sound_ps1.h"]
    if not HOST.exists() or HOST.stat().st_mtime < max(path.stat().st_mtime for path in made_of):
        HOST.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(["cc", "-O2", "-Wall", "-Wextra", "-DPS1_SOUND_LOG", *(f"-I{ROOT / folder}" for folder in ("runtime/include", "src/sound", "src", "build/ps1pack")),
                        *sources, "-lm", "-o", HOST], check=True)


def wanted(name, folder, wav):
    """the PC's events of a script, without what is this tool's, and what the game does, for sound_host"""
    log = folder / "pc.ev"
    subprocess.run([BUILD / "segasonic_ps1_headless", "--ps1-input", SCRIPTS / f"{name}.ssi", "--assets", BUILD / "segasonic.assets", "--sound-events", log,
                    *(["--sound-wav", folder / "pc.wav"] if wav else []), "--ps1-sets", PACK / "songs.txt"], check=True, capture_output=True)
    events, does, last = [], [], 0
    for line in log.read_text().splitlines():
        if line.startswith("#"):
            continue
        _, _, cycle, what, *values = line.split()
        last = int(cycle)
        if what == "set":
            does.append(f"{last} s {values[0]}")
        elif what == "midi":
            does.append(f"{last} m {' '.join(values)}")
        else:
            if what == "request":
                does.append(f"{last} r {' '.join(values)}")
            events.append(" ".join([what, *values]))
    return events, does + [f"{last + 16107950} e"]


def expected(name):
    """(how many events a script has, their hashes: one after each 128) as the layer has them on the host, for tools/ps1/exe/run.py"""
    program()
    kept = HOST.parent / "expected" / f"{name}.bin"
    if not kept.exists() or kept.stat().st_mtime < max(path.stat().st_mtime for path in (HOST, PACK / "songs.txt", BUILD / "segasonic_ps1_headless", SCRIPTS / f"{name}.ssi")):
        kept.parent.mkdir(exist_ok=True)
        with tempfile.TemporaryDirectory() as folder:
            events, does = wanted(name, Path(folder), False)
            subprocess.run([HOST, PACK, Path(folder) / "ps1.ev", "/dev/null"], input="\n".join(does) + "\n", check=True, capture_output=True, text=True)
            kept.write_bytes(len(events).to_bytes(4, "little") + (Path(folder) / "ps1.ev.hash").read_bytes())
    made = np.frombuffer(kept.read_bytes(), np.uint32)
    return int(made[0]), made[1:]


def levels(sound, rate, moments):
    """RMS by band and moment, one side after the other"""
    size = 4096
    window = np.hanning(size)
    frequency = np.fft.rfftfreq(size, 1 / rate)
    bins = [np.flatnonzero((frequency >= low) & (frequency < high)) for low, high in zip(BANDS, BANDS[1:])]
    out = np.zeros((moments, 2, len(bins)))
    for moment in range(moments):
        at = int(moment * 0.05 * rate)
        part = sound[at:at + size]
        if len(part) < size:
            break
        power = np.abs(np.fft.rfft(part * window[:, None], axis=0)) ** 2 / (window ** 2).sum() / size * 2
        for i, of in enumerate(bins):
            out[moment, :, i] = power[of].sum(0)
    return np.sqrt(out)


def one(name, batches, wav):
    with tempfile.TemporaryDirectory() as folder:
        folder = Path(folder)
        events, does = wanted(name, folder, wav is not None)
        said = subprocess.run([HOST, PACK, folder / "ps1.ev", folder / "ps1.pcm", *(["batches"] if batches else [])], input="\n".join(does) + "\n",
                              check=True, capture_output=True, text=True).stdout.strip()
        mine = (folder / "ps1.ev").read_text().splitlines()
        apart = next((i for i, (a, b) in enumerate(zip(events, mine)) if a != b), None)
        same = events == mine[:len(events)]
        line = f"{name}: {len(events)} events, {'the same' if same else f'apart at {apart}: {events[apart] if apart is not None else len(mine)} / {mine[apart] if apart is not None else len(mine)}'}; {said}"
        if wav:
            sound = np.fromfile(folder / "ps1.pcm", np.int32).reshape(-1, 2)
            with wave.open(str(folder / "pc.wav")) as opened:
                pc = np.frombuffer(opened.readframes(opened.getnframes()), np.int16).reshape(-1, 2).astype(float)
            moments = min(len(sound) / RATE, len(pc) / PC_RATE) // 0.05
            a, b = levels(pc, PC_RATE, int(moments)), levels(sound.astype(float), RATE, int(moments))
            loud = a > 60
            ratio = 20 * np.log10(np.maximum(b, 1) / np.maximum(a, 1))
            line += f"; most {np.abs(sound).max()} (PC {np.abs(pc).max():.0f}); dB against the PC, median (5 to 95 %) by band: " + ", ".join(
                f"{low} Hz {np.median(ratio[..., i][loud[..., i]]):+.1f} ({np.percentile(ratio[..., i][loud[..., i]], 5):+.0f} {np.percentile(ratio[..., i][loud[..., i]], 95):+.0f})"
                for i, low in enumerate(BANDS[:-1]) if loud[..., i].sum() > 20)
            if wav != "-":
                Path(wav).mkdir(parents=True, exist_ok=True)
                for end, data, rate in (("ps1", np.clip(sound, -32768, 32767).astype(np.int16), RATE), ("pc", pc.astype(np.int16), PC_RATE)):
                    with wave.open(str(Path(wav) / f"{name}-{end}.wav"), "wb") as made:
                        made.setparams((2, 2, rate, 0, "NONE", ""))
                        made.writeframes(data.tobytes())
        return same, line


def main():
    asked = argparse.ArgumentParser()
    asked.add_argument("--batches", action="store_true")
    asked.add_argument("--wav")
    asked.add_argument("--jobs", type=int, default=5)
    asked.add_argument("scripts", nargs="*")
    asked = asked.parse_args()
    program()
    names, wrong = asked.scripts or sorted(path.stem for path in SCRIPTS.glob("*.ssi")), 0
    with ThreadPoolExecutor(asked.jobs) as pool:
        for same, line in pool.map(lambda name: one(name, asked.batches, asked.wav), names):
            wrong += not same
            print(line, flush=True)
    print(f"{len(names) - wrong} of {len(names)} scripts with the same events")
    return wrong != 0 and not asked.batches


if __name__ == "__main__":
    sys.exit(main())
