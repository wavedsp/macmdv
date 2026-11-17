# MacMDV

MD File Viewer for macOS - a fast, read-only Markdown viewer.

MacMDV is the macOS port of **WinMDV**. It keeps WinMDV's renderer, its
behaviour and its look, and swaps the Win32 window code for Cocoa. Like
WinMDV it does one thing: shows Markdown files quickly, in tabs, with a
table of contents, and reloads them when they change on disk. It never
writes to a document.

## Features

- CommonMark and GitHub extensions (tables, task lists, strikethrough,
  autolinks) through MD4C, rendered natively - no web view, no JavaScript.
  Raw HTML is shown as text, never run.
- **Inline pictures**: local PNG, JPEG, GIF, BMP, WebP, TIFF and ICO files (up
  to 32 MB, decoded by `NSImage`) are drawn in the text at their own size
  scaled by the text size, shrunk to fit the reader width or their table column.
  Clicking a picture opens it in the default image viewer. Remote URLs and
  missing files stay `[Image: alt]` links.
- **YAML front matter** (`---` at the very top) is shown as a highlighted
  code block instead of a rule and a heading, and is left out of the
  contents.
- **Syntax highlighting** in fenced code blocks with a language: C/C++, C#,
  Java/Kotlin, JavaScript/TypeScript, JSON, Python, PowerShell, shell, batch,
  Rust, Go, Swift, SQL, YAML, INI/TOML, XML/HTML, CSS, CMake, Lua, Ruby, PHP
  and diff; other code stays plain.
- **Emoji shortcodes** such as `:rocket:` and `:tada:` (the common GitHub
  set) outside code.
- **Help** (⌘?, F1 or the Help button) opens a scrollable guide to reading,
  the toolbar, the tab menu, the text size and every shortcut key, in the
  current theme; MacMDV > About MacMDV shows the version
- **Print or save as PDF** (⌘P or the Print button) through the system print
  panel; the paper always gets Ayu Light at 100 % with the file name and page
  number at the foot of each page.
- **Contents** sidebar listing the headings (up to 2000), nested by level.
  Click an entry to jump to it; the entry for the section you are reading is
  highlighted as you scroll. Folded entries are remembered per file. The
  sidebar is resizable with the mouse or, when focused, the arrow keys.
- **Tabs**: up to 20 files in at most two rows of ten. Every tab shows its
  file name, cut with an ellipsis when needed; hover for the full path.
  Opening a 21st file - from the Open panel, the Finder, a drop,
  `open -a MacMDV` or a link - shows a warning listing what was not opened.
  Nothing is ever dropped silently.
- **Tab menu**: right-click (or Control-click) a tab for Copy File Name,
  Copy Full Path (to the clipboard; the status line confirms), Show in
  Finder, Reload and Close.
- **Links**: `#heading` scrolls within the document, a relative `.md` link
  opens in a new tab (and follows its own `#fragment`), `http`, `https` and
  `mailto` go to the default browser or mail app, a linked picture opens in
  the default viewer. Anything else is ignored.
- **Auto reload**: the shown file is checked once a second and reloaded when
  it changes; the reading position is kept. A file that failed to load is
  retried, as WinMDV does.
- **Encodings**: UTF-8 with or without BOM, UTF-16 LE/BE with BOM, otherwise
  Windows-1252. Files above 64 MB are refused.
- **Themes**: Ayu Dark and Ayu Light (MarkText's palettes), switched with the
  toolbar button or ⌘T and remembered.
- **Find** with the standard macOS find bar (⌘F, ⌘G, ⇧⌘G, also F3).
- **Text size**: one size, 50 % to 250 % in 10 % steps, for body text,
  headings, code, tables and the contents sidebar: drag the slider at the
  right of the status line, click its small or large "A", or use ⌘+ / ⌘−,
  ⌘ + wheel or the wheel over the slider; click the percentage or press ⌘0
  for 100 %. The reading position is kept when the size changes.
- Edit Externally (⌘E), drag and drop of files. If the editor cannot be
  started, the reason is shown in the status line. The reader shows a
  caret, placed by a click or a find; the editor opens at that line (or at
  the first line shown when the caret is scrolled away), as WinMDV does with
  Notepad. Xcode is told the line through its `xed` tool, Sublime Text and
  CotEditor through `subl` and `cot`, VS Code, BBEdit, TextMate and MacVim
  through their URL schemes. TextEdit takes no line, so MacMDV moves its
  caret through the Accessibility API; that needs MacMDV allowed under
  System Settings > Privacy & Security > Accessibility (asked once a run,
  and needed again after a rebuild changes the signature). Other editors
  open at the top.
- **Hover feedback**: toolbar buttons (with an accent underline), tabs, tab
  close boxes and the text-size "A" / "A" / percentage light up under the
  pointer and show a hand cursor; Edit, Reload and Print are drawn muted
  while no file is open.
- The session - tabs, active tab, reading positions, folded contents, theme,
  text size, sidebar width and visibility, window frame - is saved in
  `~/Library/Application Support/MacMDV/settings.ini`, the same keys WinMDV
  keeps in `%USERPROFILE%\.winmdv\settings.ini`.

## Keyboard

| Keys | Action |
| --- | --- |
| ⌘O | Open files |
| ⌘W | Close tab |
| ⌃Tab / ⌃⇧Tab, ⌘} / ⌘{ | Next / previous tab |
| ⌘1 … ⌘9 | Go to tab |
| ⌘F, ⌘G / F3, ⇧⌘G / ⇧F3 | Find, next, previous |
| ⌘R / F5 | Reload |
| ⌘E | Edit externally |
| ⌘P | Print or save as PDF |
| ⌘B | Show or hide contents |
| F6 | Move focus between contents and document |
| ⌘T | Switch theme |
| ⌘+ / ⌘− / ⌘0 | Larger / smaller / normal text size |
| ⌘ + wheel | Larger / smaller text size |
| ⌘? / F1 | MacMDV Help |

## Building

See [BUILD.md](BUILD.md). In short, on a Mac with the Xcode command line
tools and CMake:

```bash
./build.sh
open build/MacMDV.app
```

The portable core (renderer, settings, tab model) and its tests also build
on Linux; see BUILD.md.

## Layout

```
src/core/      Portable C++17: MdDocument (MD4C -> RTF), Settings (INI),
               TabModel (tabs, session, links, layout arithmetic)
src/           Cocoa UI: main.mm, MacmdvApp.{h,mm}, HelpWindow.{h,mm},
               Info.plist.in
tests/         Portable unit tests (CTest)
assets/        macmdv.svg (WinMDV's icon, unchanged) and macmdv.png
docs/          PORTING.md - how WinMDV maps onto Cocoa
```

## License

MIT, see [LICENSE](LICENSE). Third party notices are in
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
