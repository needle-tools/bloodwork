"""Makes the invented projects, git history and agent sessions that the pictures in the README show.

    python3 make.py FOLDER    writes FOLDER/home, about 150 MB

Everything comes from a fixed seed, so it's the same each time, except that dates count back from today.
shoot.sh takes the pictures."""
import datetime, json, os, random, subprocess, sys

HOME = os.path.abspath(sys.argv[1]) + '/home'
ROOT = HOME + '/projects'
TODAY = datetime.datetime.now(datetime.timezone.utc).replace(hour=16, minute=0, second=0, microsecond=0) - datetime.timedelta(days=1)
rnd = random.Random(4)

GROUPS = [
    ('An online shop for a sourdough bakery: orders, ovens and delivery routes',
     'sourdough-shop oven-scheduler crumb-ui flour-prices delivery-bikes loaf-photos yeast-diary bakery-kiosk bread-api croissant-math'),
    ('Astronomy tools for telescopes, star catalogs and night sky images',
     'star-atlas telescope-driver comet-watch moon-phases sky-stitcher exoplanet-notes nebula-render dome-control meteor-log light-pollution orbit-kit eclipse-timer'),
    ('Sensors and planning for a vegetable garden: soil, water and seeds',
     'soil-sensor seed-library tomato-cam rain-barrel compost-bot garden-planner bee-counter greenhouse'),
    ('A small game with sprites, levels and physics',
     'tiny-golem raft-racer moss-engine pixel-ferry goblin-market sprite-forge level-weaver dungeon-dice kite-physics snail-derby ghost-train lantern-quest hex-harbor'),
    ('Audio synthesis, sequencers and sheet music tools',
     'tape-echo drum-garden cello-sampler loop-station score-reader synth-shelf metronome choir-mixer vinyl-index'),
    ('Maps of hiking trails, ferries and mountain huts with elevation data',
     'trail-tiles hut-finder ferry-times contour-kit gpx-cleaner summit-log valley-weather'),
    ('A command line tool for developers: files, logs and terminals',
     'log-otter rename-monkey port-finder dotfiles json-peek clip-stack'),
]
LIBS = {'svelte': ['^5.46.0', '^5.46.0', '^4.2.19'], 'three': ['^0.182.0', '^0.182.0', '^0.169.0', '^0.158.0'], 'vite': ['^7.3.0', '^7.3.0', '^6.4.1', '^5.4.21'],
        'typescript': ['^5.9.3', '^5.9.3', '^5.4.5'], 'zod': ['^4.2.0', '^3.25.0'], 'hono': ['^4.11.0'], 'd3': ['^7.9.0'], 'tone': ['^15.1.22', '^14.9.17'], 'maplibre-gl': ['^5.14.0', '^4.7.1'], 'pixi.js': ['^8.14.0', '^7.4.3']}
STEMS = 'index store layout format parse queue cache routes theme search panel list session upload render worker events filters export schedule'.split()
LINES = ['export function next(list, i) { return list[(i + 1) % list.length]; }', 'const seen = new Map();', 'if (!item) return null;', 'for (const entry of entries) total += entry.size;', '// Sorted once, then only looked up.', 'export const limit = 24;']


def write(path, data):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(data if isinstance(data, bytes) else data.encode())


def git(p, *args, who='Robin', at=TODAY):
    when = at.strftime('%Y-%m-%dT%H:%M:%S+00:00')
    env = {'PATH': os.environ['PATH'], 'HOME': HOME, 'GIT_AUTHOR_DATE': when, 'GIT_COMMITTER_DATE': when}
    for role in ('AUTHOR', 'COMMITTER'):
        env[f'GIT_{role}_NAME'], env[f'GIT_{role}_EMAIL'] = who, f'{who.lower()}@example.com'
    return subprocess.run(['git', '-C', p, '-c', 'core.hooksPath=/dev/null', *args], env=env, check=True, capture_output=True, text=True).stdout.strip()


def filler(ext, size):
    if ext in ('png', 'glb', 'wav'):
        return rnd.randbytes(size)
    return '\n'.join(rnd.choice(LINES) for _ in range(40)) * (size // 2000 + 1)


for about, names in GROUPS:
    names = names.split()
    for i, n in enumerate(names):
        p = f'{ROOT}/{n}'
        deps = {f'@demo/{x}': 'workspace:*' for x in names[:i] if rnd.random() < (.75 if x in names[:2] else .14)}
        if rnd.random() < .25:
            other = rnd.choice(['crumb-ui', 'moss-engine', 'contour-kit', 'json-peek', 'synth-shelf'])
            if other != n:
                deps[f'@demo/{other}'] = 'workspace:*'
        for lib in rnd.sample(list(LIBS), 3):
            deps[lib] = rnd.choice(LIBS[lib])
        write(p + '/package.json', json.dumps({'name': f'@demo/{n}', 'version': '1.0.0', 'description': about, 'dependencies': deps}, indent=2))
        write(p + '/README.md', f'# {n}\n\n{about}. This part is {n.replace("-", " ")}.\n')
        write(p + '/.gitignore', 'node_modules\ndist\n')
        size = int(60_000 * 2 ** (rnd.random() * 6.2))
        for d in rnd.sample(['src/core', 'src/view', 'assets', 'test', 'docs', 'node_modules/three', 'node_modules/vite', 'dist', 'src/view/panels'], rnd.randint(4, 8)):
            for stem in rnd.sample(STEMS, rnd.randint(2, 9)):
                ext = rnd.choice(['png', 'glb', 'wav'] if d == 'assets' else ['md'] if d == 'docs' else ['ts', 'ts', 'css', 'json'])
                write(f'{p}/{d}/{stem}.{ext}', filler(ext, int(size * rnd.random() ** 2 / 3) + 300))
        git(p, 'init', '-q', '-b', 'main')
        git(p, 'add', '-A')
        git(p, 'commit', '-qm', f'Start {n}', at=TODAY - datetime.timedelta(days=rnd.randint(75, 400)))
        if n not in ('sourdough-shop', 'crumb-ui', 'bread-api', 'delivery-bikes') and rnd.random() < .3:
            write(p + '/README.md', f'# {n}\n\n{about}.\n\nMore soon.\n')

SLOTS = '''import type { Order, Slot } from "../types";

/** Bikes leave every half hour, and each one carries eight orders. */
const SLOT_MINUTES = 30;
const ORDERS_PER_BIKE = 8;

export function freeSlots(day: Date, orders: Order[], bikes: number): Slot[] {
  const taken = new Map<number, number>();
  for (const order of orders) taken.set(order.slot, (taken.get(order.slot) ?? 0) + 1);

  const slots: Slot[] = [];
  for (let minute = 7 * 60; minute < 18 * 60; minute += SLOT_MINUTES) {
    const left = bikes * ORDERS_PER_BIKE - (taken.get(minute) ?? 0);
    if (left > 0) slots.push({ day, minute, left });
  }
  return slots;
}

/** Bread has to be out of the oven before it can go on a bike. */
export function afterBaking(slots: Slot[], readyAt: number): Slot[] {
  return slots.filter((slot) => slot.minute >= readyAt + 15);
}
'''
# Ten weeks of work on the shop: who, what, and the files it touched.
WORK = [
    ('Robin', 'Show opening hours on the front page', ['src/pages/home.ts', 'src/pages/hours.ts']), ('Kim', 'Sort loaves by how fresh they are', ['src/catalog/sort.ts', 'test/sort.test.ts']),
    ('Robin', 'Keep the basket when the page reloads', ['src/basket/store.ts', 'src/basket/restore.ts']), ('Kim', 'Add rye and spelt to the catalog', ['src/catalog/breads.json', 'assets/rye.png', 'assets/spelt.png']),
    ('Robin', 'Round prices to five cents', ['src/basket/price.ts', 'test/price.test.ts']), ('Ada', 'Print labels for allergens', ['src/labels/print.ts', 'src/labels/allergens.ts']),
    ('Robin', 'Load photos only when they are in view', ['src/catalog/photo.ts', 'src/pages/home.ts']), ('Kim', 'Let regulars reorder with one click', ['src/orders/again.ts', 'src/basket/store.ts']),
    ('Ada', 'Warn when a loaf is almost sold out', ['src/catalog/stock.ts', 'src/catalog/sort.ts']), ('Robin', 'Move payment into its own step', ['src/checkout/pay.ts', 'src/checkout/steps.ts']),
    ('Kim', 'Fix tax for orders from abroad', ['src/basket/price.ts', 'src/checkout/tax.ts']), ('Robin', 'Send a receipt by email', ['src/orders/receipt.ts', 'src/orders/mail.ts']),
]
shop = ROOT + '/sourdough-shop'
for week in range(3):
    for i, (who, what, files) in enumerate(WORK):
        at = TODAY - datetime.timedelta(days=72 - week * 22 - i * 1.7, hours=rnd.randint(0, 6))
        for f in files:
            write(f'{shop}/{f}', filler(f.rsplit('.', 1)[1], rnd.randint(1500, 60_000)))
        git(shop, 'add', '-A')
        git(shop, 'commit', '-qm', [what, f'Tests: {what[0].lower()}{what[1:]}', f'Tidy up: {what[0].lower()}{what[1:]}'][week], who=who, at=at)

# What agents were asked, where, which files they read and changed, and what they said at the end.
A, B, C, D = 'sourdough-shop', 'crumb-ui', 'bread-api', 'delivery-bikes'
SESSIONS = [
    ('claude', 6.2, A, 'Let customers pick a delivery slot at checkout', [(D, 'src/routes.ts'), (C, 'src/orders.ts'), (B, 'src/select.ts')], [(A, 'src/checkout/slots.ts'), (A, 'src/checkout/steps.ts'), (B, 'src/slot-picker.ts'), (C, 'src/slots.ts')], 'Add delivery slots to the checkout',
     'Checkout now offers half-hour delivery slots, and only those with room left on a bike. A slot never starts before the bread is out of the oven.'),
    ('codex', 4.9, C, 'The order API is slow on Saturday mornings, find out why', [(C, 'src/orders.ts'), (A, 'src/orders/again.ts'), ('flour-prices', 'src/feed.ts')], [(C, 'src/orders.ts'), (C, 'src/price-cache.ts')], 'Cache flour prices for an hour',
     'Every order asked for the flour price again. It is kept for an hour now, and the slowest request went from 900 to 40 ms.'),
    ('claude', 3.8, 'star-atlas', 'Draw constellation lines without flicker while zooming', [('orbit-kit', 'src/project.ts'), ('nebula-render', 'src/lines.ts')], [('star-atlas', 'src/lines.ts'), ('orbit-kit', 'src/project.ts')], 'Keep constellation lines steady while zooming', 'The lines are projected once per frame now, together with the stars.'),
    ('claude', 2.7, 'tiny-golem', 'Port the jump physics to moss-engine', [('kite-physics', 'src/wind.ts'), ('moss-engine', 'src/body.ts')], [('moss-engine', 'src/body.ts'), ('moss-engine', 'src/jump.ts'), ('tiny-golem', 'src/player.ts')], 'Use jump physics from moss-engine', 'The golem jumps exactly as high as before, and raft-racer can use the same code.'),
    ('codex', 2.1, 'trail-tiles', 'Update every map project to maplibre-gl 5', [('hut-finder', 'package.json'), ('ferry-times', 'package.json'), ('contour-kit', 'package.json')], [('trail-tiles', 'src/map.ts'), ('hut-finder', 'src/map.ts'), ('ferry-times', 'src/map.ts')], 'Update maplibre-gl to 5', 'All three maps are on version 5. contour-kit did not need a change.'),
    ('claude', 1.3, A, 'Bread photos look blurry on phones', [('loaf-photos', 'src/resize.ts'), (A, 'src/catalog/photo.ts')], [(A, 'src/catalog/photo.ts'), ('loaf-photos', 'src/resize.ts')], 'Serve sharp photos to phones', 'Phones asked for the small photo and stretched it. They get one that matches their screen now.'),
    ('claude', .4, 'greenhouse', 'Water the tomatoes only when the soil is dry', [('soil-sensor', 'src/read.ts'), ('rain-barrel', 'src/valve.ts')], [('greenhouse', 'src/water.ts'), ('rain-barrel', 'src/valve.ts')], 'Water by soil moisture', 'The valve opens below 30% moisture and closes again at 45%.'),
]


def stamp(at):
    return at.strftime('%Y-%m-%dT%H:%M:%S.000Z')


def ident():
    h = f'{rnd.getrandbits(128):032x}'
    return f'{h[:8]}-{h[8:12]}-4{h[13:16]}-a{h[17:20]}-{h[20:]}'


for teller, ago, home, asked, reads, edits, commit, said in SESSIONS:
    cwd, sid, at, lines = f'{ROOT}/{home}', ident(), TODAY - datetime.timedelta(days=ago), []

    def later(low=8, high=70):
        global at
        at += datetime.timedelta(seconds=rnd.randint(low, high))
        return stamp(at)

    def claude(kind, content):
        lines.append({'type': kind, 'sessionId': sid, 'cwd': cwd, 'timestamp': later(), 'uuid': ident(), 'message': {'role': kind, 'content': content}})

    def tool(name, given, answer='Done.'):
        t = f'toolu_{rnd.getrandbits(80):020x}'
        claude('assistant', [{'type': 'tool_use', 'id': t, 'name': name, 'input': given}])
        claude('user', [{'type': 'tool_result', 'tool_use_id': t, 'content': answer}])

    def codex(item):
        lines.append({'timestamp': later(), 'type': 'event_msg', 'payload': {'type': 'item_completed', 'item': {'id': ident(), **item}}})

    def ran(command, where, output):
        if teller == 'claude':
            tool('Bash', {'command': f'cd {where} && {command}'}, output)
        else:
            codex({'type': 'CommandExecution', 'command': ['bash', '-lc', command], 'cwd': where, 'exit_code': 0, 'aggregated_output': output})

    if teller == 'codex':
        lines.append({'timestamp': stamp(at), 'type': 'session_meta', 'payload': {'id': sid, 'cwd': cwd}})
        codex({'type': 'UserMessage', 'content': [{'type': 'text', 'text': asked}]})
    else:
        claude('user', asked)
        claude('assistant', [{'type': 'text', 'text': 'I will look at how this works today before changing anything.'}])
    for n, f in reads + edits:
        if not os.path.exists(f'{ROOT}/{n}/{f}'):
            write(f'{ROOT}/{n}/{f}', filler('ts', rnd.randint(1500, 9000)))
    for n, f in reads:
        if teller == 'claude':
            tool('Read', {'file_path': f'{ROOT}/{n}/{f}'})
        else:
            codex({'type': 'CommandExecution', 'command': ['bash', '-lc', f'cat {f}'], 'cwd': f'{ROOT}/{n}', 'exit_code': 0, 'aggregated_output': '', 'parsed_cmd': [{'type': 'read', 'cmd': f'cat {f}', 'name': f, 'path': f'{ROOT}/{n}/{f}'}]})
    for n, f in edits:
        write(f'{ROOT}/{n}/{f}', SLOTS if f.endswith('slots.ts') else filler('ts', rnd.randint(1500, 9000)))
        if teller == 'claude':
            tool('Edit', {'file_path': f'{ROOT}/{n}/{f}', 'old_string': 'a', 'new_string': 'b'})
        else:
            codex({'type': 'FileChange', 'status': 'completed', 'changes': {f'{ROOT}/{n}/{f}': {'type': 'update', 'unified_diff': '@@\n-a\n+b\n'}}})
    ran('bun test', cwd, '24 pass\n0 fail')
    for n in dict.fromkeys(n for n, _ in edits):
        later()
        git(f'{ROOT}/{n}', 'add', '-A')
        git(f'{ROOT}/{n}', 'commit', '-qm', commit, at=at)
        ran(f'git commit -am "{commit}"', f'{ROOT}/{n}', f'[main {git(f"{ROOT}/{n}", "rev-parse", "--short", "HEAD")}] {commit}\n 2 files changed')
    if teller == 'claude':
        claude('assistant', [{'type': 'text', 'text': said}])
        path = f'{HOME}/.claude/projects/{cwd.replace("/", "-").replace(":", "-")}/{sid}.jsonl'
    else:
        codex({'type': 'AgentMessage', 'content': [{'type': 'text', 'text': said}]})
        path = f'{HOME}/.codex/sessions/{at:%Y/%m/%d}/rollout-{at:%Y-%m-%dT%H-%M-%S}-{sid}.jsonl'
    write(path, ''.join(json.dumps(x, separators=(',', ':')) + '\n' for x in lines))
    os.utime(path, (at.timestamp(), at.timestamp()))
print(f'{sum(len(n.split()) for _, n in GROUPS)} projects and {len(SESSIONS)} sessions in {HOME}')
