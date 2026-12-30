"""The disc's image (mkpsxiso), and its files' numbers. FILES.TBL, a sector: "SSFT", how many, then the first sector and the bytes of
each in the numbers' order: written once the first image says where they lie, into a second one."""
import os
import shutil
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
PACKED = ROOT / "build/ps1pack/disc"
SCRIPTS = ROOT / "build/ps1test/scripts"
MKPSXISO = Path(os.environ.get("MKPSXISO") or shutil.which("mkpsxiso") or ROOT.parent.parent / "third_party/mkpsxiso-2.30-Darwin/bin/mkpsxiso")
LICENSE = os.environ.get("PS1_LICENSE")    # (a LICENSE.DAT of your own, for a console that asks for it: never in the repository)
SETS = 19
KINDS = ("STAGE", "TILES", "SOUND", "SPR")
# (a stage's files one after another: read together)
NAMES = [f"{kind}_{number:02X}.BIN" for number in range(SETS) for kind in KINDS] + ["SOUND.BIN", "SPR_ALL.BIN", "TEST.SSI", "SPR_13.BIN", "SPR_14.BIN", "SOUND_13.BIN"]
DATE = "20261230000000"
SECTOR = 2352


def number(name):
    return NAMES.index(name)


def header(path):
    """disc_files.h"""
    text = "/* made by tools/ps1/exe/disc.py: the files' numbers */\n#pragma once\n"
    text += "".join(f"#define DISC_{kind}(set) ((set) * {len(KINDS)}u + {at}u)\n" for at, kind in enumerate(KINDS[:3]))
    text += f"#define DISC_SPR(set) ((set) < {SETS}u ? (set) * {len(KINDS)}u + 3u : {number('SPR_13.BIN')}u + (set) - {SETS}u)    /* (the demos') */\n"
    text += f"#define DISC_SOUND_COMMON {number('SOUND.BIN')}u\n#define DISC_SOUND_ALL {number('SOUND_13.BIN')}u    /* (the scenes' with every song) */\n#define DISC_SPR_ALL {number('SPR_ALL.BIN')}u\n"
    text += f"#define DISC_TEST_SCRIPT {number('TEST.SSI')}u\n#define DISC_FILES {len(NAMES)}u\n"
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.read_text() != text:
        path.write_text(text)


def lying(image):
    """{name: (first sector, bytes)} of the files in the image's DATA folder and in its root"""
    def sector(at):
        opened.seek(at * SECTOR + 24)
        return opened.read(2048)

    def folder(at, size):
        for index in range(size // 2048):
            data, place = sector(at + index), 0
            while place + 33 < 2048 and data[place]:
                name = data[place + 33:place + 33 + data[place + 32]]
                if len(name) > 1:
                    yield name.decode().split(";")[0], *struct.unpack_from("<I4xI", data, place + 2), data[place + 25] & 2
                place += data[place]

    with open(image, "rb") as opened:
        first = sector(16)
        found = {}
        for name, at, size, inside in folder(*struct.unpack_from("<I4xI", first, 158)):
            if inside:
                found.update((one, (where, bytes_)) for one, where, bytes_, _ in folder(at, size))
            else:
                found[name] = at, size
        return found


def master(folder, image, files):
    """the image of the EXE in 'folder' and of 'files' {name on the disc: path}"""
    work = image.with_suffix(".work")
    work.mkdir(parents=True, exist_ok=True)
    (work / "SYSTEM.CNF").write_bytes(b"BOOT = cdrom:\\SSONIC.EXE;1\r\nTCB = 4\r\nEVENT = 10\r\nSTACK = 801FFF00\r\n")
    (work / "FILES.TBL").write_bytes(bytes(2048))
    # (the last file must not lie next to the track's end: the drive reads ahead)
    (work / "PAD.BIN").write_bytes(bytes(2048) * 150)

    def entry(name, path):
        return f'<file name="{name}" type="data" source="{path}" date="{DATE}"/>\n'

    inside = "".join(entry(name, files[name]) for name in NAMES if name in files)
    if LICENSE and not Path(LICENSE).is_file():
        sys.exit(f"PS1_LICENSE: {LICENSE} is not there")
    licence = f'<license file="{Path(LICENSE).resolve()}"/>\n' if LICENSE else ""
    where = work / "disc.xml"
    where.write_text(f'''<?xml version="1.0" encoding="UTF-8"?>
<iso_project image_name="{image}" cue_sheet="{image.with_suffix(".cue")}">
<track type="data">
<identifiers system="PLAYSTATION" application="PLAYSTATION" volume="SEGASONIC" volume_set="SEGASONIC" publisher="HOMEBREW" data_preparer="MKPSXISO" creation_date="{DATE}00" modification_date="{DATE}00"/>
{licence}<directory_tree>
{entry("SYSTEM.CNF", work / "SYSTEM.CNF")}{entry("FILES.TBL", work / "FILES.TBL")}{entry("SSONIC.EXE", folder / "segasonic.exe")}{entry("VERSION.TXT", folder / "VERSION.TXT")}<dir name="DATA" date="{DATE}">
{inside}</dir>
{entry("PAD.BIN", work / "PAD.BIN")}</directory_tree>
</track>
</iso_project>
''')

    def make():
        done = subprocess.run([MKPSXISO, "-y", where], capture_output=True, text=True)
        if done.returncode:
            sys.exit(f"mkpsxiso: {done.stdout[-2000:]}{done.stderr[-2000:]}")
        found = lying(image)
        return b"SSFT" + struct.pack("<I", len(NAMES)) + b"".join(struct.pack("<2I", *found.get(name, (0, 0))) for name in NAMES)

    image.unlink(missing_ok=True)    # (mkpsxiso writes over an image and leaves in the licence's sectors what was there)
    table = make()
    (work / "FILES.TBL").write_bytes(table.ljust(2048, b"\0"))
    if make() != table:
        sys.exit("the files moved between the two images")
    for path in work.iterdir():
        path.unlink()
    work.rmdir()
    return image


def stages(folder):
    return {path.name: path for path in folder.glob("STAGE_*.BIN")}


def whole(folder):
    return master(folder, folder / "segasonic.bin", {**stages(folder), **{path.name: path for path in PACKED.iterdir()}})


def test(folder, script, pictures=False, named=None):
    # (a folder of their own: macOS takes stage_09.bin for STAGE_09.BIN)
    shown = {path.name: path for kind in ("TILES", "SPR") for path in (*PACKED.glob(f"{kind}_??.BIN"), *PACKED.glob(f"{kind}_ALL.BIN"))} if pictures else {}
    shown.update((path.name, path) for path in PACKED.glob("SOUND*.BIN"))
    return master(folder, folder / "discs" / f"{named or script}.bin", {**stages(folder), **shown, "TEST.SSI": SCRIPTS / f"{script}.ssi"})
