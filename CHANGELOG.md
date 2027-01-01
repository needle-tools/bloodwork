# Changelog

## Unreleased

### Added

- Added two new layouts for the projects and disk maps: a treemap, where the area of each rectangle is its exact size on disk, and a dense layout with room for more names. Project clusters stay together in every layout.
- Added a slider for how many connections between projects are visible, from none to all. With a project selected, it sets how many levels of dependencies you see.
- Hover a connection to get a button for each of its two projects, right along the line. Click one to go there, or click the connection to see where the dependency is declared.
- See which skills an agent loaded: each one is a step of its own, and the details of a session list all of them.

### Improved

- Sessions now have the icon of their agent everywhere: on the map, in lists, in search and in the menu bar.
- Connections between projects are now hidden until you select a project. Show more of them with the new slider in the layout panel.
- Subagents at work now have their name on the map, and their marks are easier to see. Click one to see its steps.
- Sessions below the map now show how many of their subagents are at work.
- Replays now mark the changes made by subagents.
- Reports from subagents and workflows now have readable titles.
- The map now stays put while you look at it: when files or projects change, what you selected or zoomed into keeps its place on screen.
- The first scan of a whole disk now shows its percentage and the remaining time.
- Images now fill their cell in the treemap layout.
- Connections now end right at the edge of a project, no matter how far you zoom in.
- Files without a preview now only show their name and size.

### Fixed

- Fixed subagents missing from the map when their files aren't on it. They now show up next to the session that started them.
- Fixed freezes of several seconds while following sessions during large builds or installs.
- Fixed short freezes while Bloodwork searched or updated its index in the background.
- Fixed clicks on connections and cells getting lost when the pointer moved slightly during the click.
- Fixed the whole map blurring for a moment when a project changed.
- Fixed all projects being read again at launch when one of them had been moved or deleted.
- Fixed short pieces of hidden connections staying visible.

## 1.4.1 – 2026-12-30 – A better file viewer

### Added

- Select and copy text in the file viewer: drag, double-click a word, triple-click a line, or press ⌘A.
- Long lines now wrap in the file viewer. A new button in its header turns that off.

### Improved

- The file viewer now shows your files in folders, with an icon for each type of file. Search results have these icons as well.
- The arrow keys now move through folders as well as files in the file viewer. The right arrow opens a folder, and the left arrow closes it.
- The file viewer now follows a file that's moved or renamed.
- When a file can't be shown or saved, Bloodwork now says why: for example because it was deleted, or because the disk is full.
- New, moved and deleted projects now show up on the map right away, without a restart. What you have open stays open meanwhile.

### Fixed

- Fixed old lines showing through the text for a moment while scrolling in the file viewer.
- Fixed the file viewer opening the wrong file after files were added to a project or deleted from it. Its list now shows such changes right away.
- Fixed search results opening the wrong file for the same reason.
- Fixed searches with very many matches sometimes showing different files each time.
- Fixed dependencies between projects only updating after a restart.
- Fixed the project list and search showing the size a project had at launch.
- Fixed the file list looking empty when it got shorter.
- Fixed deleted files staying in a project's file list until the next commit.

## 1.4.0 – 2026-12-30 – Your own views

### Added

- Your own views, right next to Projects and Disk! Make one for your work repositories, your Downloads folder, or anything else. The map, sessions, replays and search then stay within their folders. Add one under Settings > Views, or right-click a folder and pick "Save as View".
- See how long tools ran in every round, subagent and session, next to the total time and by kind of tool.
- Subagents now have an overview and a summary of their own, and the map goes to where they work. The names at the top lead back out.
- Added ⌘3 to ⌘9 to switch between your views.
- Choose how much of a session you see, with the new Detail button below the map: only your questions and the final answers, which tools were used, a line for what was done in between, every step, or every step with all its files.
- The filters now work for the disk, too: show only 3D files, videos, or whatever is big or new.
- The overview of a session now has a time ruler, so you can see what happened minutes, hours or days ago.
- When a command works with several files, the map now shows all of them, tied to the step. That works for live sessions and in replays.
- The map now shows the files that a command finds or complains about, such as search results, compiler errors, test files and what git changed. Each one is tied to the step, live and in replays.
- A folder now has light going around its edge while a command, test or build runs there, also for subagents and in the background. It fills up when the progress is known, and turns green or red at the end.
- Files that an agent changed now stay lit until they're committed.
- Folders light up while a running command writes to them.
- Search only projects, sessions, files or folders with the new buttons below the search field, or with `kind:project` and `kind:session`. Click a heading such as "412 files" to list all of them.
- The app icon in the Dock and in the Windows taskbar now shows how the disk is while Bloodwork runs, with the same cells as the menu bar icon.

### Improved

- Commands that name no file now show up in the folder they ran in, and files that a script works on show up as well.
- Bloodwork now writes far less to the disk, both right after the start and while agents are at work.
- Bloodwork now needs about half the memory, and far less space on your disk.
- Bloodwork now has less to catch up on when you open it again.
- The buttons above the map now share one row with the buttons of the window, so lists and panels have more room.
- The folders of the disk now lie side by side and use the whole window. Before, one big cell was around all of them.
- The buttons above the map are now evenly spaced, with icons of the same size, and Sessions has a label.
- Sessions now show up in the search by their title, ranked with everything else by how well they match.
- A session you pick in the search now opens with all its steps, at the place that was found.
- The panel beside a replayed session now shows which tools it used, how often, and for how long tools ran. Click a project there to go to it.
- The map now goes to all the files a command works with, as soon as it starts. That includes test runs, scripts and commands with several parts.
- Double-click the header to zoom the window, and drag it to the edge of the screen to tile it (macOS).
- Switching between Projects and Disk now works like refocusing a microscope: the map blurs, changes while it's out of focus, and sharpens again.
- Links in agent messages are now clickable. Web addresses open in your browser, files open on the map.
- Replays now show folders outside of your projects, such as those for temporary files, as cells of their own beside the project they were used for, with their names and files.
- When a replay changes sides quickly, there's now a drop at each place where work happens instead of one that rushes back and forth. Drops that touch flow together.
- The view now rises, crosses over and comes down again when it goes far, and sets off and stops gently, also when it turns around on the way.
- Builds have a new icon: a hammer that's easier to recognize.
- Agent messages in the list of steps now show bold words, code, numbered lists and quotes.
- Running steps in a followed session now look like finished ones, and sit right below your last question.
- Point at a subagent to see everything it did, live while it runs. Its card has the same list and overview as the session, and you can scroll it and point at single steps.
- The agent's last message now stays in sight above the running steps when you scroll up.

### Fixed

- Fixed crashes when pointing at steps, when projects come or go while a session is open, and with emoji or other special characters in messages.
- Fixed the card of a subagent's overview opening in the wrong place.
- Fixed missing colours in the code on cards, mostly those of subagents.
- Fixed words in agent messages overlapping the code after them, or getting cut off at the end of a line (macOS).
- Fixed subagents at work showing up twice, in the list of steps and below it.
- Fixed rounds, subagents and session summaries counting only one file when a command changed several.
- Fixed long Codex commands showing up as two steps, and Codex sessions still saying "Reading" while a command runs.
- Fixed files that a command moved, removed or changed in place showing up as only read.
- Fixed search patterns with a slash showing up as files.
- Fixed short freezes while files change outside of projects, and while following a session with thousands of steps.
- Fixed clicks between the buttons above the map reaching the map behind an open panel (Windows).
- Fixed Bloodwork staying at "Catching up", and keeping the processor busy, while programs write a lot of files (macOS).
- Fixed Bloodwork reading the same changes again at the next start when it was quit while busy.
- Fixed Bloodwork reading the whole disk again at every start when some folders can't be read, such as those of Mail or Chrome without Full Disk Access.
- Fixed the camera flying past the projects when starting to follow live sessions.
- Fixed wide tables in agent messages losing their columns.
- Fixed the list of steps jumping while you read further up, when a running command prints more.
- Fixed the window freezing when opening or coming back to a long session, and while the index is saved.
- Fixed pictures missing from the card of a step when they were still being made as the card opened.
- Fixed blurry pictures on the cards of steps.
- Fixed commands that write an archive or a picture showing its bytes as their output.
- Fixed made-up progress for commands that write such files.
- Fixed blurred projects and lines in the background reacting to the pointer.
- Fixed a project going out of focus in a replay while the session works on files outside of it.
- Fixed names on the map staying sharp behind panels.
- Fixed the text of panels showing through the card at the pointer and through tooltips.
- Fixed the processor use of running programs looking like progress above 100%: it's now shown in cores.
- Fixed wrong totals for running tests, for example when a command starts several test runs, leaves tests out or prints a lot at once.
- Fixed the menu bar icon staying mostly grey on a nearly full disk: below 20 GB all its dots are filled, and they turn red one after another until all are red below 1 GB.
- Fixed a crash when starting to follow sessions again.
- Fixed the window freezing for seconds when the map changes to only a few projects, for example in a replay.
- Fixed the window freezing shortly after the start.
- Fixed the window freezing while Bloodwork catches up on what changed while it was closed.
- Fixed small projects missing from the map when there are very many.
- Fixed unsaved text getting lost without a word when the disk is full: the editor now says so, and saves it as soon as there's room.
- Fixed typing in the search lagging while files and sessions are searched.
- Fixed older Codex sessions opening without their steps.
- Fixed edits in older Codex sessions being listed and counted twice.
- Fixed the estimated context of older Codex sessions ignoring some of the summaries.
- Fixed the panels zooming or moving the map instead of scrolling.
- Fixed the map standing still while a followed Codex session runs commands with several parts.
- Fixed the menu bar listing folders as grown by terabytes after the map got another folder, and counting folders such as Library twice.
- Fixed raw transcript text covering the map in a replayed session.

## 1.3.0 – 2026-12-28 – Live cells

### Added

- Watch your coding agents work, live on the map! Press L to follow every session of Claude Code, Codex, opencode and pi: where each one is, what it's doing, and when it's waiting for you.
- Click a session to follow only that one, with a list of every step. Point at a step to read the command, its output, and the code, picture or 3D model it's about.
- See what a command prints while it runs, with passed and failed tests. Live output works for Claude Code on macOS and for opencode.
- See which programs a session is running, with their CPU and memory.
- Go back in a live session: drag its timeline or pick a question to replay from there. Live brings you back to now.
- Open a subagent to see its own steps, files and report, and the subagents it started.
- Added an overview next to the steps, with the time, tools and changed lines of every question at a glance.
- Added a summary on the map when a session is done: the projects it worked in, where code grew or shrank, and its longest steps.
- See the time, tokens, cost at list prices and context use of a session.
- Catch up on what your agents did: pick Today, Week or Month in the Sessions list to see which projects changed and what isn't committed yet.
- See who changed a file: its details list the sessions and commits.
- Pick a folder to find all sessions that worked in it, or pick sessions to see only their projects.
- Replay sessions, commits of several repositories and disk growth together, in the order they happened. The layers button in a replay adds or removes them.
- Replay how your disk filled up with History in Disk mode: what grew, when, and which session was working there.
- Search every file on your disk as you type, by name, kind, size, date and place. Press ⌘K and try `kind:3d >100MB`, `.mp4 changed:7d` or `castle in:shop -backup`.
- "Show on the map" turns a search into a map of only the matching files and their folders.
- Find space when the disk is full: packages, build files, caches and Unity's import cache are marked as "can be made again". Folders also show whether their project has uncommitted or unpushed work.
- Turn 3D models, scroll PDFs and play videos right on the map with Quick Look. Click the picture to start, press Escape to get back (macOS).
- Drag files from Bloodwork into any other app.
- Open files in their usual app with ⌘O, or in Quick Look with ⌘Y.
- Find a session by what you remember of it, such as "the session where we converted the models". Download EmbeddingGemma in the settings for even better results; it runs on your computer.
- Find API keys, tokens and passwords that ended up in your sessions. Bloodwork doesn't store them or send them anywhere.
- Map several disks and folders at once, including external disks.
- Added a settings window.
- Hide folders from the map with rules such as `**/node_modules`. Totals still include them, so they match your disk.
- Dependencies that go the same way are now bundled, which keeps big maps readable. Point at a tie to see what's inside.
- Web pages your agents read are listed with their site's icon. "Load website icons" in the settings turns this off.
- The menu lists your last three agent sessions. Click one to see where it is now.
- Added terminal commands for you and your agents: find sessions, projects and files, or see where the space went. Every command is read-only and has `--json`.
- Bloodwork now runs on Windows 11 with NTFS drives. Build it from source for now, as described in the README.

### Improved

- Search is more forgiving: `needle engine` finds `needle-engine`, words can be in any order, and typos still find similar names. Among equal matches, recently changed files come first.
- Point at the diagram in the menu to see what grew or shrank at that moment.
- When a lot of space disappears at once, the menu names the program or file behind it within seconds.
- Reduced work at startup and in the background: Bloodwork only reads what changed.
- Replays are easier to follow, with a steadier camera, longer trails and changes that stay lit.
- Session replays now work in Projects as well as in Disk.
- Folders with very many files open up completely: zoom in or click "more".
- Pictures, videos and 3D models fill their cells, and appear from further away.
- Edit files of up to 16 MB, previously 1 MB.
- Right-click opens the menu for the item under the pointer.
- Buttons have icons and tooltips with their shortcuts.
- More commands, scripts and MCP tools are described in plain words.
- Sessions are listed by title.
- Compressed Codex sessions are now included.
- Keys and tokens are masked wherever Bloodwork shows a session.
- Added a button to give Bloodwork Full Disk Access when macOS blocks folders.

### Fixed

- Fixed black dots on some Macs, such as those with an M5, so cells render cleanly at every zoom level.
- Fixed folder sizes after a folder was replaced by another with the same name, as builds and package managers do. Bloodwork reads all folders once more after the update.
- Changes are picked up reliably when Bloodwork quits while catching up, or when macOS reports very many at once.
- Bloodwork recovers by itself when its index is damaged, for example by a power cut.
- Files that are only in iCloud, Google Drive or another cloud stay there and aren't downloaded.
- Projects show all of their files, however many there are.
- Fixed false patterns in files seen from far away.
- Commits made inside submodules now show up on the map.
- Fixed repeated git checks in repositories that use Git LFS.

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
