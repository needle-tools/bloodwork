# Changelog

## Unreleased

### Added

- See what your agents did in the last day, week or month: which projects they changed, which session did how much, and what isn't committed yet. Pick Today, Week or Month in the Sessions list, or type "what agents did today" after ⌘K. "Replay last day" plays all of it.
- See who changed a file: its details list the sessions and commits that did, with the agent that made each commit. A click goes to that moment.
- See what can go when the disk is full: Disk shows how much is free, and how much packages, build files, caches and Unity's import cache take. A folder says whether it can be made again, and whether its project has work that isn't committed or pushed.
- The disk's history lists when the disk filled up the most, what was gone again soon after, and which session worked in a folder while it grew.
- Search every file on the disk as you type, by name, kind, size, date and place: press ⌘K and write `kind:3d >100MB`, `.mp4 changed:7d` or `castle in:shop -backup`. The buttons below the field do the same. "Show on the map" leaves only these files and the folders they're in, sized by how much of them was found.
- `bloodwork files` does the same in the terminal.
- The search finds and orders names the way [uFuzzy](https://github.com/leeoniya/uFuzzy) does, for projects, folders, files and commands: `needle engine` also finds `needle-engine`, words can be in any order, and whole words come first. A misspelt word still finds similar names if nothing has it as you typed it. What's only about the same thing comes after the names. The list changes once for each letter you type, when everything for it is there. Of names that fit equally well, what you touched last comes first: a file you changed, or a project you committed to or worked in with an agent.
- Click the picture of a 3D model, PDF, video or Office document on the map to open it right there, with whatever Quick Look can show on your Mac. Turn the model, scroll or play, and press Escape to get back to the map (Mac only).
- Drag a file into another app: from the map, by its name at the top or in the details, or from the search results. Press ⌘O to open it in its usual app, and ⌘Y for Quick Look.
- Follow agent sessions while they work, all of them or the ones you pick: with L, the button at the top, the Sessions list or Jump to. You see where each one is, what it's doing, and when it's waiting for you. Moving the map stops the view from going along, and F or Follow takes it back.
- See which tools they use: every step is listed with how long it took and how many lines it changed. Each question is a block with what the agent said and the steps it led to. Point at a step to read all of it next to the list: its command, laid out and coloured, what that printed, and the file it's about, be it a picture, a 3D model, a PDF or text. Pictures an agent looked at are shown as they were then, also when the file is gone. Click it to open the file. Pictures that a command made are grouped below it. Click a question to go to where it starts, or its play button to replay from there. What runs now is bigger. On the map, lines that were added or removed fly out of the file, and a ring turns while a command runs.
- Subagents are one row each, with their steps, files, lines and what they're doing right now. Point at one to read its report, and click it to see its own steps, commands and files. That works for the subagents it started, too. Escape or its title takes you back.
- Web pages that agents read are listed with their address and the icon of the site. Bloodwork gets these icons from the sites themselves, once a month at most. "Load website icons" in the settings turns that off.
- An overview next to the steps shows all questions of a session at once: how long each took, which tools it used, and how many lines were added and removed. Point at one for details, or click or drag to go there.
- See what a command prints while it runs, when you follow one session: its last lines, how many tests passed and failed and which ones, how far it is, and the programs at work with their CPU and memory. Click it for more lines. Commands in the background are listed, too. What's printed can be read live for Claude Code on macOS, and for opencode. For other agents you see the programs and the logs they write.
- When a session you follow is done, the map stays with it and shows what it did: which projects it worked in, where code grew or shrank, the tools it used, its longest steps, and time and cost. A button shows the same while it works.
- See what a session took: how long it worked and waited for you, its tokens, what they cost at list prices, and how full its context is. Subagents are included. It's next to the replay, and in `bloodwork session`.
- See what was done for each question: next to the replay are the files, commands, searches, tests, time and cost of the round you're in, and what fills the context, such as tool results or answers.
- Click a live session, in the list or on the map, to follow only that one. The timeline below it goes back to its first question: drag it, or pick a round, and it plays from there. Live takes you back to now. `[` and `]` go from round to round.
- The menu lists the last three agent sessions, with the projects they worked in. Click one to see on the map where it is now.
- Find a session by what you remember of it: press ⌘K and write "the session where we converted the models". It looks at everything that was said, and at what questions and answers were about. Misspelt words are fine.
- Find sessions by meaning with a better language model: download EmbeddingGemma (334 MB) in the settings. It runs on this Mac, reads every question and its answer once, which takes a few minutes, and then puts the right session first much more often. `bloodwork find` uses it too.
- See which sessions contain keys, tokens or passwords: they have a key symbol in the Sessions list, and Keys shows only those. Click it to go to the place. Bloodwork knows the keys of 23 services, and finds random values in anything called a password, token or secret. It doesn't store or send them. In the terminal, use `bloodwork keys`.
- Sessions of opencode and pi, next to those of Claude Code and Codex. opencode has the same details: output while a command runs, changes, pictures, subagents, cost, and when it waits for a permission.
- Bloodwork in the terminal, for you and your agents: find sessions, projects and files, see where the space went, which sessions changed a file, what a session left on the disk, and what can be made again. Every command has `--json`, and none changes anything. See the README.
- See only the projects that some sessions worked in: pick one or several sessions in the list. It goes the other way too: pick a folder to get all sessions that worked in it. You can narrow them down to live ones or by age.
- Replay sessions in Projects too, not only in Disk.
- Replay how the disk filled up: with History in Disk mode or "How the disk filled up" in Jump to. The map shows how much each place grew or shrank so far, and the timeline how full the disk was.
- Replay sessions, commits of any number of repositories and disk growth together, in the order they happened. Press the layers button in a replay to add something or leave it out; the replay stays at the same moment. "Replay the last day" and "Replay the last week" in Jump to have all of it.
- Settings have their own window. Choose which disks and folders to measure, also several at once and external ones, and what the command line may do.
- Hide folders from the map with rules, such as `**/node_modules` or a folder's path. Hidden folders still count, so totals and growth agree with the disk. The window says how much is hidden, and the settings how much each rule hides.
- Connections that go the same way are bundled. Point at a tie to see what's in it.
- Bloodwork runs on Windows 11, on NTFS drives. Started as administrator it reads a drive with 1.4 million files in about a second, otherwise in about two. There's no download yet: see "Build it yourself" in the README.

### Improved

- Replays are easier to follow: the view moves steadily while you drag the timeline, trails are longer, and what changed stays lit for a while.
- Point at the diagram in the menu to see what changed at that time: the list below shows which places grew or shrank. Click to keep it there. The diagram has times and free space at its sides, and is easier to read.
- When a gigabyte or more comes at once, the menu says what it was within seconds: the program whose memory was moved to the disk, or the file that's being written and by whom.
- Less work in the background: folders that a build changes all the time are read less often, git is asked less while you work in another app, and with the window closed Bloodwork takes well under 1% of a processor core.
- The menu knows within minutes what filled the disk, instead of after up to three hours. Places outside of the scanned folder, such as caches and temporary files, are read once, and then only where something changed.
- Starting takes much less work: git is only asked about projects in which something changed since the last time, and about submodules.
- A right click selects what it's on, and its menu has icons again on macOS 27.
- A folder with very many files or folders no longer ends at "210 more": zoom in or click, and the cell opens.
- Pictures, videos and 3D models fill their cell, and show up from further away.
- Files that are seen as a whole no longer show patterns that aren't there.
- Edit files of up to 16 MB, instead of 1 MB. When a file can't be edited, it says why.
- Buttons have icons, and say what they do and their key when you point at them.
- Panels over the map blur it more, and what was written behind them is gone while they're open.
- Older Codex sessions, which Codex compresses, are included.
- What agents do is said in words more often, for commands, scripts and the tools of MCP servers, and test runs show how many passed and failed.
- Files that agents change in the terminal are recognized more often, also when a command sets variables or commits right away. Commands show the files they're about, not the names of variables.
- Keys and tokens are hidden in what Bloodwork shows of a session.
- Sessions are listed by the title their agent gave them, or by yours, instead of their first question. All of them are read once more for that after the update.

### Fixed

- The menu shows what grew right away when the disk fills up quickly. It could stay empty for many minutes, because every folder was measured first.
- Caches, temporary folders and apps are no longer measured from scratch at every start, only where something changed. While they are measured the first time, the menu says how far it is.
- When a lot changes at once and macOS can't deliver all of it, Bloodwork takes the rest from the change log of macOS. Before, it read every folder again.
- A folder that takes the place of another one with the same name is noticed. Builds, updates and package managers do this often, and Bloodwork went on showing the size and contents of the old one. After the update, all folders are read once more in the background.
- Quitting Bloodwork while it was still catching up could make it miss changes for good.
- An index that was damaged, for example by a power cut, is noticed and read again instead of showing wrong sizes.
- Folders that couldn't be read are tried again at every start, so they show up once you give access to them.
- Files that were left behind when Bloodwork was stopped while saving are deleted at the next start.
- Files that are only in a cloud, such as iCloud or Google Drive, are never downloaded.
- When macOS keeps folders of the disk to itself, there's a button to give Bloodwork Full Disk Access. Until then macOS asks for folders one by one.
- Projects with more than 60,000 files show all of them.
- Changes are noticed when someone commits in a submodule.
- Bloodwork no longer keeps asking git about repositories with Git LFS in which nothing changed. With two of them, that took a sixth of a processor core for as long as the window was visible.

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
