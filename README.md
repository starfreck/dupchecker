# TwinCheck

Fast desktop duplicate file checker written in C with a Tauri v2 UI. Compare **ZIP vs Folder**, **Folder vs Folder**, or **ZIP vs ZIP** without extracting archives.

## Features

- Zero-dependency C99 engine with ZIP64 central-directory reader and IEEE CRC32 hashing
- Reads 47 GB+ ZIP archives in under a second (no extraction required)
- Compare multiple sources in parallel (each compare runs in its own `dupcheck` process)
- Side-by-side duplicate table with checkboxes, single-row delete, bulk delete, and confirmation prompt
- Live search/filter by path or CRC32, plus CSV and JSON export
- Native file/folder pickers on macOS and Windows
- Follows OS light/dark theme and native accent color (`AccentColor`), with manual System / Light / Dark override
- Settings view (`Cmd+,` on macOS, `Ctrl+,` on Windows/Linux, `Esc` to close)
- Zoom support (`Cmd`/`Ctrl` + `+`, `-`, `0`)

## Download (Windows)

Grab the latest `.msi` or `.exe` installer (or standalone `dupcheck.exe`) from the [Releases](https://github.com/starfreck/dupchecker/releases) page. Releases are versioned as `YYYY.MM.DD-N`.

## CLI Usage

```bash
# ZIP vs Folder
dupcheck --a "F:\Photos.zip" --b "F:\Photos"

# Folder vs Folder
dupcheck --a "F:\Folder1" --b "F:\Folder2"

# ZIP vs ZIP
dupcheck --a "F:\Archive1.zip" --b "F:\Archive2.zip"

# JSON output
dupcheck --a "F:\Photos.zip" --b "F:\Photos" --json > duplicates.json
```

## Build from Source

### C Engine

```bash
# macOS / Linux
cd c
make

# Windows (MSVC)
cd c
cl /O2 dupcheck.c /Fe:dupcheck.exe
```

### Desktop App (Tauri v2)

```bash
cd ui
npm install
mkdir -p src-tauri/bin
cp ../c/dupcheck src-tauri/bin/dupcheck   # use dupcheck.exe on Windows
cd src-tauri
cargo build --release
```

## Notes

- ZIP entries are matched by uncompressed size and CRC32 from the archive central directory.
- Duplicate entries inside a ZIP archive are read-only and cannot be deleted directly.
- File deletion is permanent (confirmation dialog shown before removing any file).
