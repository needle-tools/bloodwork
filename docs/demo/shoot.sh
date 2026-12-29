#!/bin/bash
# Takes every picture in the README from the invented projects that make.py makes, about 700 MB in /tmp.
# Needs Blood, git and uv. Look at the pictures before committing them.
set -euo pipefail
cd "$(dirname "$0")/../.."
export PATH="$HOME/.blood/bin:$PATH"
tools/setup.sh
demo=/private/tmp/bloodwork-demo
rm -rf "$demo"
python3 -I docs/demo/make.py "$demo"
blood build bloodwork.main -o "$demo/bloodwork"
export HOME="$demo/home" BLOODWORK_MODEL="$PWD/.deps/model.bin"
unset CLAUDE_CONFIG_DIR CODEX_HOME
projects="$HOME/projects" shop="$HOME/projects/sourdough-shop"

take() {
  local name="$1"; shift
  mkdir -p "$demo/data-$name"
  BLOODWORK_DATA="$demo/data-$name" "$demo/bloodwork" --root "$projects" --projects --settled "$@" \
    --headless-render "$demo/$name.png" --frames 60 > "$demo/$name.log" 2>&1 || { echo "No picture: $name"; cat "$demo/$name.log"; return 1; }
}
# Four at a time.
take map & take isolate --isolate "$shop" & take search --query "planets and galaxies" & take packages --package three & wait
take sessions --sessions --play all --at 95 & take session --sessions --play 6 --at 100 & take history --play "$shop" --at 80 & take file --select "$shop/src/checkout" --file slots.ts & wait

# Agents at work. Their first half minute has happened already.
python3 -I docs/demo/live.py "$demo" 30 34 & sleep 6; take live --follow all; wait

# The menu: look once, let four projects grow, look again.
grow() { mkdir -p "$projects/$1"; dd if=/dev/urandom of="$projects/$1/big.bin" bs=1m count="$2" 2>/dev/null; }
"$demo/bloodwork" watch "$projects" "$demo/index-1.bin" 4 2>/dev/null
grow sourdough-shop/node_modules/ovens 158; grow star-atlas/dist/tiles 104; grow tape-echo/.cache/reels 76; grow tiny-golem/target/debug 58
"$demo/bloodwork" watch "$projects" "$demo/index-1.bin" 5 2>/dev/null
: > "$demo/places.bin"
"$demo/bloodwork" menu "$demo/menu.png" 1938 5 5 "$demo/index-1.bin" "$demo/places.bin"

HOME="$demo" uv run -q --no-project --with pillow python - "$demo" docs <<'PY'
import sys
from PIL import Image, ImageDraw
demo, docs = sys.argv[1:]
for name in 'map isolate search packages sessions session history file live'.split():
    Image.open(f'{demo}/{name}.png').convert('RGB').resize((1860, 1200), Image.LANCZOS).save(f'{docs}/{name}.webp', quality=88, method=6)
# The menu, light above dark.
m = Image.open(f'{demo}/menu.png').convert('RGB')
for name, y in ('light', 0), ('dark', 1410):
    c = m.crop((8, y + 164, 916, y + 1166))
    mask = Image.new('L', c.size, 0)
    ImageDraw.Draw(mask).rounded_rectangle((0, 0, c.width - 1, c.height - 1), 28, fill=255)
    c.putalpha(mask)
    c.save(f'{docs}/menu-{name}.webp', quality=92, method=6)
PY
echo "The pictures are in docs/. The invented projects are in $demo."
