"""Makes invented agent sessions work at the same time in the projects that make.py made, as if someone used them now.

    python3 live.py FOLDER SECONDS [PAST]

Writes transcripts below FOLDER/home/.claude and FOLDER/home/.codex, line by line, for SECONDS. What
happens in the first PAST seconds is written at once. Start Bloodwork with HOME=FOLDER/home and --follow all."""
import datetime, json, os, random, sys, time, uuid

HOME = os.path.abspath(sys.argv[1]) + '/home'
ROOT = HOME + '/projects'
LASTS, PAST = float(sys.argv[2]), float(sys.argv[3]) if len(sys.argv) > 3 else 0
rnd = random.Random(11)
START = time.time() - PAST
events = []


def ident():
    # The story is the same each time, the files are not.
    return str(uuid.uuid4())


def stamp(at):
    return datetime.datetime.fromtimestamp(START + at, datetime.timezone.utc).strftime('%Y-%m-%dT%H:%M:%S.%f')[:-3] + 'Z'


def some_lines():
    return ['+x'] * rnd.choice([1, 3, 8, 14, 40]) + ['-y'] * rnd.choice([0, 1, 2, 9])


class Session:
    def __init__(self, teller, project, title, at, parent=None):
        self.teller, self.cwd, self.id, self.at, self.parent = teller, f'{ROOT}/{project}', ident(), at, parent
        if parent:
            self.path = parent.path[:-6] + f'/subagents/agent-{self.id[:12]}.jsonl'
        elif teller == 'claude':
            self.path = f'{HOME}/.claude/projects/{self.cwd.replace("/", "-")}/{self.id}.jsonl'
        else:
            self.path = f'{HOME}/.codex/sessions/{datetime.datetime.now():%Y/%m/%d}/rollout-{self.id}.jsonl'
        if teller == 'claude':
            self.claude('user', title)
            self.put({'type': 'ai-title', 'aiTitle': title, 'sessionId': self.id})
        else:
            self.put({'timestamp': stamp(at), 'type': 'session_meta', 'payload': {'id': self.id, 'cwd': self.cwd}})
            self.codex({'type': 'task_started'})
            self.item({'type': 'UserMessage', 'content': [{'type': 'text', 'text': title}]})

    def put(self, line, touch=None):
        events.append((self.at, self.path, json.dumps(line, separators=(',', ':')) + '\n', touch))

    def wait(self, low, high=None):
        self.at += rnd.uniform(low, high or low * 1.5)
        return self

    def claude(self, kind, content, touch=None, **more):
        self.put({'type': kind, 'sessionId': (self.parent or self).id, 'cwd': self.cwd, 'timestamp': stamp(self.at), 'uuid': ident(), 'message': {'role': kind, 'content': content, **more}}, touch)

    def codex(self, payload, touch=None):
        self.put({'timestamp': stamp(self.at), 'type': 'event_msg', 'payload': payload}, touch)

    def item(self, item, touch=None):
        self.codex({'type': 'item_completed', 'item': {'id': ident(), **item}}, touch)

    def tool(self, name, given, takes, answer='Done.', touch=None, told=None, failed=False):
        t = f'toolu_{uuid.uuid4().hex[:20]}'
        self.claude('assistant', [{'type': 'tool_use', 'id': t, 'name': name, 'input': given}], touch, stop_reason='tool_use')
        if takes is not None:
            self.wait(takes)
            self.claude('user', [{'type': 'tool_result', 'tool_use_id': t, 'content': answer, **({'is_error': True} if failed else {})}])
            if told:
                at, path, line, _ = events[-1]
                events[-1] = (at, path, json.dumps({**json.loads(line), 'toolUseResult': told}, separators=(',', ':')) + '\n', None)
        return self.wait(.8, 2.2)

    def read(self, *files):
        for f in files:
            path = f if f.startswith('/') else f'{self.cwd}/{f}'
            if self.teller == 'claude':
                self.tool('Read', {'file_path': path}, .15)
            else:
                self.item({'type': 'CommandExecution', 'command': ['bash', '-lc', f'cat {path}'], 'cwd': self.cwd, 'exit_code': 0, 'parsed_cmd': [{'type': 'read', 'path': path}]})
                self.wait(.8, 2.4)
        return self

    def edit(self, *files):
        for f in files:
            path = f'{self.cwd}/{f}'
            if self.teller == 'claude':
                self.tool('Edit', {'file_path': path, 'old_string': 'a', 'new_string': 'b'}, .3, touch=path, told={'structuredPatch': [{'lines': some_lines()}]})
            else:
                self.item({'type': 'FileChange', 'status': 'completed', 'changes': {path: {'type': 'update', 'unified_diff': '@@\n' + '\n'.join(some_lines()) + '\n'}}}, path)
            self.wait(1.2, 3)
        return self

    def write(self, path, lines):
        self.tool('Write', {'file_path': f'{self.cwd}/{path}', 'content': 'line\n' * lines}, .3, touch=f'{self.cwd}/{path}', told={'type': 'create', 'content': 'line\n' * lines, 'structuredPatch': []})
        return self.wait(1.2, 3)

    def ask(self, text):
        self.claude('user', text)
        return self.wait(1, 2)

    def run(self, command, takes, answer='24 pass\n0 fail', failed=False):
        if self.teller == 'claude':
            return self.tool('Bash', {'command': command}, takes, answer, failed=failed)
        self.codex({'type': 'function_call', 'name': 'exec'})
        self.wait(takes)
        self.item({'type': 'CommandExecution', 'command': ['bash', '-lc', command], 'cwd': self.cwd, 'exit_code': 0, 'aggregated_output': answer})
        return self.wait(.8, 2)

    def commit(self, title):
        return self.run(f'git commit -am "{title}"', .3, f'[main 1a2b3c4] {title}')

    def say(self, text):
        if self.teller == 'claude':
            self.claude('assistant', [{'type': 'text', 'text': text}], stop_reason='end_turn')
        else:
            self.codex({'type': 'task_complete', 'last_agent_message': text})
        return self


def files(project, *starts):
    out = []
    for d, _, names in os.walk(f'{ROOT}/{project}'):
        rel = os.path.relpath(d, f'{ROOT}/{project}')
        if not any(rel.startswith(s) for s in starts or ('src', 'test')):
            continue
        out += [f'{rel}/{n}' for n in names]
    out.sort()
    rnd.shuffle(out)
    return out


a, b, c, d = files('sourdough-shop', 'src/checkout', 'src/basket', 'src/orders', 'src/catalog', 'test'), files('star-atlas', 'src', 'test'), files('tiny-golem'), files('greenhouse')
shop = Session('claude', 'sourdough-shop', 'Let customers change their delivery slot', 0)
shop.wait(1.5).read(*a[:3]).edit(a[1]).read(a[4]).edit(a[5], a[5]).run('bun test', 7).edit(a[1]).run('bun test', 5, '23 pass\n1 fail', True).commit('Change a delivery slot').say('Customers can move their delivery now.')
shop.wait(1).ask('Also show it in the order overview').read(a[6]).edit(a[6]).write('src/orders/slot-badge.ts', 34).run('bun test', 4).say('The overview shows the slot now.')
shop.wait(1).ask('Remove the old picker').read(a[7]).edit(a[7]).run('rm src/checkout/old-picker.ts', .4).run('bun run build', 8).commit('Remove the old picker').say('The old picker is gone.')
stars = Session('codex', 'star-atlas', 'Speed up the star catalog on old laptops', 1)
stars.wait(1).read(*b[:4]).edit(b[2]).run('bun run bench', 9).read(b[1], b[3]).edit(b[3], b[2]).run('bun run bench', 12).edit(b[0]).commit('Draw stars in one call').say('Twice as fast.')
golem = Session('claude', 'tiny-golem', 'Give every level its own music', 2)
golem.wait(1.5).read(*c[:2])
helpers = [Session('claude', p, f'Look at how {p} does it', golem.at + i, golem) for i, p in enumerate(['tape-echo', 'moss-engine'])]
golem.tool('Agent', {'description': 'Look at the synth projects', 'prompt': '...'}, 18)
for h, p in zip(helpers, ['tape-echo', 'moss-engine']):
    h.read(*[f'{ROOT}/{p}/{f}' for f in files(p, 'src', 'test', 'docs')[:7]]).say('Found it.')
golem.edit(c[1], c[2]).run('bun test', 6).edit(c[1]).say('Every level has its own music.')
green = Session('claude', 'greenhouse', 'Close the roof when a storm is coming', 3)
green.wait(1).read(*d[:2]).edit(d[1]).say('The roof can close at 60 or at 80 km/h. Which one do you want?')
trail = Session('claude', 'trail-tiles', 'Show closed trails in grey', 15)
t = files('trail-tiles', 'src', 'test', 'docs')
trail.wait(1).read(*t[:3]).edit(t[1], t[0]).run('bun test', 30).commit('Closed trails are grey').say('Closed trails are grey now.')

events.sort(key=lambda e: e[0])
for at, path, line, touch in events:
    if at > PAST + LASTS:
        break
    left = START + at - time.time()
    if left > 0:
        time.sleep(left)
    os.makedirs(os.path.dirname(path), exist_ok=True)
    if touch and os.path.exists(touch):
        with open(touch, 'a') as f:
            f.write('// Worked on.\n')
    with open(path, 'a') as f:
        f.write(line)
