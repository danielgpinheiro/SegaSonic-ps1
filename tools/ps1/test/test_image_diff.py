#!/usr/bin/env python3
"""image_diff.py finds nothing in the same picture, and names the layer and the sprite of a pixel changed by one level."""
import numpy

import image_diff


def main():
    good, made, lines = image_diff.host_frame("ice_3p", 3000)
    assert image_diff.explain(good, made, lines, good) == []
    for bit, name in enumerate(image_diff.LAYERS):
        rows, columns = numpy.nonzero(made == 1 << bit)
        if not len(rows):
            continue
        y, x = int(rows[len(rows) // 2]), int(columns[len(rows) // 2])
        other = good.copy()
        other[y, x, 1] ^= 1
        told = image_diff.explain(good, made, lines, other)
        assert told[0].startswith("1 pixels differ") and f"x {x}, y {y}" in told[1] and told[1].endswith("made of " + name), told
        assert name != "sprites" or any(line.startswith("  sprite ") for line in told), told
        print("\n".join(told))
    print("image comparer: right")


if __name__ == "__main__":
    main()
