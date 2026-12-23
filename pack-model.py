"""Packs a Model2Vec model for Bloodwork: a hash table of its word pieces, then one row of signed
bytes per piece with its scale. The app reads the file as it is, without parsing anything."""

import array
import json
import struct
import sys

folder, out = sys.argv[1:]
with open(f"{folder}/model.safetensors", "rb") as f:
    head = json.loads(f.read(struct.unpack("<Q", f.read(8))[0]))
    raw = f.read()


def tensor(name, code):
    a = array.array(code)
    a.frombytes(raw[slice(*head[name]["data_offsets"])])
    return a


vocab = json.load(open(f"{folder}/tokenizer.json", encoding="utf-8"))["model"]["vocab"]
rows, dim = head["embeddings"]["shape"]
values, weights, mapping = tensor("embeddings", "f"), tensor("weights", "d"), tensor("mapping", "q")
words = sorted(vocab, key=vocab.get)
assert [vocab[w] for w in words] == list(range(len(words))) and len(words) == len(mapping)

text, starts = bytearray(), array.array("I", [0])
slots = 1 << (len(words) * 2 - 1).bit_length()
table = array.array("I", [0]) * slots
for i, word in enumerate(words):
    raw_word = word.encode()
    text += raw_word
    starts.append(len(text))
    h = 0xCBF29CE484222325
    for c in raw_word:
        h = (h ^ c) * 0x100000001B3 & 0xFFFFFFFFFFFFFFFF
    at = h & (slots - 1)
    while table[at]:
        at = (at + 1) & (slots - 1)
    table[at] = i + 1
text += bytes(-len(text) % 4)

scales, cells = array.array("f"), array.array("b")
for i in range(len(words)):
    row = values[mapping[i] * dim:(mapping[i] + 1) * dim]
    most = max(map(abs, row)) or 1.0
    scales.append(most / 127 * weights[i])
    cells.extend(round(v / most * 127) for v in row)
with open(out, "wb") as f:
    f.write(struct.pack("<8sIIII", b"BLOODEM1", len(words), dim, slots, len(text)))
    for part in (table, starts, text, scales, cells):
        f.write(bytes(part))
