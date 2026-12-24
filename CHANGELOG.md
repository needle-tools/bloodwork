# Changelog

## 1.0.1 – Unreleased – In the Dock

### Improved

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
