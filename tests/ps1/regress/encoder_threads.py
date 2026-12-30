"""How many of six threads compile the encoder of tools/ps1/pack/sounds.py when it is not there yet (REG-076)"""
import sys
import tempfile
import time
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "tools/ps1/pack"))
import sounds

compiled, run = [], sounds.subprocess.run


def slowly(command, **more):
    """each into a file of its own, moved to its place when all have begun"""
    compiled.append(command)
    time.sleep(0.3)
    if len(compiled) > 1 and command is not compiled[0]:
        while not Path(command[-1]).exists():
            time.sleep(0.01)
        return None
    return run(command, **more)


with tempfile.TemporaryDirectory() as folder:
    sounds.OUT, sounds.subprocess.run = Path(folder), slowly
    with ThreadPoolExecutor(6) as pool:
        list(pool.map(lambda _: sounds.encoder(), range(6)))
print(len(compiled))
