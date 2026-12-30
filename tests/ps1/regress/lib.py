"""What the regression tests share: their list, how one fails or is left out, and the work several of them look at (done once a run).
Each test has the number of its entry in docs/ps1/REGRESSIONS.md. A test raises Failed, or Skipped when something it needs is not there."""
import functools
import subprocess
import sys
import threading
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
HERE = Path(__file__).resolve().parent
OUT = ROOT / "build/regress"
PACK, SCRIPTS, BIN, PS1 = ROOT / "build/ps1pack", ROOT / "build/ps1test/scripts", ROOT / "build/bin", ROOT / "build/ps1"
ASSETS = BIN / "segasonic.assets"
sys.path[:0] = [str(ROOT / "tools/ps1" / folder) for folder in ("exe", "render", "sound", "sim", "pack", "test")]
import make    # noqa: E402  (exe's, before tools/ps1/pack is in front: it has one too)


class Failed(Exception):
    pass


class Skipped(Exception):
    pass


class Test:
    def __init__(self, number, symptom, run, tier, known):
        self.number, self.symptom, self.run, self.tier, self.known = number, symptom, run, tier, known
        self.name = f"{number} {run.__name__}"


TESTS = []


def reg(number, symptom, tier="fast", known=False):
    """known: a problem that is still there. The test then fails, and is listed as KNOWN; one that passes says so, to be looked at"""
    def add(run):
        TESTS.append(Test(f"REG-{number:03}", symptom, run, tier, known))
        return run
    return add


def expect(right, what):
    if not right:
        raise Failed(what)


def once(function):
    """the function's result, made one time for all who ask (its failure too)"""
    lock, made = threading.Lock(), {}

    @functools.wraps(function)
    def ask(*args):
        with lock:
            mine = made.setdefault(args, [threading.Lock(), None, None])
        with mine[0]:
            if mine[1] is None:
                try:
                    mine[1:] = [True, function(*args)]
                except (Failed, Skipped) as error:
                    mine[1:] = [False, error]
        if not mine[1]:
            raise mine[2]
        return mine[2]
    return ask


def need(*paths):
    for path in paths:
        if not Path(path).exists():
            raise Skipped(f"{Path(path).relative_to(ROOT) if ROOT in Path(path).parents else path} is not there (docs/ps1/BUILD.md)")


def tool(*command, good=True, **more):
    """a command's output, both kinds. good: it must end with 0"""
    try:
        done = subprocess.run([str(part) for part in command], capture_output=True, text=True, stdin=subprocess.DEVNULL, cwd=ROOT, **more)
    except subprocess.TimeoutExpired as late:
        raise Failed(f"{Path(str(command[1] if 'ython' in str(command[0]) else command[0])).name} is still running after {late.timeout:.0f} s") from None
    said = (done.stdout + done.stderr).strip()
    if good:
        expect(done.returncode == 0, f"{Path(str(command[1] if 'ython' in str(command[0]) else command[0])).name} ended with {done.returncode}: {said[-400:]}")
    return done.returncode, said


def python(script, *more, good=True, **others):
    return tool(sys.executable, ROOT / script, *more, good=good, **others)


UNIT_FLAGS = ["-O1", "-g", "-w", "-fsanitize=undefined", "-fno-sanitize-recover", "-DRENDER_HOST", "-DSEGASONIC_CONSOLE", "-DSEGASONIC_PS1",
              *(f"-I{ROOT / folder}" for folder in ("runtime/include", "src", "runtime/src", "console", "ports/headless", "ports/headless/state", "ports/ps1/render"))]


@once
def unit(name, *sources):
    """the program of tests/ps1/regress/NAME.c with 'sources' of the port"""
    libraries = [ROOT / f"build/cmake/libsonic_{one}.a" for one in ("game_ps1", "data")] if "libraries" in sources else []
    need(*libraries)
    OUT.mkdir(parents=True, exist_ok=True)
    made = OUT / name
    tool("cc", *UNIT_FLAGS, HERE / f"{name}.c", *(ROOT / one for one in sources if one != "libraries"), *libraries, "-lpthread", "-o", made)
    return made


def unit_right(name, sources, *arguments):
    code, said = tool(unit(name, *sources), *arguments, good=False)
    expect(code == 0, said or f"{name} ended with {code}")


@once
def rows(name, *stream):
    """a script's frames as the renderer makes them, on the model of the GPU: {what: its numbers}"""
    import render
    need(render.TOOL, ASSETS, SCRIPTS / f"{name}.ssi", PACK / "sprites.dir")
    out = OUT / f"{name}{'-'.join(map(str, stream))}.rows"
    OUT.mkdir(parents=True, exist_ok=True)
    tool(render.TOOL, "--ps1-input", SCRIPTS / f"{name}.ssi", "--assets", ASSETS, "--ps1-render", PACK, out, *(["--ps1-render-stream", *stream] if stream else []))
    import numpy as np
    made = np.fromfile(out, np.uint32).reshape(-1, len(render.FIELDS)).astype(np.int64)
    out.unlink()
    expect(len(made) > 100, f"{name} drew {len(made)} frames")
    return {field: made[:, at] for field, at in render.AT.items()}


def none_of(field, *names, stream=()):
    """no frame of the scripts has it"""
    for name in names:
        made = rows(name, *stream)
        value = made[field]
        expect(not value.any(), f"{name}: {field} {int(value.max() if field == 'full' else value.sum())}, first in frame {int(made['frame'][value > 0][0]) if value.any() else 0}")


@once
def elf(kind="release"):
    path = PS1 / kind / "segasonic.elf"
    need(path)
    return path


@once
def names(kind="release"):
    return make.symbols(elf(kind))


@once
def code(kind="release"):
    """{function: its instructions' text} of the whole program"""
    import re
    import build
    _, said = tool(build.PREFIX + "objdump", "-d", "--no-show-raw-insn", elf(kind))
    made, now = {}, None
    for line in said.splitlines():
        found = re.match(r"[0-9a-f]{8} <(.+)>:$", line)
        if found:
            now = made.setdefault(found[1], [])
        elif now is not None and ":\t" in line:
            now.append(line)
    return made


@once
def home(*scripts):
    """tools/ps1/test/check_home.py: {script: what it said of it}"""
    need(BIN / "segasonic_ps1_headless", ASSETS)
    _, said = python("tools/ps1/test/check_home.py", *scripts, good=False)
    return {line.split(":")[0]: line for line in said.splitlines()[:-1]}, said


SIMULATOR = threading.Lock()    # (who builds for the CPU simulator, or runs the loader in it: one at a time)


@once
def logic(*arguments):
    """tools/ps1/sim/check_logic.py: {script: (right, what it said)}. One at a time: it builds"""
    import shutil
    if not shutil.which("mipsel-none-elf-gcc"):
        raise Skipped("no mipsel-none-elf-gcc")
    need(ASSETS, PACK / "sprites.dir")
    with SIMULATOR:
        _, said = python("tools/ps1/sim/check_logic.py", *arguments, good=False)
    made = {line.split(":")[0]: line for line in said.splitlines() if ": " in line}
    right = said.splitlines()[-1:] or [""]
    expect("scripts the same" in right[0], f"check_logic.py: {said[-400:]}")
    return made
