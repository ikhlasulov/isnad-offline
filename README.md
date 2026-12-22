<p align="center">
  <img src="README/logo.png" alt="Isnad" width="160"/>
</p>

<h1 align="center">Isnad</h1>

<p align="center">
  Offline reader of hadith collections for Windows XP SP3 and later.<br>
  Native Win32 / Common Controls v6 · C++17 · 32-bit · static build.
</p>

<p align="center">
  <a href="LICENSE"><img src="https://img.shields.io/badge/License-GPLv3-blue.svg" alt="License: GPL v3"/></a>
  <a href="https://www.windows.com/"><img src="https://img.shields.io/badge/Windows-XP%2B-0078D6?logo=windows&amp;logoColor=white" alt="Windows XP+"/></a>
  <a href="https://en.cppreference.com/w/cpp/17"><img src="https://img.shields.io/badge/C%2B%2B-17-00599C?logo=c%2B%2B&amp;logoColor=white" alt="C++17"/></a>
  <a href="https://learn.microsoft.com/windows/win32/api/_winmsg/"><img src="https://img.shields.io/badge/UI-Win32%20%2F%20Common%20Controls-6E6E6E" alt="Win32"/></a>
  <a href="https://github.com/ikhlasulov/isnad-offline/releases"><img src="https://img.shields.io/github/v/release/ikhlasulov/isnad-offline?label=release" alt="Latest release"/></a>
</p>

<p align="center">
  <a href="README.md">English</a> · <a href="README.ru.md">Русский</a>
</p>

## Overview

**Isnad** is a free, native Windows application for reading hadith
collections offline. Nine collections — 15,753 hadiths in 864 sections — are
embedded in the executable in Arabic and Russian: Аль-Арба‘уна ан-Нававиййа,
Рийад ас-салихин, Сахих аль-Бухари, Сахих Муслим, Сунан Аби Дауд, Сунан
ат-Тирмизи, Сунан ан-Насаи, Сунан Ибн Маджах and Сильсиля аль-ахадис
ас-сахиха. The data comes from <https://isnad.link/>.

The interface uses only standard system controls of the Windows XP–11 era and
follows the system theme, colours and fonts. Arabic text is rendered with the
system `Tahoma` font; no custom or embedded fonts are used. The application
works without a network connection and does not collect any data.

<p align="center">
  <img src="README/main.png" alt="Isnad — reading view" width="900"/>
</p>

## Features

- **9 collections / 15,753 hadiths / 864 sections** embedded as
  zlib-compressed `RCDATA` resources; no external data files or network
  access.
- **Lazy loading**: only collection and section metadata is read at startup.
  Every section is split into 20-hadith chunks: opening a section loads only
  its first chunk, and further chunks are appended on demand as you scroll.
  Only the current section is kept in memory, so the application opens
  quickly and uses far less memory than loading a whole collection.
- **Reading layers**: Arabic and Russian can be enabled independently in any
  combination; at least one layer always stays on. Arabic size 18–40 pt,
  Russian size 9–16 pt.
- **Interface language**: Russian (default) or English, selected in
  `Вид → Настройки…` / `View → Settings…`. Menus, tabs, dialogs, status bar,
  column headers, placeholders and messages are translated and update
  dynamically without restarting. The window title and About dialog use the
  localized brand name (`Иснад` / `Isnad`).
- **Section tree**: sections are shown as a hierarchical `SysTreeView32`
  built from `SectionInfo.depth` (full titles, no forced clipping, with
  horizontal scrolling when needed), including empty sections; the filter
  rebuilds the tree keeping matches and their ancestors. The section header
  shows a short meta line, navigation buttons have fixed equal width, and the
  hadith title is shown in Arabic and Russian.
- **Arabic layout**: the reader wraps Arabic lines itself and keeps uniform
  line spacing on resize.
- **Quranic signs and salawat**: unsupported signs are replaced with readable
  equivalents; the salawat sign is shown as «мир ему и благословение Аллаха»
  in Russian and «صلى الله عليه وسلم» in Arabic.
- **Navigation sidebar**: book selector, `Разделы` heading, section filter by
  number or name with a live `Показано: N из M` counter and the section tree;
  previous/next section commands are duplicated in the `Сборник` menu, and
  quick hadith jump lives in `Правка → Перейти к хадису…` (`Ctrl+G`).
- **Search** across Russian, Arabic or both languages and across all books:
  case-insensitive Russian search with `ё` = `е`; Arabic search ignores
  diacritics, tatweel, alef/yeh/teh-marbuta variants and Arabic-Indic digits.
  Multiple words are combined with AND in any order. Snippets show the match
  in `«…»`; opening a result goes to the hadith in the reader and highlights
  the query words using system highlight colours. Before the first search the
  results area shows a hint and a standard `SysLink` with three example
  queries; the result count is shown only in the status bar.
- **Go to hadith** (`Ctrl+G`) with book list and hadith range validation.
- **Settings** (including interface language) and the last reading position
  are saved atomically to `%APPDATA%\Isnad\settings.json`. The environment
  variable `ISNAD_OFFLINE_DATA_DIR` overrides the directory for portable or
  test runs.
- **About collections** dialog with descriptions of all nine books.
- **Native interface**: menu, `SysTabControl32` on the dialog face colour,
  `SysTreeView32`, `SysListView32`, `SysLink`, RichEdit, status bar and
  resource dialogs (including a read-only `EDIT` in “About collections”).
  System colours, system font and system theme are used; there are no button
  bars under the menu, no white page panels, no custom drawing, owner-draw
  controls or HTML/WebView engine.
- **Privacy**: no telemetry, no account and no network access.

## Screenshots

| Reading | Search |
|---|---|
| ![Reading](README/main.png) | ![Search](README/search.png) |

| Highlight | Settings |
|---|---|
| ![Highlight](README/highlight.png) | ![Settings](README/settings.png) |

| Go to hadith | About collections |
|---|---|
| ![Go to hadith](README/goto.png) | ![About collections](README/about-books.png) |

## Installation

### Installer

Download `Isnad-1.0.14-setup.exe` from
[Releases](https://github.com/ikhlasulov/isnad-offline/releases) and run it.
The standard wizard installs the application for all users:

- on 64-bit Windows — to `C:\Program Files (x86)\Isnad`;
- on 32-bit Windows — to `C:\Program Files\Isnad`.

A Start Menu shortcut is created; a desktop shortcut is optional. The
installation folder contains `Isnad.exe` and the standard uninstaller
(`unins000.exe` / `unins000.dat`). The application can be removed later from
«Add or Remove Programs» / «Programs and Features».

### Portable archive

Download `Isnad-1.0.14-win32.zip` from
[Releases](https://github.com/ikhlasulov/isnad-offline/releases), extract it to
any folder and run `Isnad.exe`:

```text
Isnad-1.0.14-win32\
  Isnad.exe
  LICENSE
  THIRD_PARTY.md
```

The executable is statically linked with the MinGW runtime and needs no
additional runtime libraries on Windows XP or later (32-bit and 64-bit
Windows).

Settings are stored in `%APPDATA%\Isnad`. Override the folder with the
`ISNAD_OFFLINE_DATA_DIR` environment variable.

## Keyboard shortcuts

| Key | Action |
|---|---|
| `Ctrl+G` | Go to hadith |
| `Ctrl+F` | Show the Search tab and focus the query field |
| `F1` | About the program |
| `Tab` / `Shift+Tab` | Move focus between controls |
| `Enter` | In the query field: start search; in the section filter: open the first match; in the results list: open the selected result; on a `SysLink` example: run that example search |
| Double-click | Open a search result or a section |

## Building from source

Requirements: MinGW-w64 (`i686-w64-mingw32-g++`, `i686-w64-mingw32-gcc`,
`i686-w64-mingw32-windres`), GNU Make, Python 3 for the data tools, and
optionally Wine with `xvfb-run` and `xdotool` for the GUI smoke test.

```bash
git clone https://github.com/ikhlasulov/isnad-offline.git
cd isnad-offline

# Data tools are only needed when regenerating the embedded resources.
python3 tools/fetch_data.py
python3 tools/build_data.py
python3 tools/pack_data.py

./build.sh
```

`build.sh` produces:

```text
dist/Isnad.exe          — 32-bit GUI application
build/test_isnad.exe    — core test runner
```

The installer is built with Inno Setup 5.5.9 Unicode (Windows XP+ compatible)
from `installer/Isnad.iss`:

```text
ISCC.exe installer\Isnad.iss
```

It produces `dist/Isnad-1.0.14-setup.exe`.

## Testing

```bash
make test
(cd build && wine test_isnad.exe)
./test-wine.sh
```

Expected result: `48019 passed, 0 failed`. `./test-wine.sh` also launches the
application in Wine/Xvfb (with the classic Wine appearance: winecfg → Desktop
Integration → No Theme) and writes `tests/out/` screenshots: reading, section
tree filter, search empty state, search results, no results, highlight,
settings, go-to, about collections and about.

## Data

- `%APPDATA%\Isnad\settings.json` — reading layers, font sizes, interface
  language (`language`: `ru`/`en`), translation language
  (`content_language`: `ru`/`en`), the last reading position and the active
  tab. Unknown or invalid values fall back to `ru`.
- `ISNAD_OFFLINE_DATA_DIR` — optional override for portable or test runs.
- Files are written atomically: a temporary file, `FlushFileBuffers`, then
  `MoveFileEx(MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)`.

The texts are embedded in the executable; the application never modifies them
and never reads another application's settings. Hadith content is not
translated by the UI language: Russian remains the fallback translation, and
additional language variants can be supplied in the data model as language
mappings (`russian` is parsed as `ru`, `english` as `en`, plus `titles`,
`descriptions` and `translations` objects keyed by language code or name)
with automatic fallback to Russian. Lazy section chunks preserve these extra
fields; search packs currently index Russian and Arabic.

## Project structure

```text
src/
  main.cpp           entry point, single-instance mutex, RichEdit loading
  mainwindow.*       Win32 main window, reader, navigation and search UI
  dialogs.*          resource dialogs
  render.*           document construction, Arabic wrapping and sanitizer
  hadith.*           embedded book/section/hadith loading
  search.*           Russian and Arabic search index and query matching
  settings.*         settings.json
  localize.*         Russian/English UI localization helpers
  json.*             minimal JSON parser/serializer
  util.*             UTF-8/UTF-16, paths, atomic file writing
  app.rc, app.manifest, resource.h
  third_party/miniz/ zlib-compatible decompressor
data/                normalized books, sections and reports
build/gen/           generated resource ids and compressed resources
tests/               test_isnad.cpp, test-wine.sh
installer/           Inno Setup script for the Windows installer
README/              logo and interface screenshots
tools/               downloader, data builder, resource packer
```

## Credits

- **Hadith texts and translations**: [isnad.link](https://isnad.link/) — nine
  collections with Arabic originals and Russian translations. The texts belong
  to their respective authors and publishers.
- **Compression**: [miniz](https://github.com/richgel999/miniz) 3.0.2
  (MIT).
- **Application icon**: original artwork supplied for the project.
- **Interface**: Windows system controls, system fonts and the system theme.

See [THIRD_PARTY.md](THIRD_PARTY.md) for details.

## License

Copyright (C) 2026 Ikhlasulov.

Isnad is free software: you can redistribute it and/or modify it
under the terms of the **GNU General Public License, version 3 or later**.
See [LICENSE](LICENSE) for the full text. Third-party components are described
in [THIRD_PARTY.md](THIRD_PARTY.md).

## Author

**Ikhlasulov** — [github.com/ikhlasulov](https://github.com/ikhlasulov)

Bug reports and contributions are welcome.
