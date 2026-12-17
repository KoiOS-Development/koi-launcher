<p align="center">
  <img src="docs/screenshots/banner.png" alt="Koi Launcher over the desktop: a frosted search window listing recently used apps, a note and commands" width="820">
</p>

<h1 align="center">Koi Launcher</h1>

<p align="center">
  One search field for your apps, system commands, maths, clipboard history, files and notes.<br>
  Keyboard-first, in the spirit of Raycast, for Xfce.
</p>

<p align="center">
  <a href="https://github.com/KoiOS-Development/koi-launcher/releases/latest"><img alt="Latest release" src="https://img.shields.io/github/v/release/KoiOS-Development/koi-launcher?style=for-the-badge&color=2f80c9&labelColor=2b2b33"></a>
  <a href="https://github.com/KoiOS-Development/koi-launcher/actions/workflows/build.yml"><img alt="Build" src="https://img.shields.io/github/actions/workflow/status/KoiOS-Development/koi-launcher/build.yml?branch=main&style=for-the-badge&label=build&labelColor=2b2b33"></a>
  <img alt="GTK 3" src="https://img.shields.io/badge/GTK-3.24%2B-4a86cf?style=for-the-badge&labelColor=2b2b33&logo=gtk&logoColor=white">
  <a href="COPYING"><img alt="License: GPL-3.0-or-later" src="https://img.shields.io/badge/license-GPL--3.0+-6b7280?style=for-the-badge&labelColor=2b2b33"></a>
</p>

<p align="center">
  <a href="#features">Features</a> ·
  <a href="#keyboard">Keyboard</a> ·
  <a href="#installing">Install</a> ·
  <a href="#building">Build</a> ·
  <a href="#files">Files</a> ·
  <a href="#styling">Styling</a> ·
  <a href="#providers">Providers</a> ·
  <a href="#limitations">Limitations</a> ·
  <a href="#about-the-code">About the code</a> ·
  <a href="#contributing">Contributing</a>
</p>

> [!WARNING]
> **This project is AI-assisted.** The majority of the code was written by AI,
> directed and tested by the authors. See [About the code](#about-the-code).

## Why this exists

Koi Launcher is the launcher of [Koi OS](https://github.com/KoiOS-Development),
a Debian 13 and Xfce distribution, where it takes the place of
xfce4-appfinder. Press a key, type a few letters and press Enter to open an
app, lock the screen, convert a unit, paste something you copied an hour
ago, find a file or write a note, all without the mouse.

It is written in C with GTK 3, starts with the session and stays in the
background, so showing the window costs no start-up time. It works on any distribution with GTK 3,
and also runs on Wayland compositors with layer-shell, such as niri and
sway.

## Features

<table>
  <tr>
    <td width="50%" valign="top">
      <img src="docs/screenshots/search.gif" alt="Typing term to find Xfce Terminal, opening its actions with Ctrl+K, then typing thun to find Thunar">
      <p><b>Search as you type.</b> Apps by name, generic name, keywords or program, ranked by how well they match and how often you use them. <kbd>Ctrl</kbd>+<kbd>K</kbd> shows every action of the selected item.</p>
    </td>
    <td width="50%" valign="top">
      <img src="docs/screenshots/calculator.gif" alt="Typing 2^10/4 + sqrt(16), 5 km in mi, today + 30 days, days until christmas and time in tokyo, each with its answer">
      <p><b>Maths, units, dates and time zones</b> as you type: <code>5 km in mi</code>, <code>today + 30 days</code>, <code>days until christmas</code>, <code>time in tokyo</code>. Enter copies the answer.</p>
    </td>
  </tr>
  <tr>
    <td valign="top">
      <img src="docs/screenshots/clipboard.gif" alt="Opening Clipboard History and moving through copied text, colours with swatches, a link, an email and an image, with a preview of each">
      <p><b>Clipboard History</b> keeps text, links, colours, files and images, with the app they came from. Enter pastes into the app below; pin what you keep reusing.</p>
    </td>
    <td valign="top">
      <img src="docs/screenshots/files.gif" alt="Opening Search Files, switching the kind filter to Documents with a text preview, then typing sun to find an image with its preview">
      <p><b>File Search</b> over your home folder, with a kind filter and a preview: images, the first lines of text files, a folder's contents. It keeps its index in memory, with no database.</p>
    </td>
  </tr>
  <tr>
    <td valign="top">
      <img src="docs/screenshots/emoji.gif" alt="Opening Emoji and Symbols, typing heart and moving through the grid of heart emoji with the arrow keys">
      <p><b>Emoji &amp; Symbols</b> in a grid you move through with the arrow keys, from GTK's emoji data plus arrows, maths, currency and Greek. <code>:fire</code> finds emoji from the main search.</p>
    </td>
    <td valign="top">
      <img src="docs/screenshots/notes.png" alt="A floating note titled Groceries with a checklist, a numbered list, bold, italic and code">
      <p><b>Quick notes</b> in a small floating editor with light Markdown and lists that continue on Enter. They save as you type, and the launcher finds them by title or content.</p>
    </td>
  </tr>
</table>

Also:

- **Quicklinks.** Saved links, folders or any URI, with placeholders:
  `deb nginx` searches Debian's packages. Create and edit them from the
  launcher.
- **Aliases and hotkeys** on any app, command, quicklink or note. Typing
  an alias puts its item first, and a hotkey runs it with the launcher
  closed.
- **System commands.** Lock, log out, suspend, restart and shut down, with
  a second Enter for the ones you can't undo.
- **Shell commands** with `>`, links with a dot (`debian.org`), and a web
  search with your default browser or Wikipedia for anything else.
- **Recent items.** An empty search shows your eight most used,
  most recent items, and the ranking favours them.
- It follows your **GTK theme**, light or dark, including its corner radii.
  With [koi-compositor](https://github.com/KoiOS-Development/koi-compositor)
  the window is frosted, with the wallpaper blurred behind it.

## Keyboard

| Key | Does |
|---|---|
| Type | Search |
| <kbd>↑</kbd> <kbd>↓</kbd>, <kbd>Ctrl</kbd>+<kbd>N</kbd> / <kbd>P</kbd> / <kbd>J</kbd>, <kbd>PgUp</kbd> <kbd>PgDn</kbd> | Move |
| <kbd>Enter</kbd> | The main action, shown in the footer |
| <kbd>Ctrl</kbd>+<kbd>Enter</kbd> | The second action |
| <kbd>Ctrl</kbd>+<kbd>K</kbd> | All actions of the selected item |
| <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>C</kbd> | Copy (a path, a command, …) where there is one |
| <kbd>←</kbd> <kbd>→</kbd> | Move in the emoji grid |
| <kbd>Ctrl</kbd>+<kbd>F</kbd>, <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>F</kbd> | Next or previous filter, in Clipboard History and File Search |
| <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>V</kbd> | Clipboard History |
| <kbd>Backspace</kbd> on an empty search | Leave Clipboard History, File Search or another view |
| <kbd>Esc</kbd> | Close the actions, then clear the search, then hide |

On X11 the launcher hides when it loses the focus, or when you click
outside it.

## Installing

Download the package for your distribution from the
[latest release](https://github.com/KoiOS-Development/koi-launcher/releases/latest),
then install it:

| Distribution | File | Install with |
|---|---|---|
| Debian 13, Ubuntu 24.04 and later | `koi-launcher_*_amd64.deb` | `sudo apt install ./koi-launcher_*.deb` |
| Fedora | `koi-launcher-*.x86_64.rpm` | `sudo dnf install ./koi-launcher-*.rpm` |
| Arch Linux | `koi-launcher-*.pkg.tar.zst` | `sudo pacman -U koi-launcher-*.pkg.tar.zst` |

Each release also has a `SHA256SUMS` file to check the downloads with
`sha256sum -c --ignore-missing SHA256SUMS`.

The package starts the launcher hidden with your next Xfce session. To open
it with a key, bind the command `koi-launcher` in **Settings > Keyboard >
Application Shortcuts**, for example to <kbd>Super</kbd>+<kbd>Space</kbd>,
or from a terminal:

```sh
xfconf-query -c xfce4-keyboard-shortcuts -p '/commands/custom/<Super>space' \
  -n -t string -s koi-launcher
```

Running `koi-launcher` shows the window, or hides it if it is open. On
Wayland, bind it in your compositor, for example in niri:
`Mod+Space { spawn "koi-launcher"; }`.

Optional extras, which the packages recommend or suggest:

| Program | For |
|---|---|
| `xdotool` | Pasting from Clipboard History and Emoji into the app below; without it they only copy |
| `xfconf` | Hotkeys, which are Xfce keyboard shortcuts |
| `xfce4-session` | Log Out, Suspend, Restart, Shut Down and Lock in Xfce (`loginctl` and `systemctl` elsewhere) |
| `xfce4-terminal` | Shell commands and Open Terminal Here (or any `x-terminal-emulator`) |
| `picom` with [koi-compositor](https://github.com/KoiOS-Development/koi-compositor) | The frosted window |

## Building

Dependencies:

| Library | Minimum version |
|---|---|
| GLib, GIO | 2.68 |
| GTK | 3.24 |
| gtk-layer-shell | 0.6 |

You also need `meson` 1.0 or newer, `ninja` and a C compiler. Some tests
also use `appstreamcli`, `desktop-file-validate` and `man`, and are
skipped without them; the lines below install them too.

**Debian / Ubuntu**

```sh
sudo apt install build-essential meson ninja-build pkgconf \
  libglib2.0-dev libgtk-3-dev libgtk-layer-shell-dev \
  appstream desktop-file-utils man-db
```

**Fedora**

```sh
sudo dnf install gcc meson ninja-build glib2-devel gtk3-devel gtk-layer-shell-devel \
  appstream desktop-file-utils man-db
```

**Arch Linux**

```sh
sudo pacman -S --needed base-devel meson glib2 gtk3 gtk-layer-shell \
  appstream desktop-file-utils man-db
```

Build, test and install:

```sh
meson setup build --prefix=/usr
meson compile -C build
meson test -C build
sudo meson install -C build
```

This installs the program, its desktop file and icons, the autostart entry
in `/etc/xdg/autostart`, the AppStream metadata and the man page
(`man koi-launcher`).

## Usage

| Command | Does |
|---|---|
| `koi-launcher` | Show the window, or hide it |
| `koi-launcher --background` | Start hidden, as the autostart entry does, so the first toggle is instant and Clipboard History records the whole session |
| `koi-launcher --run=ID` | Run an item's main action, as hotkeys do: `app:firefox-esr.desktop`, `system:lock`, `command:clipboard`, `quicklink:YouTube`, `note:groceries.md` |
| `koi-launcher --version` | Print the version |

### Calculator

| Kind | Examples |
|---|---|
| Arithmetic | `2^10/4 + sqrt(16)`, `sin(pi/2)`, `17 % 5` |
| Units | `5 km in mi`, `100 f to c`, `2 GiB in MB`, `3 cups to ml`, `60 mph in km/h` |
| Dates | `today + 30 days`, `now + 90 min`, `in 3 weeks`, `2 months ago`, `next friday` |
| Counting | `days until christmas`, `weeks since 2026-01-01`, `2027-01-01 - today` |
| Time zones | `time in tokyo`, `time in new york`, any city in the tz database |
| Unix time | `unix`, `unix 1700000000` |

Units cover length, mass, volume, area, time, speed, data, temperature,
energy, power, pressure, angle and frequency.

### Quicklinks

<p align="center">
  <img src="docs/screenshots/quicklinks.png" alt="Typing deb nginx runs the Debian Packages quicklink with nginx as its argument" width="620">
</p>

Quicklinks live in `~/.config/koi-launcher/quicklinks.ini`, and a few
examples are written on first run:

```ini
[Debian Packages]
link=https://packages.debian.org/search?keywords={query}
```

Placeholders: `{query}` (or `{argument}`), `{clipboard}` and `{date}`,
URL-escaped in web links. Type the alias and the argument (`deb nginx`);
Enter on a link that needs an argument completes its alias, or asks for
the argument.
**Create Quicklink**, and <kbd>Ctrl</kbd>+<kbd>K</kbd> > Edit or Delete,
use forms inside the launcher.

### Aliases and hotkeys

<kbd>Ctrl</kbd>+<kbd>K</kbd> on any app, command, quicklink or note offers
**Set Alias…** (one word: typed exactly, it puts the item first, shown as a
tag on its row) and **Set Hotkey…** (press the combination). A hotkey is an
Xfce keyboard shortcut running `koi-launcher --run=<id>`, so it works with
the launcher closed; combinations Xfce already uses are refused. On other
desktops, bind `koi-launcher --run=<id>` yourself.

### Clipboard History

The launcher records everything copied while it runs: text, links, emails,
colours (`#3b82f6`, `rgb()`, `hsl()`, shown with a swatch), files and
images, with the app they came from and when. **Clipboard History** opens a
list with a preview; <kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>V</kbd> opens it
straight away. <kbd>Ctrl</kbd>+<kbd>F</kbd> switches between All,
Text, Images, Files, Links, Emails and Colors. Enter pastes into the app
below, <kbd>Ctrl</kbd>+<kbd>Enter</kbd> copies, and
<kbd>Ctrl</kbd>+<kbd>K</kbd> has Open, Copy as HEX, RGB or HSL, Pin
(<kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>P</kbd>), Delete
(<kbd>Ctrl</kbd>+<kbd>X</kbd>) and Delete All Unpinned
(<kbd>Ctrl</kbd>+<kbd>Shift</kbd>+<kbd>X</kbd>). The main search also shows
up to three copied entries that match.

It keeps up to 500 unpinned entries and 2 MiB of text, and never drops
pinned ones. It skips copies that password managers mark as secret
(`x-kde-passwordManagerHint`).

### File Search

**Search Files** matches file and folder names in your home; a query with
`/` matches the path. <kbd>Ctrl</kbd>+<kbd>F</kbd> filters by kind: Folders,
Documents, Images, Audio & Video or Code. An empty query shows GTK's recent files, then what
changed lately in Desktop, Documents, Downloads, Music, Pictures and Videos.
Actions: Open, Show in Folder (selected in the file manager), Copy Path,
Copy File (to paste in a file manager), Open Terminal Here and Move to
Trash.

The index is built the first time you open File Search, by a thread that
walks your home, skipping hidden folders, `node_modules`, `__pycache__`,
virtualenvs and `target`. File monitors on every folder (up to 4000) then
keep it up to date as files come and go. It holds up to 100,000 entries.

### Notes

**Create Note** opens a small floating editor. The first line is the
title; it saves as you type, and a note you empty is deleted. Light
Markdown: headings, `**bold**`, `*italic*`, `` `code` ``, and lists that
continue on Enter (`- `, `1. `, `- [ ] `; Enter on an empty item ends
the list). <kbd>Esc</kbd> or
<kbd>Ctrl</kbd>+<kbd>W</kbd> closes it, <kbd>Ctrl</kbd>+<kbd>N</kbd> starts
another. Notes are found by title in the main search, and by content in
**Search Notes**, with a preview.

## Files

| Path | What |
|---|---|
| `~/.config/koi-launcher/quicklinks.ini` | Quicklinks |
| `~/.config/koi-launcher/shortcuts.ini` | Aliases and hotkeys |
| `~/.config/koi-launcher/gtk.css` | Your own style, on top of the launcher's |
| `~/.local/share/koi-launcher/history.ini` | What you used and when, for the ranking (the 300 most recent items) |
| `~/.local/share/koi-launcher/clipboard/` | Clipboard History: `history.ini` and `images/`, readable only by you |
| `~/.local/share/koi-launcher/notes/` | Notes, one Markdown file each |

The paths follow `XDG_CONFIG_HOME` and `XDG_DATA_HOME`.

## Styling

The launcher's style, [`data/launcher.css`](data/launcher.css), sits on top
of the GTK theme and takes its colours from it (`@theme_*`), so it follows
any theme. Override anything in `~/.config/koi-launcher/gtk.css`; it is
reloaded when you save it. The widget tree is described at the top of
[`src/window.c`](src/window.c).

No corner radius is written in `launcher.css`: [`src/style.c`](src/style.c)
reads them from the active GTK theme. The window and the actions panel
float like a popover and take the theme's popover radius; rows, key caps,
pills and fields take its button radius. A theme without them gets square
corners.

The window picks one of three looks, and switches live when a compositor
starts or stops:

- **No compositor.** A plain square window.
- **A compositor without blur**, such as xfwm4's or a Wayland one, gives
  `.composited`. The window draws its own shadow in a transparent margin, declared as
  `_GTK_FRAME_EXTENTS` so compositors leave the margin alone.
- **[koi-compositor](https://github.com/KoiOS-Development/koi-compositor)**
  gives `.frosted`, a see-through window without a margin. It sets
  `_KOI_EFFECTS` and `_KOI_CORNER_RADIUS`, and picom blurs the wallpaper
  behind it and draws the shadow, rounded to the window's corners.

GTK 3 hides an entry's placeholder while it has the focus, so the
placeholder is a label laid over the entry (`.query-placeholder`).

## Providers

Every kind of result is a provider, a `ProviderClass` in
[`src/koi-launcher.h`](src/koi-launcher.h): `search ()` for a query,
`browse ()` for an empty one, `lookup ()` to rebuild an item from its id
(for Recent, aliases and hotkeys). A provider opened as a scope can have a
preview pane (`detail_view ()`), a filter in the search bar (`filters ()`),
or a grid (`grid ()`).

| Provider | Query | Results |
|---|---|---|
| `calculator.c` (+ `units.c`, `dates.c`) | Maths, units, dates | The answer; copy it |
| `emoji.c` | `:name`; the Emoji & Symbols grid | Copy, paste, copy the name or code point |
| `clipboard.c` | Clipboard History (type filter, preview) | Paste, copy, open, pin, delete |
| `files.c` | Search Files (kind filter, preview) | Open, show in folder, copy path or file, trash |
| `notes.c` | Note titles; Create Note; Search Notes | Open, copy the text, delete |
| `quicklinks.c` | A name, or an alias and an argument | Open, copy, edit, delete; Create Quicklink |
| `shell.c` | `> command` | Run it, run it in a terminal, copy |
| `web.c` | `debian.org`, `https://…`; anything | Open the link; search with the default browser, or Wikipedia |
| `system.c` | Lock, log out, suspend, restart, shut down, and synonyms | Through Xfce in an Xfce session, else logind |
| `apps.c` | App name, generic name, keywords, program | Open, desktop actions ("New Window"), show in the file manager, copy the .desktop path |

Ranking ([`src/fuzzy.c`](src/fuzzy.c)) scores exact matches above
prefixes, word prefixes, substrings and subsequences (`vsc` for Visual
Studio Code). Use adds up to 0.3 ([`src/history.c`](src/history.c)), and
results below 40% of the best match are dropped.

## Limitations

- **Clipboard History needs X11.** On Wayland a client only hears about
  clipboard changes while it has the focus.
- **Pasting needs X11 and `xdotool`.** Elsewhere, Clipboard History and
  Emoji copy, and you paste yourself.
- **Hotkeys need Xfce**, since they are Xfce keyboard shortcuts. On other
  desktops, bind `koi-launcher --run=<id>` yourself.
- **English only.** Translations are [planned](https://github.com/KoiOS-Development/koi-launcher/issues/13).
- **No currency conversion**, which needs online rates, and no window
  switcher yet.

If one of these matters to you,
[open a feature request](https://github.com/KoiOS-Development/koi-launcher/issues/new/choose)
so we know what to do first.

## About the code

Koi Launcher is AI-assisted. It was written with
[Claude](https://claude.ai) and directed, reviewed and tested by us. We
decided what it does and how it should look, checked each change before
merging it, and sent back what didn't work. Every change now goes through
its own issue and pull request, so the history shows how it was built.

How it is checked today:

- CI builds the launcher with warnings as errors and runs the tests on
  Debian 13, Ubuntu 24.04, Fedora and Arch, then builds the .deb, .rpm and
  Arch packages and install-tests each of them.
- The tests cover the fuzzy ranking, the calculator, units and dates
  (including daylight saving changes), the history, the text helpers, and
  the desktop file, autostart file, AppStream metadata and man page.
- Before 0.1.0, the launcher went through AddressSanitizer, LeakSanitizer,
  valgrind, GCC's static analyzer, clang's static analyzer and cppcheck,
  with a scripted session through every part of the launcher on a virtual
  screen. Nothing leaked from the launcher's own code. A second script
  created, renamed, moved, trashed and deleted files in a test home to check
  that File Search keeps up.

If you find something wrong in the code, please say so in an issue. It gets
the same attention as any other bug.

## Contributing

Bug reports and patches are welcome. See [CONTRIBUTING.md](CONTRIBUTING.md)
for the development setup, the code style and how releases are made.

## Credits

Koi Launcher builds on:

- **[GTK 3](https://gtk.org/)** and **[GLib](https://gitlab.gnome.org/GNOME/glib)**,
  with [gtk-layer-shell](https://github.com/wmww/gtk-layer-shell) on Wayland.
  Emoji names and keywords come from GTK's emoji chooser data.
- **Xfce.** Hotkeys are [xfconf](https://gitlab.xfce.org/xfce/xfconf)
  keyboard shortcuts, and the system commands go through xfce4-session.
- **[The Unicode Character Database](https://www.unicode.org/ucd/)** for the
  symbols in `data/symbols.tsv`.
- **[Raycast](https://www.raycast.com/)**, whose ideas it borrows, and
  [shadcn's Command component](https://ui.shadcn.com/docs/components/command)
  (cmdk), whose shapes its style follows. No code is shared with either.
- The tools it hands work to: xdotool for pasting, picom and
  [koi-compositor](https://github.com/KoiOS-Development/koi-compositor) for
  blur, and your terminal and file manager.

The screenshots show the Adwaita dark theme, Papirus icons and Debian 13's
Ceratopsian wallpaper.

## License

Copyright (C) 2026 Ukay Khing Marma and Fahim Abrar Saikat.

Koi Launcher is free software, released under the
[GNU General Public License v3.0 or later](COPYING).

`data/symbols.tsv` is derived from the Unicode Character Database, under the
[Unicode License v3](https://www.unicode.org/license.txt).

Raycast is a trademark of Raycast Technologies, Inc. This project is not
affiliated with or endorsed by Raycast.
