<img src="docs/icon.png" alt="Bloodwork icon: seven glowing red cells under a microscope" width="112" height="112" />

# Bloodwork

[![Latest release](https://img.shields.io/github/v/release/needle-tools/bloodwork?color=d7263d&label=release)](https://github.com/needle-tools/bloodwork/releases/latest)
[![Blood 0.0.25](https://img.shields.io/badge/Blood-0.0.25-8b0000)](https://github.com/anomalyco/blood)
[![WebGPU](https://img.shields.io/badge/WebGPU-wgpu--native-005a9c?logo=webgpu&logoColor=white)](https://github.com/gfx-rs/wgpu-native)

**Get your disk's bloodwork done.** Bloodwork is a native Mac app that maps all your git repositories: how big they are, what depends on what, what's filling your disk, and what your coding agents changed. Written in [Blood](https://github.com/anomalyco/blood), drawn with WebGPU, MIT licensed.

**[Download Bloodwork](https://github.com/needle-tools/bloodwork/releases/latest)** for Macs with Apple silicon and macOS 15 or later.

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

On the map, projects are broken down into packages, build files, caches and git history, with how much of it is in projects untouched for 90 days.

### Who depends on what

Select a project to see what it uses and what uses it. Isolate it to hide everything unrelated. Point at a line to see the version and where it's written down.

![sourdough-shop and the 16 projects connected to it, with details in a panel](docs/isolate.webp)

Supports npm, pnpm, Yarn, Bun, Cargo, Go, Python, Unity and git submodules.

Select a file to see every file that uses it, across projects.

### Who's still on the old version

Pick a package to group projects by the version they use. Here: three.js.

![Projects that use three.js, grouped by version](docs/packages.webp)

### What your coding agents did

Replay sessions of Claude Code, Codex, opencode and pi on the map, all at once or one at a time. To find an old one, press ⌘K and write what you remember of it: "the session where we converted the models".

![Seven agent sessions replayed together, with the projects they worked in lit up](docs/sessions.webp)

Orange is a change, green is a commit. Open any step to read that part of the transcript. "To review" lists what agents changed and nobody committed yet.

![One session step by step: changes in orange, commits in green, across several projects](docs/session.webp)

### What they're doing right now

Press L to follow every session that's at work, or pick one or several. Each has its own colour and leaves a trail from file to file. The line below the map says what it's doing, and when it's waiting for you.

Click one to follow only that. Its timeline appears at the bottom, with every question you asked. Drag it to go back and replay what happened, and press Live to return to now. While a command runs, you see what it prints, how its tests go and which programs are at work. Click that to see more of it. When it's done, you see what it did: the projects it worked in, where code grew or shrank, its tools, time and cost.

Each subagent is one row. Click it to see its own steps, and press Escape to go back. Web pages have the icon of their site, which Bloodwork loads from there. "Load website icons" in the settings turns that off.

### Keys in your sessions

Agents print environment files and commands with passwords in them, and all of it stays in the transcripts as plain text. Bloodwork marks sessions that contain keys of 23 services, private keys, or random values in anything called a password, token or secret. Click the key to see the place. Keys aren't stored or sent anywhere.

### Git history

Play a project's commits by branch, year or month. Marks above the timeline are agent sessions from the same time. Compare any two commits to see the lines added and removed in each file.

![Commit 31 of 39 in sourdough-shop compared with an older one, with the lines added and removed in each file](docs/history.webp)

### Everything together

Replay sessions, the commits of several repositories and disk growth together, in the order they happened. Press the layers button in a replay to add something or leave it out, and choose the time. In Disk mode, History shows how the disk filled up: how much each place grew or shrank, and how full the disk was.

### Search

⌘K searches projects, packages, agent transcripts and every file on the disk, including those git ignores. Narrow files down with the buttons, or write it:

| | |
| --- | --- |
| `kind:3d` | Also `image`, `video`, `audio`, `code`, `document`, `archive`, `data`, `ai`, `font`, `app`, `disk`, `log`, `design`, `backup` and `folder` |
| `.glb`, `ext:glb,fbx` | Endings |
| `>100MB`, `10MB..1GB` | Sizes |
| `changed:7d`, `changed:2026-03`, `changed:<1y` | Dates. The last one is for files that nobody changed in a year |
| `in:shop`, `in:/a/path` | Places |
| `-word`, `"two words"` | Without a word, or exactly these |
| `by:size`, `by:date` | Order |

"Show on the map" lights up the folders they're in. In the terminal it's `bloodwork files "kind:3d >100MB"`.

Projects and files in them are also found by meaning: "planets and galaxies" finds `moon-phases` and `star-atlas`.

For sessions, describe what you remember: "the session where we moved the shop to another host". Download EmbeddingGemma in the settings (334 MB) to find them by meaning too. It runs on your Mac.

![Searching for "planets and galaxies" finds exoplanet-notes, moon-phases, light-pollution and star-atlas](docs/search.webp)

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

### Filters

Agents at work, uncommitted, unpushed, unpublished, behind main, last commit, your share of the commits, number of files, owner.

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
| ⌘B ⌘I | List, details |
| L | Follow live sessions, or stop |
| [ and ] | To the round before, or the next one |
| ⌘C | Copy the path |
| ⌘E | Edit the file |
| ⌘, | Settings |

### Code viewer and editor

Zoom into a file to read it on the map, with syntax highlighting, line numbers and a minimap. Headings and regions are named; click one to go there. Pictures, SVGs, videos, PDFs and fonts show in their cells.

⌘E edits a file in its cell. Unsaved changes are kept as drafts, and a file that changed meanwhile isn't overwritten.

Highlighting runs on the GPU with [gpu-lexer](https://www.npmjs.com/package/gpu-lexer).

![A TypeScript file on the map, zoomed in until its text is readable](docs/file.webp)

## Install

Requires Apple silicon and macOS 15 or later.

Download the zip from the [latest release](https://github.com/needle-tools/bloodwork/releases/latest), unpack it and move Bloodwork to Applications. It updates itself.

It maps your home folder by default. Pick another folder or the whole disk in the settings.

To measure your home folder or the whole disk, give Bloodwork Full Disk Access in System Settings > Privacy & Security. Otherwise macOS asks for folders one by one, and Bloodwork waits for each answer. Files that are only in a cloud, such as iCloud or Google Drive, aren't downloaded.

Indexing and search run on your Mac. Your files only change when you edit and save them. The index and drafts are in `~/Library/Application Support/Bloodwork`.

## Performance

Measuring 40,687 folders with 326,242 files on an M2 Max:

| | Median time |
| --- | --- |
| **Bloodwork** | **1.1 s** |
| `du -sk` | 3.6 s |

Unlike `du`, Bloodwork counts data shared by APFS clones once.

With 1.15 million folders and 9.9 million files:

| | |
| --- | --- |
| First scan | 80 s |
| Reopening | 35 ms |
| Search, per key press | 0.8 to 4 ms |
| Search in 17 GB of agent transcripts | 50 to 110 ms |
| Memory, window open | about 400 MB |
| Memory, menu bar only | about 270 MB |

## How it works

- **Index:** `getattrlistbulk` reads a whole folder per call. After the first scan, FSEvents reports changes, and only those folders are read again, including changes from while the app was closed.
- **Map:** layout and interface are written in Blood and drawn through [wgpu-native](https://github.com/gfx-rs/wgpu-native), using our macOS backend for Blood's `ui` package in [`ui-webgpu`](ui-webgpu).
- **Search by meaning:** [potion-code-16M](https://huggingface.co/minishlab/potion-code-16M), a static embedding model, on the CPU at about 0.14 ms per text. Works best in English.
- **Transcripts:** memory-mapped, and only new lines are read after the first time.

The "Mine" filter uses the owners you set with `git config bloodwork.owners NAME` in any repository.

## Build it yourself

Requires [Blood](https://github.com/anomalyco/blood) 0.0.25, Xcode's command line tools, CMake and Python 3.

```sh
./app.sh          # builds and installs to ~/Applications
blood test bloodwork
```

On Windows it requires Blood 0.0.22, LLVM, Visual Studio's C++ tools, CMake, Git and Python 3.

```powershell
.\app.ps1         # builds, installs and adds it to the Start menu
```

## License

[MIT](LICENSE). Made by [Needle](https://needle.tools).

Built with Blood, uFuzzy, wgpu-native, potion-code-16M, gpu-lexer, llama.cpp, zstd and Sparkle ([licenses](THIRD-PARTY.txt)).
