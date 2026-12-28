# Changelog

## 1.3.0 – 2026-12-28 – Live cells

### Added

- Watch your coding agents work. Press L to follow all sessions of Claude Code, Codex, opencode and pi on the map, or pick the ones you want. You see where each one is, what it's doing, and when it's waiting for you.
- Click a session to follow only that one, with every step it takes: point at one to read the command, what it printed, and the file it's about, be it code, a picture or a 3D model.
- See what a command prints while it runs, how many tests passed and failed, and which programs are at work with their CPU and memory. Output is live for Claude Code on macOS and for opencode. For other agents you see the programs and the logs they write.
- Go back in a live session: drag its timeline or pick a question, and it plays from there. Live takes you back to now.
- Subagents are one row each. Click one to see its own steps, files and report, and those of the subagents it started.
- An overview next to the steps shows every question of a session at once: how long it took, which tools it used, and how many lines were added and removed.
- When a session is done, the map shows what it did: the projects it worked in, where code grew or shrank, its longest steps, time and cost.
- See what a session took: working and waiting time, tokens, what they cost at list prices, and what fills its context.
- See what your agents did in the last day, week or month: which projects changed, which session did how much, and what isn't committed yet. Pick Today, Week or Month in the Sessions list.
- See who changed a file: its details list the sessions and commits that did. Pick a folder to get all sessions that worked in it, or pick sessions to see only the projects they worked in.
- Replay sessions, the commits of any number of repositories and disk growth together, in the order they happened. The layers button in a replay adds something or leaves it out.
- Replay how the disk filled up: History in Disk mode shows how much each place grew or shrank, when it filled up the most, and which session worked there at the time.
- Search every file on the disk as you type, by name, kind, size, date and place: press ⌘K and write `kind:3d >100MB`, `.mp4 changed:7d` or `castle in:shop -backup`. "Show on the map" leaves only these files and the folders they're in.
- See what can go when the disk is full: packages, build files, caches and Unity's import cache. A folder says whether it can be made again, and whether its project has work that isn't committed or pushed.
- Click the picture of a 3D model, PDF, video or Office document to open it right there on the map with Quick Look. Turn the model, scroll or play, and press Escape to get back (Mac only).
- Drag a file from Bloodwork into another app. ⌘O opens it in its usual app, and ⌘Y in Quick Look.
- Find a session by what you remember of it, such as "the session where we converted the models". For better results, download EmbeddingGemma (334 MB) in the settings. It runs on your Mac.
- See which sessions contain keys, tokens or passwords, and where. Bloodwork knows the keys of 23 services, and doesn't store or send what it finds.
- Choose which disks and folders to measure, also several at once and external ones. Settings have their own window.
- Hide folders from the map with rules, such as `**/node_modules`. Hidden folders still count, so totals and growth agree with the disk.
- Connections that go the same way are bundled. Point at a tie to see what's in it.
- Web pages that agents read are listed with the icon of the site. Bloodwork gets these icons from the sites themselves. "Load website icons" in the settings turns that off.
- The menu lists the last three agent sessions. Click one to see where it is now.
- Use Bloodwork in the terminal, for you and your agents: find sessions, projects and files, see where the space went, what a session left on the disk, and what can be made again. Every command has `--json`, and none changes anything. See the README.
- Bloodwork runs on Windows 11, on NTFS drives. There's no download yet: see "Build it yourself" in the README.

### Improved

- Names are found and ordered the way [uFuzzy](https://github.com/leeoniya/uFuzzy) does it: `needle engine` also finds `needle-engine`, and words can be in any order. Of names that fit equally well, what you touched last comes first. A misspelt word still finds similar names.
- Point at the diagram in the menu to see which places grew or shrank at that time. It has times and free space at its sides.
- When a gigabyte or more comes at once, the menu says within seconds what it was: the program whose memory was moved to the disk, or the file that's being written and by whom.
- The menu knows within minutes what filled the disk, instead of after up to three hours.
- Much less work in the background and at the start: only what changed is read again, and git is asked only about projects in which something changed.
- Replays are easier to follow: the view moves steadily, trails are longer, and what changed stays lit for a while. They work in Projects too, not only in Disk.
- A folder with very many files or folders no longer ends at "210 more": zoom in or click, and the cell opens.
- Pictures, videos and 3D models fill their cell, and show up from further away.
- Edit files of up to 16 MB, instead of 1 MB. When a file can't be edited, it says why.
- A right click selects what it's on. Buttons have icons, and say what they do and their key when you point at them.
- What agents do is said in words more often, for commands, scripts and the tools of MCP servers.
- Sessions are listed by their title instead of their first question, and older Codex sessions, which Codex compresses, are included. All sessions are read once more after the update.
- Keys and tokens are hidden in what Bloodwork shows of a session.

### Fixed

- Black dots no longer appear on cells and in the blur behind them on some Macs, such as those with an M5.
- A folder that takes the place of another one with the same name is noticed. Builds and package managers do this often, and Bloodwork went on showing the old one. After the update, all folders are read once more in the background.
- Changes are no longer missed when Bloodwork quits while it's still catching up.
- When a lot changes at once and macOS can't deliver all of it, Bloodwork takes the rest from the change log of macOS, instead of reading every folder again.
- Caches, temporary folders and apps are no longer measured from scratch every time, so the menu shows what grew right away.
- An index that was damaged, for example by a power cut, is read again instead of showing wrong sizes.
- When macOS keeps folders of the disk to itself, there's a button to give Bloodwork Full Disk Access.
- Files that are only in a cloud, such as iCloud or Google Drive, are never downloaded.
- Projects with more than 60,000 files show all of them.
- Files that are seen as a whole no longer show patterns that aren't there.
- Changes are noticed when someone commits in a submodule.
- Bloodwork no longer keeps asking git about repositories with Git LFS in which nothing changed.

## 1.2.0 – 2026-12-24 – At your fingertips

### Added

- Press F to fly to what's selected.
- Move through folders and files with the arrow keys. Space views a file, ⌘C copies its path, + and − zoom, ⌘1 and ⌘2 switch between Projects and Disk. All keys are in the README.
- About, updates and settings are in the Bloodwork menu at the top of the screen.

### Improved

- Buttons stay in place when a panel opens, so a second click in the same spot undoes the first.
- Closing the details keeps the selection.
- Turning off Isolate or History goes back to where you were looking.
- Cells are sized linearly by default.
- Updates are downloaded in the background and installed when you quit Bloodwork. The menu says when one is ready, and restarts into it. Both can be turned off in the settings.
- "Check for Updates…" is always in the menu, at the bottom with "Quit Bloodwork". "Open Bloodwork" is above them.

### Fixed

- The first part of the "Your commits" filter shows every project you have a part in. Projects only you worked on are never left out.
- ⌘Q and "Quit" in the Dock quit Bloodwork. They only closed its window.
- "Compare from here" can be cleared right where it was clicked.
- macOS no longer asks whether Bloodwork may access Apple Music.

## 1.1.0 – 2026-12-24 – Down to the text

### Added

- Zoom into a file on the map to read it: from far away a minimap of its words in colour, up close the text, with line numbers.
- Long files are laid out in columns, with a strip of the whole file at the side. Click or drag along it to move through the file.
- Headings and regions in Markdown, HTML and code are named on the map. Click a name to go there.
- Pictures, SVGs, videos, PDFs and fonts show in their cells.
- Double-click a file to see all of it, and again to read the place you clicked.
- Search results and changed files open on the map.
- Select a file to see lines to every file it uses, and to every file that uses it, across projects too. Works for TypeScript, JavaScript, Svelte, Vue, HTML, CSS, Markdown, Python, Rust, Go, C, C++, C#, Swift, Java, Kotlin, shaders and Blood.
- Edit a file right in its cell with ⌘E. What you don't save is kept as a draft, and a file that changed meanwhile isn't overwritten.
- See what takes up the room in your projects: packages, build files, caches, git history, and how much of it is in projects untouched for 90 days.
- See the lines added and removed in each file of a commit, or compare any two commits.
- Find commits by SHA, and the last commit that touched a file, with ⌘K.
- "To review" lists what agents changed and nobody committed yet, with the diff.
- Show only one kind of step in a session, open the diff of a commit an agent made, and jump to the session that started it.
- List only sessions from today, this week or this month.
- Right-click anything on the map to open it, show it in Finder, or copy its path.
- Filter projects by where agents are at work now, by any local work, and by how much of it is yours.
- Point at a line between two projects to see which version is used and where it's written down. Click it to open that file at the right line, double-click to go to its other end.

### Improved

- Long lines can go on without wrapping, and file contents can be hidden from the map.
- What's under the pointer shows on blurred glass, with symbols for dependencies, uncommitted changes and growth instead of a list.

### Fixed

- Bloodwork is in the Dock and ⌘Tab while its window is open.

## 1.0.0 – 2026-12-24 – Your disk's bloodwork

The first release of **Bloodwork**, a native Mac app that maps all your git repositories.

### Added

- Map of all git repositories in a folder or on the whole disk, grouped by dependencies and topic, down to single files.
- Disk growth in the menu bar over a day, week or month, with the projects, caches, temporary files and swap that changed most.
- Dependencies from npm, Cargo, Go, Python, Unity and git submodules. Isolate a project to see only what it's connected to.
- Projects grouped by the version of a package they use.
- Replay of Claude Code and Codex sessions, one at a time or all together.
- Git history on the map by branch, year or month, with the agent sessions from the same time.
- ⌘K search for projects, packages and files, also by meaning, and for text in agent transcripts: 17 GB in 15 to 30 ms.
- Filters for uncommitted, unpushed and unpublished work, branches behind main, last commit, number of files and owner.
- Code viewer with GPU highlighting by `gpu-lexer`.
- Snapshots of the whole map, and a button to copy a picture of it.
- Updates from the menu.
