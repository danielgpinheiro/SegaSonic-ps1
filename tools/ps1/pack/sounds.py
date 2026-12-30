#!/usr/bin/env python3
"""The game's sounds for the PS1: its samples and the synthesizer's patches as the PS1's ADPCM, a set for each stage that fits the
sound memory, and the sound program's own tables and songs linked with the game (nothing is worked out on the console).

What a stage needs: all that the sounds asked for there play (tools/ps1/pack/sound_requests.c plays each alone), by the
census of the tests (tools/ps1/census/sound.py), and those of the sounds heard in many stages, whether a test met them there
or not. A set over the room loses the least first: the samples with least above half of a lower rate are kept at it, in
every stage alike.

build/ps1pack/sound_common.bin: the ADPCM every stage has, to go at SPU address START; sound_NN.bin (12: the scenes outside
a stage): "SSSN", bytes of ADPCM, then a halfword for each of the 175 samples and of the zones (its SPU address / 8, 0: not
in the set), then the ADPCM, to go after the common one. sound_ps1.c, sound_ps1.h: the program's tables, the samples' pages
and rates, the patches. songs.txt: the songs of each stage (blocks.py puts them in the stage's block)."""
import ctypes
import json
import re
import struct
import subprocess
import sys
from collections import defaultdict
from concurrent.futures import ProcessPoolExecutor, ThreadPoolExecutor
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "census"))
import program
import sound as census

ROOT, OUT = program.ROOT, program.OUT
HERE = Path(__file__).resolve().parent
SOUND_BYTES = 0x400000
SETS = 19                      # the stages, then the scenes
SAMPLES = 175
START = 0x1010                 # after the capture buffers and a block of silence
ROOM = 0x80000 - START
MANY = 6                       # a sound asked for in as many stages is in all of them
SPU_TOP = 4 * 44100            # the fastest the PS1 reads a sample
SAMPLER = 50000000 / 1536      # the arcade's samples a second at a rate of 0x800
CHIP = 8053975 / 144 / 2 ** 21    # Hz a unit of the synthesizer's frequency
UNHEARD = 1e-4                 # what a patch may lose above half its rate, of its energy (-40 dB)
HEARD_TOP = 16000
SPLIT = 1e-3                   # ... or more, with one period for all its notes, before it is kept twice (-30 dB)
RATES = (7 / 8, 3 / 4, 5 / 8, 1 / 2)


def tool(name):
    made, source = OUT / name, HERE / f"{name}.c"
    libraries = [ROOT / "build/cmake/libsonic_game.a", ROOT / "build/cmake/libsonic_data.a"]
    if not made.exists() or made.stat().st_mtime < max(f.stat().st_mtime for f in (source, *libraries)):
        subprocess.run(["cc", "-O2", "-I", ROOT / "runtime/include", "-I", ROOT / "src", "-I", ROOT / "src/sound", source, *libraries,
                        "-lpthread", "-o", made], check=True)
    return made


_encoder = None


def encoder():
    global _encoder
    if not _encoder:
        library, source = OUT / "adpcm_encode.dylib", HERE / "adpcm_encode.c"
        if not library.exists() or library.stat().st_mtime < source.stat().st_mtime:
            subprocess.run(["cc", "-O3", "-shared", "-fPIC", source, "-o", library], check=True)
        _encoder = ctypes.CDLL(str(library))
        _encoder.adpcm_encode.restype = ctypes.c_uint64
    return _encoder


def encode(values, loop=-1):
    """the ADPCM of int16 values (a multiple of 28); loop: the block it goes back to"""
    values = np.ascontiguousarray(values, np.int16)
    assert len(values) % 28 == 0
    best = None
    for plain in (0, 1) if loop >= 0 else (0,):
        made, last = ctypes.create_string_buffer(len(values) // 28 * 16), (ctypes.c_int * 2)()
        encoder().adpcm_encode(values.ctypes.data_as(ctypes.c_void_p), len(values), loop, plain, made, last)
        error = 0
        if loop >= 0:    # what is heard: the loop, entered from its own end, a few times over
            heard, history = made.raw[loop * 16:], (last[0], last[1])
            wanted = values[loop * 28:].astype(np.int64)
            for _ in range(4):
                sound, history = decode(heard, history)
                error += int(((sound - wanted) ** 2).sum())
        if best is None or error < best[0]:
            best = error, made.raw
    return best[1]


def decode(data, history=(0, 0)):
    old, older = history
    out = np.empty(len(data) // 16 * 28, np.int64)
    at = 0
    for block in range(0, len(data), 16):
        first, second = ((0, 0), (60, 0), (115, -52), (98, -55), (122, -60))[data[block] >> 4]
        shift = data[block] & 15
        for byte in data[block + 2:block + 16]:
            for nibble in (byte & 15, byte >> 4):
                value = ((nibble ^ 8) - 8 << 12 >> shift) + (old * first + older * second + 32 >> 6)
                old, older = max(-32768, min(32767, value)), old
                out[at] = old
                at += 1
    return out, (old, older)


def lost(values, ratio):
    """how much of the energy is above half of a rate 'ratio' times the sample's"""
    power = np.abs(np.fft.rfft(values.astype(float) - values.mean())) ** 2
    return float(power[int(len(power) * ratio):].sum()), float(power.sum()) or 1.0


def resampled(at, places, ratio):
    """the values at 'places' (in the original's samples) of at(indices), low-passed for a rate 'ratio' times the original's"""
    cut, half = min(1.0, ratio), 24
    reach = int(np.ceil(half / cut))
    base = np.floor(places).astype(np.int64)
    out = np.zeros(len(places))
    weight = np.zeros(len(places))
    for tap in range(-reach + 1, reach + 1):
        away = base + tap - places
        taper = np.cos(np.clip(away / reach, -1, 1) * np.pi / 2) ** 2
        factor = cut * np.sinc(away * cut) * taper
        out += at(base + tap) * factor
        weight += factor
    return np.clip(np.round(out / weight), -32768, 32767).astype(np.int16)


def at_rate(values, ratio):
    """a one-shot sample's values at a rate 'ratio' times its own, and nothing after them to the end of a block"""
    if ratio != 1:
        kept = values
        values = resampled(lambda i: np.where((i >= 0) & (i < len(kept)), kept[np.clip(i, 0, len(kept) - 1)], 0),
                           np.arange(len_after(kept, ratio)) / ratio, ratio)
    return np.concatenate([values, np.zeros(-len(values) % 28, np.int16)])


def noise_at(values, ratio):
    """the noise of a sample kept at that rate, of its energy: what it loses above half the rate, and the ADPCM's own"""
    above, all_of_it = lost(values, ratio)
    kept = np.ascontiguousarray(at_rate(values, ratio), np.int16)
    made, last = ctypes.create_string_buffer(len(kept) // 28 * 16), (ctypes.c_int * 2)()
    error = encoder().adpcm_encode(kept.ctypes.data_as(ctypes.c_void_p), len(kept), -1, 0, made, last)
    return above / all_of_it + error / max(1.0, float((kept.astype(float) ** 2).sum()))


def of_zone(values, period, new_period):
    """a patch's sample with new_period values a period: the ADPCM and the block its loop starts at. The loop, two periods, is a
    whole number of blocks; its start goes on to the end of a block, so the first pass may have a little of the loop"""
    loop, length, ratio = 2 * period, len(values), new_period / period
    before = -(-round((length - loop) * ratio) // 28) * 28
    count = before + 2 * new_period

    def at(i):
        return np.where(i < 0, 0, values[np.where(i < length, np.maximum(i, 0), length - loop + (i - length) % loop)])

    return encode(resampled(at, np.arange(count) / ratio, ratio), before // 28), before // 28


def read_bank(bank):
    """{patch: (record's 7 bytes, [(highest frequency, gain, period, values, their place)])}"""
    patches = {}
    for patch in range(256):
        place = struct.unpack_from("<I", bank, patch * 4)[0]
        if not place:
            continue
        record, zones = bank[place:place + 8], []
        for zone in range(record[7]):
            highest, gain, period_log, _, data, length = struct.unpack_from("<IHBBII", bank, place + 8 + 16 * zone)
            zones.append((highest, gain, 1 << period_log, np.frombuffer(bank, np.int8, length, data).astype(np.int16) * 256, data))
        patches[patch] = (record[:7], zones)
    return patches


def period_for(values, period):
    """the shortest period (a multiple of 14) that loses nothing heard"""
    for new in range(14, period + 14, 14):
        above, all_of_it = lost(values, new / period)
        if new >= period or above < UNHEARD * all_of_it:
            return new


def zones_of(patch, lowest, played):
    """[(highest frequency, gain, original period, new period, values, their place)] of a patch, none faster than the PS1 reads. A part of it
    is kept once if one period serves all of what it plays, or else again for its higher notes"""
    zones, below = [], 0
    for highest, gain, period, values, place in patch:
        first, top = max(below + 1, lowest), min(highest, played)
        below = highest
        while first <= top:
            new = period_for(values, period)
            end = top
            while int(SPU_TOP / CHIP / end) < new:
                one = int(SPU_TOP / CHIP / end) // 14 * 14
                above, all_of_it = lost(values, one / period)
                if one * first * CHIP >= 2 * HEARD_TOP or above < SPLIT * all_of_it:
                    new = one
                else:
                    end = max(first, end // 2)
                    if end == first:
                        new = min(new, int(SPU_TOP / CHIP / end) // 14 * 14)
            zones.append((highest if end == top else end, gain, period, new, values, place))
            first = end + 1
    return [(100000000 if i == len(zones) - 1 else zone[0], *zone[1:]) for i, zone in enumerate(zones)]


def requests():
    """{(group, number): (samples, patches, songs)} each sound plays alone, and {patch: the lowest and highest frequency}"""
    listed, played = defaultdict(lambda: (set(), set(), set())), {}
    made, program_of_it = OUT / "sound_requests.txt", tool("sound_requests")
    if not made.exists() or made.stat().st_mtime < max(program_of_it.stat().st_mtime, program.ASSETS.stat().st_mtime):
        made.write_text(subprocess.run([program_of_it, program.ASSETS], check=True, capture_output=True, text=True).stdout)
    for line in made.read_text().splitlines():
        group, number, kind, which, low, high = line.split()
        listed[int(group, 16), int(number, 16)]["spm".index(kind)].add(int(which, 16))
        if kind == "p":
            before = played.get(int(which, 16), (1 << 30, 0))
            played[int(which, 16)] = min(before[0], int(low)), max(before[1], int(high))
    return listed, played


def heard():
    """by set: the samples, the patches and the sounds asked for, of the tests"""
    made = [defaultdict(set) for _ in range(3)]
    with ProcessPoolExecutor(6) as pool:
        for found in pool.map(census.script, sorted(census.EV.glob("*.ev"))):
            for all_of_them, one in zip(made, (found[0], found[1], found[3])):
                for where, what in one.items():
                    all_of_them[min(where, SETS - 1)] |= what
    asked = {where: {(int(group, 16) & 0x7F, int(number, 16)) for group, number in what} for where, what in made[2].items()}
    return made[0], made[1], asked


def sets_of(listed):
    samples, patches, asked = heard()
    where = defaultdict(set)
    for number, what in asked.items():
        for sound in what:
            where[sound].add(number)
    everywhere = {sound for sound, stages in where.items() if len(stages) >= MANY and sound[0] != 1}
    sets = []
    for number in range(SETS):
        sounds = asked.get(number, set()) | everywhere
        sets.append((samples[number].union(*(listed[s][0] for s in sounds)), patches[number].union(*(listed[s][1] for s in sounds)),
                     set().union(*(listed[s][2] for s in sounds)) & set(range(0x12))))
    return sets


def size_of(values, ratio):
    return -(-round(len(values) * ratio) // 28) * 16


def ratios_for(sets, samples, patch_bytes):
    """({sample: the part of its rate it is kept at}, {sample: its noise there and at its own rate}, the sets' bytes): the
    samples are taken down, the one that gains least noise a byte first, until every set fits"""
    ratios = {number: 1.0 for number in range(SAMPLES)}
    used = sorted(set().union(*(needs for needs, _, _ in sets)))
    with ThreadPoolExecutor(6) as pool:
        ways = [(number, ratio) for number in used for ratio in (1.0, *RATES)]
        noise = dict(zip(ways, pool.map(lambda way: noise_at(samples[way[0]], way[1]), ways)))
    while True:
        sizes = [sum(size_of(samples[s], ratios[s]) for s in needs) + sum(patch_bytes[p] for p in patches) for needs, patches, _ in sets]
        worst = max(range(SETS), key=lambda n: sizes[n])
        if sizes[worst] <= ROOM:
            return ratios, {n: (noise[n, ratios[n]], noise[n, 1.0]) for n in used if ratios[n] != 1}, sizes
        choices = []
        for number in sets[worst][0]:
            now = ratios[number]
            for ratio in RATES:
                saved = size_of(samples[number], now) - size_of(samples[number], ratio)
                if ratio < now and saved > 0:
                    choices.append(((noise[number, ratio] - noise[number, now]) / saved, number, ratio))
        assert choices, "the sounds do not fit"
        _, number, ratio = min(choices)
        ratios[number] = ratio


def c_tables(text, samples, pages, ratios, patches, zones, first_songs):
    """sound_ps1.c: the program's tables as sound_tables.c read them, and what the PS1's layer needs"""
    effects = sorted({int(place) for place in re.findall(r"DATA\((\d+)\)", text)})
    layout = [(int(p["address"], 16), p["size"]) for p in json.loads((ROOT / "assets/sound/data/layout.json").read_text())["pieces"]]
    ends = {address: address + size for address, size in layout}
    low = [place for place in effects if place < 0x10000] + [place for place in first_songs.values() if place < 0x10000]
    first, last = min(low), max(next(end for start, end in sorted(ends.items()) if start <= place < end) for place in low)
    data = (OUT / "sound_data.bin").read_bytes()[first:last]
    text = re.sub(r"DATA\((\d+)\)", lambda m: f"made_events + {int(m[1]) - first}", text)
    out = ["/* made by tools/ps1/pack/sounds.py */", '#include "sound_ps1.h"', "", '#include "sound.h"', "",
           f"static const uint8_t made_events[{len(data)}] = {{" + "".join(("\n\t" if i % 24 == 0 else "") + f"{b}," for i, b in enumerate(data)) + "\n};",
           text.replace("const uint8_t made_", "static const uint8_t made_").replace("const uint16_t made_", "static const uint16_t made_")]
    for name in ("pcm_channel_bits", "note_codes", "velocity_levels", "pitch_bend_steps"):
        out.append(f"const uint8_t *{name} = made_{name};")
    out += ["const uint16_t *fm_fnumbers = made_fm_fnumbers + FM_BELOW;", "const uint16_t *pcm_rates = made_pcm_rates + PCM_BELOW;",
            "const struct midi_part *const *part_templates = made_templates;", "const struct instrument *instruments = made_instruments;",
            "const struct drum_kit *drum_kits = made_kits;", "const struct vibrato_preset *vibrato_presets = made_presets;",
            "const struct sound_list *sound_groups = made_lists;", "const uint8_t *const *songs;    /* the stage's (platform_stage_start) */", ""]
    out.append("const uint16_t sound_ps1_sample_pages[SOUND_PS1_SAMPLES] = {" + ", ".join(str(pages[n]) for n in range(SAMPLES)) + "};")
    rate = SAMPLER / 2048 / 44100 * 4096 * 4096
    out.append("const uint16_t sound_ps1_sample_rates[SOUND_PS1_SAMPLES] = {" + ", ".join(str(round(rate * ratios[n])) for n in range(SAMPLES)) + "};")
    out.append("const struct sound_ps1_zone sound_ps1_zones[SOUND_PS1_ZONES] =\n{")
    for highest, gain, _, new, *_ in zones:
        out.append(f"\t{{ {highest}u, {round(CHIP * new / 44100 * 4096 * 32768)}u, {gain}u }},")
    out.append("};\nconst struct sound_ps1_patch sound_ps1_patches[] =\n{")
    index = 0
    for patch, (record, count) in sorted(patches.items()):
        out.append(f"\t{{ 0x{patch:02X}, {index}, {count}, {{ {', '.join(map(str, record))} }} }},")
        index += count
    out.append("};")
    (OUT / "sound_ps1.c").write_text("\n".join(out) + "\n")
    (OUT / "sound_ps1.h").write_text(f"""/* made by tools/ps1/pack/sounds.py */
#ifndef SOUND_PS1_H
#define SOUND_PS1_H

#include <stdint.h>

#define SOUND_PS1_START   0x{START:X}u    /* sound_common.bin's place in the sound memory; a set's own goes after it */
#define SOUND_PS1_SAMPLES {SAMPLES}u
#define SOUND_PS1_ZONES   {len(zones)}u
#define SOUND_PS1_PATCHES {len(patches)}u

struct sound_ps1_zone
{{
	uint32_t highest;    /* the highest frequency (the low 11 bits shifted by the octave) it plays */
	uint16_t rate;       /* frequency * rate >> 15: the PS1's pitch */
	uint16_t gain;       /* the synthesizer's output a value of the sample's high byte, in 1/256 */
}};

struct sound_ps1_patch
{{
	uint8_t number, zone, zones;
	uint8_t envelope[7];    /* total level, attack, decay, sustain level, sustain rate, release, scaling */
}};

extern const uint16_t sound_ps1_sample_pages[SOUND_PS1_SAMPLES];     /* pages of 256 until the program is told of the end */
extern const uint16_t sound_ps1_sample_rates[SOUND_PS1_SAMPLES];    /* the program's rate * this >> 12: the PS1's pitch */
extern const struct sound_ps1_zone sound_ps1_zones[SOUND_PS1_ZONES];
extern const struct sound_ps1_patch sound_ps1_patches[SOUND_PS1_PATCHES];

#endif
""")


def write_songs(sets, places, sizes, memory):
    """sound_songs.c: each stage's songs in its block, with the 128 songs' table of that stage (one it has not is the empty song)"""
    out = ["/* made by tools/ps1/pack/sounds.py */", "#include <stdint.h>", ""]
    # (0xFF 0x2F: the end of the track)
    out.append("static const uint8_t no_song[4] = { 0, 0xFF, 0x2F, 0 };")
    for number, (_, _, songs) in enumerate(sets):
        room = f'__attribute__((section(".stage_{number:02x}.b.songs"), aligned(4)))'
        for song in sorted(songs):
            data = memory[places[song]:places[song] + sizes[places[song]]]
            out.append(f"static const uint8_t song_{number:02x}_{song:02x}[] {room} = {{"
                       + "".join(("\n\t" if i % 32 == 0 else "") + f"{b}," for i, b in enumerate(data)) + "\n};")
        out.append(f"static const uint8_t *const songs_{number:02x}[18] {room} = {{ "
                   + ", ".join(f"song_{number:02x}_{s:02x}" if s in songs else "no_song" for s in range(18)) + " };")
    out.append(f"const uint8_t *const *const sound_ps1_songs[{SETS}] = {{ " + ", ".join(f"songs_{n:02x}" for n in range(SETS)) + " };")
    (OUT / "sound_songs.c").write_text("\n".join(out) + "\n")


def len_after(values, ratio):
    return round(len(values) * ratio)


def main():
    listed, notes = requests()
    sets = sets_of(listed)
    text = subprocess.run([tool("sound_tables"), program.ASSETS, OUT / "sound_data.bin"], check=True, capture_output=True, text=True).stdout
    text, songs, sample_lines = re.split(r"/-\w+\n", text)
    song_places = {int(line.split()[1]): int(line.split()[2]) for line in songs.splitlines()}
    memory = (OUT / "sound_data.bin").read_bytes()
    raw = np.frombuffer(memory, np.uint8, SOUND_BYTES)
    samples, pages, sample_places = {}, {}, {}
    for line in sample_lines.splitlines():
        number, place, length, count = map(int, line.split()[1:])
        values = raw[place:place + length].astype(np.int16)
        samples[number] = np.where(values & 0x80, values & 0x7F, -(values & 0x7F)).astype(np.int16) * 256
        pages[number], sample_places[number] = count, place
    bank = read_bank(memory[SOUND_BYTES:])
    played = sorted(set().union(*(patches for _, patches, _ in sets)))
    print(f"patches played: {len(played)} of {len(bank)}")
    zones, patches, zone_numbers, patch_bytes = [], {}, {}, {}
    for patch in played:
        record, all_zones = bank[patch]
        kept = zones_of(all_zones, *notes[patch])
        patches[patch] = (record, len(kept))
        zone_numbers[patch] = range(len(zones), len(zones) + len(kept))
        zones += kept
    with ThreadPoolExecutor(6) as pool:
        zone_data = list(pool.map(lambda z: of_zone(z[4], z[2], z[3]), zones))
    for patch in played:
        patch_bytes[patch] = sum(len(zone_data[z][0]) for z in zone_numbers[patch])
        print(f"  {patch:02X}: {patch_bytes[patch]} bytes, zones", [(round(zones[z][0] * CHIP), zones[z][2], zones[z][3]) for z in zone_numbers[patch]])
    ratios, loss, sizes = ratios_for(sets, samples, patch_bytes)
    print("kept at a lower rate (part of the rate, noise then and at its own):",
          ", ".join(f"{n:02X} {ratios[n]:.3g} {loss[n][0]:.2%} {loss[n][1]:.2%}" for n in sorted(loss)))
    used = sorted(set().union(*(needs for needs, _, _ in sets)))
    with ThreadPoolExecutor(6) as pool:
        sample_data = dict(zip(used, pool.map(lambda n: encode(at_rate(samples[n], ratios[n])), used)))

    common = set.intersection(*(needs for needs, _, _ in sets)), set.intersection(*(patches for _, patches, _ in sets))
    pieces = lambda needs, voices: [("s", n) for n in sorted(needs)] + [("z", z) for p in sorted(voices) for z in zone_numbers[p]]
    data_of = lambda piece: sample_data[piece[1]] if piece[0] == "s" else zone_data[piece[1]][0]
    shared, places = bytearray(), {}
    for piece in pieces(*common):
        places[piece] = START + len(shared)
        shared += data_of(piece)
    (OUT / "sound_common.bin").write_bytes(shared)
    print(f"in every set: {len(common[0])} samples, {len(common[1])} patches, {len(shared) / 1024:.0f} KB")
    for number, (needs, voices, _) in enumerate(sets):
        own, where = bytearray(), dict(places)
        for piece in pieces(needs - common[0], voices - common[1]):
            where[piece] = START + len(shared) + len(own)
            own += data_of(piece)
        assert len(shared) + len(own) == sizes[number] <= ROOM
        table = [where.get(("s", n), 0) // 8 for n in range(SAMPLES)] + [where.get(("z", z), 0) // 8 for z in range(len(zones))]
        table += [0] * (len(table) % 2)
        (OUT / f"sound_{number:02x}.bin").write_bytes(b"SSSN" + struct.pack(f"<I{len(table)}H", len(own), *table) + own)
        print(f"{'stage ' + format(number, '02X') if number < SETS - 1 else 'scenes'}: {len(needs)} samples, {len(voices)} patches, "
              f"{sizes[number] / 1024:.0f} KB of {ROOM / 1024:.0f}, {len(own) / 1024:.0f} its own")
    c_tables(text, samples, pages, ratios, patches, zones, song_places)
    (OUT / "songs.txt").write_text("".join(f"{number} {' '.join(map(str, sorted(songs)))}\n" for number, (_, _, songs) in enumerate(sets)))
    # (a song: its piece of the sound's data)
    pieces_of = {int(p["address"], 16): p["size"] for p in json.loads((ROOT / "assets/sound/data/layout.json").read_text())["pieces"]}
    used_songs = sorted(set().union(*(songs for _, _, songs in sets)))
    (OUT / "song_sizes.txt").write_text("".join(f"{n} {pieces_of[song_places[n]]}\n" for n in used_songs))
    write_songs(sets, song_places, pieces_of, memory)
    # what verify_sounds.c compares: each sample's place, values before and now; each zone's, with its periods and loop
    lines = [f"s {n} {sample_places[n]} {len(samples[n])} {len_after(samples[n], ratios[n])} {round(ratios[n] * 8)}" for n in used]
    lines += [f"z {i} {SOUND_BYTES + z[5]} {len(z[4])} {z[2]} {z[3]} {zone_data[i][1]}" for i, z in enumerate(zones)]
    (OUT / "sound_check.txt").write_text("\n".join(lines) + "\n")


if __name__ == "__main__":
    main()
