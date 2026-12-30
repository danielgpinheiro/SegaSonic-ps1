"""The system's liblz4, as ctypes has it: Homebrew's folders are not where it looks by itself"""
import ctypes
import ctypes.util
import sys


def load():
    for name in (ctypes.util.find_library("lz4"), "/opt/homebrew/lib/liblz4.dylib", "/usr/local/lib/liblz4.dylib", "liblz4.so.1"):
        try:
            if name:
                return ctypes.CDLL(name)
        except OSError:
            continue
    sys.exit("liblz4 is not there: docs/ps1/BUILD.md says where to get it")
