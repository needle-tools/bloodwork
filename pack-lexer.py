"""Takes the shader and the weights out of the gpu-lexer package, so the app can run them itself."""

import array
import re
import sys

source, shader_out, weights_out = sys.argv[1:]
with open(source, encoding="utf-8") as f:
    code = f.read()

shader = re.search(r'UA="(enable f16;[^"\\]*)"', code).group(1)
with open(shader_out, "w", encoding="utf-8") as f:
    f.write(shader)

# Runs of weights, each with its scale. A letter is a small signed whole number.
runs = [float(x) for x in re.search(r"KA=\[([^\]]*)\]", code).group(1).split(",")]
letters = re.search(r'LA="([A-Za-z0-9_-]*)"', code).group(1)
order = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"
weights = array.array("f")
for count, scale in zip(runs[::2], runs[1::2]):
    for c in letters[len(weights) : len(weights) + int(count)]:
        v = order.index(c)
        weights.append((-(v + 1) / 2 if v & 1 else v / 2) * scale)
assert len(weights) == len(letters)
with open(weights_out, "wb") as f:
    weights.tofile(f)
