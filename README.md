# TwinCheck

Fast desktop duplicate file checker written in C with a Tauri v2 UI. Compare **ZIP vs Folder**, **Folder vs Folder**, or **ZIP vs ZIP** without extracting archives.

## Project Structure

- `engine/` Zero-dependency C99 engine (`twincheck.c`, `Makefile`) with ZIP64 central-directory reader and IEEE CRC32 hashing
- `ui/` Tauri v2 desktop app (`dist/index.html`, `src-tauri/`)

## Features

- Reads 47 GB+ ZIP archives in under a second (no extraction required)
- Compare multiple sources in parallel (each compare runs in its own `twincheck` process)
- Side-by-side duplicate table with checkboxes, hover delete buttons, bulk delete, and confirmation prompt
- Sortable columns (`Source`, `Compare`, `Size`, `CRC32`), Swap button, live search/filter, and CSV/JSON export
- Native file/folder pickers on macOS and Windows
- Follows OS light/dark theme and native accent color (`AccentColor`), with manual System / Light / Dark override
- Settings view (`Cmd+,` on macOS, `Ctrl+,` on Windows/Linux, `Esc` to close)
- Zoom support (`Cmd`/`Ctrl` + `+`, `-`, `0`)

## Download (Windows & Linux)

Grab the latest installers (`.msi`, `-setup.exe`, `.deb`, `.AppImage`, `.rpm`) or standalone CLI (`twincheck-cli.exe`, `twincheck`) from the [Releases](https://github.com/starfreck/twincheck/releases) page. Releases are versioned as `YYYY.MM.DD-N`.

## CLI Usage

```bash
# ZIP vs Folder
twincheck --a "F:\Photos.zip" --b "F:\Photos"

# Folder vs Folder
twincheck --a "F:\Folder1" --b "F:\Folder2"

# ZIP vs ZIP
twincheck --a "F:\Archive1.zip" --b "F:\Archive2.zip"

# JSON output
twincheck --a "F:\Photos.zip" --b "F:\Photos" --json > duplicates.json
```

## Build from Source

### Engine (C)

```bash
# macOS / Linux
cd engine
make

# Windows (MSVC)
cd engine
cl /O2 twincheck.c /Fe:twincheck.exe
```

### Desktop App (Tauri v2)

```bash
cd ui
npm install
mkdir -p src-tauri/bin
cp ../engine/twincheck src-tauri/bin/twincheck   # use twincheck.exe on Windows
cd src-tauri
cargo build --release
```

## Notes

- ZIP entries are matched by uncompressed size and CRC32 from the archive central directory.
- Duplicate entries inside a ZIP archive are read-only and cannot be deleted directly.
- File deletion is permanent (confirmation dialog shown before removing any file).
