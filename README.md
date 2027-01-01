<img src="docs/icon.png" alt="Bloodwork icon: seven glowing red cells under a microscope" width="112" height="112" />

# Bloodwork

[![Latest release](https://img.shields.io/github/v/release/needle-tools/bloodwork?color=d7263d&label=release)](https://github.com/needle-tools/bloodwork/releases/latest)
[![Blood 0.0.30](https://img.shields.io/badge/Blood-0.0.30-8b0000)](https://github.com/anomalyco/blood)
[![WebGPU](https://img.shields.io/badge/WebGPU-wgpu--native-005a9c?logo=webgpu&logoColor=white)](https://github.com/gfx-rs/wgpu-native)

**Get your disk's bloodwork done.** Bloodwork is a native Mac app that maps all your git repositories: how big they are, what depends on what, what's filling your disk, and what your coding agents are up to. Written in [Blood](https://github.com/anomalyco/blood), drawn with WebGPU, MIT licensed.

**[Download Bloodwork](https://github.com/needle-tools/bloodwork/releases/latest)** for Macs with Apple silicon and macOS 15 or later. It also runs on Windows 11, if you [build it yourself](#build-it-yourself).

![65 projects as cells in seven groups, with lines between those that use each other](docs/map.webp)

Each cell is a git repository, sized by disk space. Lines are dependencies. Related projects sit together. Zoom in for folders and files.

## Features

### What filled your disk

The menu bar shows free space over a day, week or month, when the disk will be full, which projects grew, and your last agent sessions.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/menu-dark.webp">
  <img src="docs/menu-light.webp" alt="The menu: free space over a day, and the four projects that grew most, each with what grew inside" width="440">
</picture>

Also: swap, caches, logs and temporary files.

Point at the diagram to see what grew or shrank at that moment. When a lot of space disappears at once, the menu names the program or file behind it within seconds.

In Disk mode you see how much is free and what can be made again: packages, build files and caches. A folder says whether its project has work that isn't committed or pushed. Bloodwork itself deletes nothing.

### Who depends on what

Select a project to see what it uses and what uses it. Isolate it to hide everything unrelated. Point at a line to see the version and where it's written down. Lines that go the same way are bundled.

![sourdough-shop and the 16 projects connected to it, with details in a panel](docs/isolate.webp)

Supports npm, pnpm, Yarn, Bun, Cargo, Go, Python, Unity and git submodules.

Select a file to see every file that uses it, across projects.

### Who's still on the old version

Pick a package to group projects by the version they use. Here: three.js.

![Projects that use three.js, grouped by version](docs/packages.webp)

### What your coding agents are up to

Replay finished sessions on the map, all at once or one at a time. To find an old one, press ⌘K and write what you remember of it: "the session where we converted the models".

![Seven agent sessions replayed together, with the projects they worked in lit up](docs/sessions.webp)

Orange is a change, green is a commit. Folders outside of a project, such as those for temporary files, show up beside it while they're used. Open any step to read that part of the transcript. "To review" lists what agents changed and nobody committed yet. Pick Today, Week or Month to see what they did while you were away: which projects changed, which session did how much, and what isn't committed.

![One session step by step: changes in orange, commits in green, across several projects](docs/session.webp)

A file's details list the sessions and commits that changed it. Pick a folder to get all sessions that worked in it.

Press L to follow every session at work: Claude Code, Codex, opencode and pi, next to each other on one map. Each has its own colour and leaves a trail from file to file. The bar below says what it's doing, and lights up when it's waiting for you.

![Five agent sessions at work on the map, one of them waiting for an answer](docs/live.webp)

Click one to follow only that. While a command runs, you see what it prints, how its tests go and which programs are at work. Every step is listed: point at one to read the command, its output and the file it's about, be it code, a picture or a 3D model. When a command works with several files, the map shows them all, tied to the step. The Detail button below the map goes from questions and answers only to every file of every step. Subagents are one row each, and a click takes you to their own steps, with an overview and a summary like any session.

Drag the timeline to go back and replay what happened, and press Live to return to now. When it's done, you see what it did: the projects it worked in, where code grew or shrank, its tools and how long they ran, time and cost.

### Git history

Play a project's commits by branch, year or month. Marks above the timeline are agent sessions from the same time. Compare any two commits to see the lines added and removed in each file.

![Commit 31 of 39 in sourdough-shop compared with an older one, with the lines added and removed in each file](docs/history.webp)

Replay sessions, the commits of several repositories and disk growth together, in the order they happened. Press the layers button in a replay to add something or leave it out, and choose the time. In Disk mode, History shows how the disk filled up: how much each place grew or shrank, and how full the disk was.

### Your own views

Make a view of the folders you care about, such as your work repositories, or Downloads and Movies. Each one is a tab next to Projects and Disk, and shows its folders as either. The sessions, replays and search are then only about those folders.

Add one under Settings > Views, or right-click a folder and pick "Save as View". Going to something outside of a view leaves it.

### Search

⌘K searches projects, packages, agent transcripts and every file on the disk, including those git ignores. Narrow files down with the buttons, or write it:

| | |
| --- | --- |
| `kind:3d` | Also `image`, `video`, `audio`, `code`, `document`, `archive`, `data`, `ai`, `font`, `app`, `disk`, `log`, `design` and `backup` |
| `kind:project` | Only projects. Also `session`, `file` and `folder` |
| `.glb`, `ext:glb,fbx` | Endings |
| `>100MB`, `10MB..1GB` | Sizes |
| `changed:7d`, `changed:2026-03`, `changed:<1y` | Dates. The last one is for files that nobody changed in a year |
| `in:shop`, `in:/a/path` | Places |
| `-word`, `"two words"` | Without a word, or exactly these |
| `by:size`, `by:date` | Order |

"Show on the map" leaves only these files and the folders they're in. In the terminal it's `bloodwork files "kind:3d >100MB"`.

Projects and files in them are also found by meaning: "planets and galaxies" finds `moon-phases` and `star-atlas`.

For sessions, describe what you remember: "the session where we moved the shop to another host". Download EmbeddingGemma in the settings (334 MB) to find them by meaning too. It runs on your Mac.

![Searching for "planets and galaxies" finds exoplanet-notes, moon-phases, light-pollution and star-atlas](docs/search.webp)

### Keys in your sessions

Agents print environment files and commands with passwords in them, and all of it stays in the transcripts as plain text. Bloodwork marks sessions that contain API keys, private keys, or random values in anything called a password, token or secret. Click the key to see the place. Keys aren't stored or sent anywhere.

### Filters

For projects: agents at work, uncommitted, unpushed, unpublished, behind main, last commit, your share of the commits, number of files, owner.

For the disk: kind of file, size, last change.

### Layout

The layout button switches the map between three layouts:

- **Rectangles by size**: a treemap. The area of each rectangle is its exact size on disk.
- **Round**: the default.
- **Dense**: less space between cells, so more names fit.

The Connections slider sets which dependencies between projects are visible:

- **Only when selected**: the direct dependencies of the selected project.
- **A few**: the strongest one of each project in its cluster.
- **In clusters**: all within a cluster.
- **Between clusters**: also the strongest ones to other clusters.
- **All**: every dependency.

With a project selected, each step adds another level of dependencies.

### Keyboard

| Key | |
| --- | --- |
| F, Enter | Fly to what's selected |
| ↑ ↓ | Previous and next folder or file, biggest first |
| → ← | Into a folder, and back out. Also ⌘↓ ⌘↑ |
| Space | View the file or the project's files, or play and pause |
| ⌘Y | Quick Look |
| ⌘O | Open in the usual app |
| Home, 0 | Show everything |
| + − | Zoom |
| ⌘F, / | Search |
| ⌘1 ⌘2 | Projects, Disk |
| ⌘3 … ⌘9 | Your own views |
| ⌘B ⌘I | List, details |
| L | Follow live sessions, or stop |
| [ and ] | To the round before, or the next one |
| ⌘A | Select all text in the code viewer |
| ⌘C | Copy the selected text, or the path |
| ⌘E | Edit the file |
| ⌘, | Settings |

### Code viewer and editor

Zoom into a file to read it on the map, with syntax highlighting, line numbers and a minimap. Headings and regions are named; click one to go there. Pictures, SVGs, videos, PDFs, 3D models and fonts show in their cells. Click a 3D model, PDF, video or Office document to turn, scroll or play it right there with Quick Look (macOS). Drag any file into another app.

Press Space on a project to browse its files as a tree. You can select and copy text there, and the viewer follows files that are moved or renamed.

⌘E edits a file in its cell. Unsaved changes are kept as drafts, and a file that changed meanwhile isn't overwritten.

Highlighting runs on the GPU with [gpu-lexer](https://www.npmjs.com/package/gpu-lexer).

![A TypeScript file on the map, zoomed in until its text is readable](docs/file.webp)

### In the terminal

For you and your coding agents. No command changes or deletes anything.

```sh
bloodwork disk                  # free space, how fast it goes, and what grew
bloodwork left                  # what this agent session left on the disk
bloodwork left --all            # temporary folders of all sessions, the biggest first
bloodwork spare                 # packages, build files and caches that can be made again
bloodwork size ~/shop           # how big a folder is, what's in it, and what grew
bloodwork find "the session where we moved the shop to another host"
bloodwork keys                  # keys, tokens and passwords that ended up in sessions, and where
bloodwork session ID            # what happened in a session: questions, answers, files, commits, time and cost
bloodwork session ID --at 1234  # all of what was said there. Searches give the position
bloodwork changed src/cart.ts   # which sessions changed a file, or something in a folder
bloodwork project shop          # what it uses, what uses it, and its sessions
```

Add `--json` for programs. `bloodwork help` lists everything.

To install the command:

```sh
ln -s /Applications/Bloodwork.app/Contents/MacOS/bloodwork ~/.local/bin/bloodwork
```

For agents, add this to your `AGENTS.md` or `CLAUDE.md`:

```
`bloodwork help` shows how to find old agent sessions, projects and files, and where disk space went.
When you're done, run `bloodwork left` to see what your session left on the disk.
```

## Install

Requires Apple silicon and macOS 15 or later.

Download the zip from the [latest release](https://github.com/needle-tools/bloodwork/releases/latest), unpack it and move Bloodwork to Applications. It updates itself.

It maps your home folder by default. In the settings, pick other folders and disks, also several at once and external ones, and hide what you don't want on the map, such as `**/node_modules`. Hidden folders still count, so the totals agree with the disk.

To measure your home folder or the whole disk, give Bloodwork Full Disk Access in System Settings > Privacy & Security. Otherwise macOS asks for folders one by one, and Bloodwork waits for each answer. Files that are only in iCloud, Google Drive or another cloud stay there.

Indexing and search run on your Mac. Bloodwork loads the icons of web pages that your agents read from those sites. "Load website icons" in the settings turns that off. Your files only change when you edit and save them. The index and drafts are in `~/Library/Application Support/Bloodwork`.

## Performance

Measuring a folder with 326,242 files on an M2 Max:

| | Median time |
| --- | --- |
| **Bloodwork** | **1.1 s** |
| `du -sk` | 3.6 s |

Unlike `du`, Bloodwork counts data shared by APFS clones once.

## How it works

- **Index:** `getattrlistbulk` reads a whole folder per call. After the first scan, FSEvents reports changes, and only those folders are read again, including changes from while the app was closed. A [model](bloodwork/ledger_tests.blood) checks that none is missed, whatever order they arrive in and wherever Bloodwork is stopped.
- **Map:** layout and interface are written in Blood and drawn through [wgpu-native](https://github.com/gfx-rs/wgpu-native), using our macOS backend for Blood's `ui` package in [`ui-webgpu`](ui-webgpu).
- **Search by meaning:** [potion-code-16M](https://huggingface.co/minishlab/potion-code-16M), a static embedding model that runs on the CPU. Works best in English.
- **Transcripts:** memory-mapped, and only new lines are read after the first time.

The "Mine" filter uses the owners you set with `git config bloodwork.owners NAME` in any repository.

## Build it yourself

Requires [Blood](https://github.com/anomalyco/blood) 0.0.30, Xcode's command line tools, CMake and Python 3.

```sh
./app.sh          # builds and installs to ~/Applications
blood test bloodwork
```

On Windows it requires Blood 0.0.30, LLVM, Visual Studio's C++ tools, CMake, Git and Python 3.

```powershell
.\app.ps1         # builds, installs and adds it to the Start menu
```

## License

[MIT](LICENSE). Made by [Needle](https://needle.tools).

Built with Blood, wgpu-native, potion-code-16M, gpu-lexer, llama.cpp, zstd and Sparkle ([licenses](THIRD-PARTY.txt)).
