"""The program's data as the PS1's C has it: pieces of memory with their pointers known, from the game's own loader run
in mipsim at two addresses."""
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "sim"))
import build

ROOT = build.ROOT
OUT = ROOT / "build" / "ps1pack"
ASSETS = ROOT / "build" / "bin" / "segasonic.assets"
PLACES = (0x80010000, 0x80510000)


class Piece:
    """address (in the first run), data, place in the program's data (None: a table of pointers), pointers {offset:
    (piece, offset in it)}, functions {offset: number}, and the names
    of the tables in it with where each starts"""
    def __init__(self, address, data, place, each):
        self.address, self.data, self.place, self.each = address, data, place, each
        self.pointers, self.functions, self.tables, self.starts = {}, {}, [], {}
        self.pointed = len(data)    # (a table of pointers': up to its last one)


def read(path):
    data = path.read_bytes()
    assert data[:4] == b"SSTB"
    first, last, pieces, tables, functions = struct.unpack_from("<5I", data, 4)
    at = 24
    made = list(struct.iter_unpack("<4I", data[at:at + 16 * pieces]))
    at += 16 * pieces
    named, used = [], set()
    for _ in range(tables):
        pointer, value, length = struct.unpack_from("<3I", data, at)
        name = data[at + 12:at + 12 + length].rstrip(b"\0").decode()
        while name in used:    # (a piece may have two pointers, of two types)
            name += "'"
        used.add(name)
        named.append((name, pointer, value))
        at += 12 + length
    called = struct.unpack_from(f"<{functions}I", data, at)
    return first, made, named, called, data[at + 4 * functions:]


def run_loader():
    names = [ROOT / "runtime/src" / name for name in ("game.c", "restart.c", "clock.c", "cabinet.c", "saved.c", "game_data.c",
                                                      "video_layer_native.c")]
    objects = build.compile_all([*build.GAME, *names, build.LIBC, build.SIM / "sim_libc.c", ROOT / "tools/ps1/pack/tables_ps1.c",
                                 ROOT / "tools/ps1/pack/no_sound.c"], "tables", ("-Os",))
    OUT.mkdir(parents=True, exist_ok=True)

    def one(number):
        program, made = OUT / f"tables{number}.elf", OUT / f"tables{number}.bin"
        build.link([build.start(), *objects], program, PLACES[number])
        build.run([build.simulator(), "--ram", "96", "--limit", "2000", program, ASSETS, made])
        return read(made)

    build.simulator()
    build.start()
    with build.ThreadPoolExecutor(2) as pool:
        return list(pool.map(one, (0, 1)))


def pieces():
    """(the pieces in the order they were made, the tables' names -> their pieces)"""
    (first, made, named, called, memory), (first_2, made_2, named_2, called_2, memory_2) = run_loader()
    moved = PLACES[1] - PLACES[0]
    assert first_2 - first == moved and len(made) == len(made_2) and len(memory) == len(memory_2)
    known = {address: (size, place, each) for address, size, place, each in made if size}
    from bisect import bisect_right
    made_starts = sorted(known)
    inside = {}    # a table that starts within a piece (or at its end): the piece
    for _, _, value in named:
        near = bisect_right(made_starts, value) - 1
        if value in known or (near >= 0 and value < made_starts[near] + known[made_starts[near]][0]):
            inside[value] = made_starts[near]
        else:
            known[value] = (None, None, 4)
    starts = sorted(known)
    found = {}
    for index, start in enumerate(starts):
        size, place, each = known[start]
        if size is None:    # a table of pointers: up to the next piece, which its first record or its last pointer precedes
            end = starts[index + 1] if index + 1 < len(starts) else first + len(memory)
            size = end - start
        found[start] = Piece(start, memory[start - first:start - first + size], place, each)
    order = [found[start] for start in starts]
    number_of = {}
    for number, address in enumerate(called):
        number_of.setdefault(address, number)
    lows = [piece.address for piece in order]
    for piece in order:
        at = piece.address - first
        size = len(piece.data) & ~3
        words = struct.unpack_from(f"<{size // 4}I", memory, at)
        words_2 = struct.unpack_from(f"<{size // 4}I", memory_2, at)
        for index, (word, word_2) in enumerate(zip(words, words_2)):
            if word == word_2:
                continue
            assert word_2 - word == moved, f"{piece.address:#x}+{index * 4:#x}: {word:#x} and {word_2:#x}"
            if word in number_of:
                piece.functions[index * 4] = number_of[word]
                continue
            target = order[bisect_right(lows, word) - 1]
            assert 0 <= word - target.address <= len(target.data), (
                f"{word:#x}, at {piece.address:#x}+{index * 4:#x} (place {piece.place}, {len(piece.data)} bytes), is in no piece; "
                f"the one before: {target.address:#x}, {len(target.data)} bytes, place {target.place}")
            piece.pointers[index * 4] = (target, word - target.address)
    # (the empty entries after its last pointer are a table's too: a trapped Mighty's fifth animation is one, and the game reads it)
    for piece in order:
        if piece.place is None:
            assert piece.pointers or piece.functions, piece.tables
            end = piece.pointed = max([*piece.pointers, *piece.functions]) + 4
            while piece.data[end:end + 4] == bytes(4):
                end += 4
            piece.data = piece.data[:end]
    tables = {}
    for name, _, value in named:
        piece = found[inside.get(value, value)]
        tables[name] = piece
        piece.tables.append(name)
        piece.starts[name] = value - piece.address
    order = [part for piece in order for part in scripts_apart(piece, order, tables)]
    return order, tables


SCRIPT_END = 0xAA


def scripts_apart(piece, order, tables):
    """A piece of layer scripts (src/video/video.c: run_layer_script), one after another without a name of the program's
    data between them, as a piece a script (each to the next's start, for one has another table after it): they are of many stages. Others as they are."""
    if piece.each != 1 or piece.pointers or len(piece.data) < 0x1000:
        return [piece]
    leads = [(other, at, offset) for other in order for at, (target, offset) in other.pointers.items() if target is piece]
    starts = sorted({0, *(offset for _, _, offset in leads), *piece.starts.values()})
    parts = list(zip(starts, [*starts[1:], len(piece.data)]))
    if not all(piece.data[start] >= 0x90 and SCRIPT_END in piece.data[start:end] for start, end in parts[:-1]) or len(parts) < 2:
        return [piece]
    made = {start: Piece(piece.address + start, piece.data[start:end], piece.place + start, 1) for start, end in parts}
    for other, at, offset in leads:
        other.pointers[at] = (made[offset], 0)
    for name, start in piece.starts.items():
        tables[name] = made[start]
        made[start].tables.append(name)
        made[start].starts[name] = 0
    return list(made.values())


if __name__ == "__main__":
    order, tables = pieces()
    whole = sum(len(piece.data) for piece in order)
    print(f"{len(order)} pieces, {whole} bytes, {sum(len(p.pointers) for p in order)} pointers, "
          f"{sum(len(p.functions) for p in order)} functions, {len(tables)} tables")
    # what each table reaches that no table before it reached
    seen, sizes = set(), []
    for name, piece in tables.items():
        size, todo = 0, [piece]
        while todo:
            one = todo.pop()
            if one.address in seen:
                continue
            seen.add(one.address)
            size += len(one.data)
            todo += [target for target, _ in one.pointers.values()]
        sizes.append((size, name, len(piece.data), len(piece.pointers)))
    for row in sorted(sizes, reverse=True)[:45]:
        print(*row)
    print("not reached:", sum(len(p.data) for p in order if p.address not in seen))
