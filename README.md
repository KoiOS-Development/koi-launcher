# koi-launcher

A keyboard-first launcher in the spirit of Raycast: one search field for
apps, system commands, maths, links, shell commands, web searches,
clipboard history, files and notes. It
replaces xfce4-appfinder in Koi OS. C, GTK 3, meson.

## Build and install

```sh
meson setup build --prefix ~/.local
meson compile -C build              # build/koi-launcher
meson install -C build              # bin/koi-launcher, the .desktop file, the hicolor app icon
```

See [Dependencies](#dependencies) for what to install first.

It also runs natively on Wayland compositors with layer-shell (niri, sway,
...), as an overlay with exclusive keyboard, e.g. in niri's config:
`Mod+Space { spawn "koi-launcher"; }`.

The Xephyr preview, the dependency checker and the generator of
`data/symbols.tsv` live in Ukay's xfce-component-gallery repo (`launcher/`)
(`build.sh`, `run.sh`, `tools/gen-symbols.py`); they build from this repo.

One instance per session (`org.koi.Launcher` on D-Bus): running the
command again shows or hides the window. `--background` starts it hidden,
for autostart, so the first toggle is instant.

## Dependencies

Debian 13 package names. All at once:

```sh
sudo apt install meson ninja-build pkgconf gcc libgtk-3-dev libglib2.0-dev \
  libgtk-layer-shell-dev xdotool xfconf xfce4-session xfce4-terminal
```

To build:

| Package | Why |
| --- | --- |
| `meson`, `ninja-build` | the build system and the tool it runs |
| `pkgconf` | meson finds the libraries below through it |
| `gcc` | the C compiler (`glib-compile-resources`, for the bundled CSS and symbols, comes with `libglib2.0-dev`) |
| `libgtk-3-dev` | GTK 3, the toolkit (`gtk+-3.0`), and its X11 backend (`gdk-x11-3.0`) for the window properties the compositor reads |
| `libglib2.0-dev` | GIO with its Unix parts (`gio-unix-2.0`): app list (`GDesktopAppInfo`), file monitors for File Search, D-Bus single instance |
| `libgtk-layer-shell-dev` | `gtk-layer-shell-0`: on Wayland (niri, sway) the window is a layer-shell overlay with the keyboard |

To run (the build's libraries come with their runtime packages, e.g.
`libgtk-layer-shell0`):

| Package | Program | Why |
| --- | --- | --- |
| `xdotool` | `xdotool` | Clipboard History and Emoji paste into the previous window (Ctrl+V); without it they only copy |
| `xfconf` | `xfconf-query` | aliases' hotkeys are Xfce keyboard shortcuts, written with it |
| `xfce4-session` | `xfce4-session-logout`, `xflock4` | Log Out, Suspend, Restart, Shut Down and Lock in Xfce |
| `xfce4-terminal` | `xfce4-terminal` | Shell commands and "Open in Terminal" (else `x-terminal-emulator`) |
| `systemd` | `loginctl`, `systemctl` | the same system commands outside Xfce (niri, sway) |

Optional:

| Package | Why |
| --- | --- |
| `picom` (with [koi-compositor](https://github.com/KoiOS-Development/koi-compositor)) | the frosted, blurred window; without a compositor the window is opaque |

## Using it

| Key | Does |
|---|---|
| type | search |
| ↑ ↓, Ctrl+N/P/J, PgUp/PgDn | move |
| ↵ | primary action (shown in the footer) |
| Ctrl+↵ | second action |
| Ctrl+K | all actions of the selected item |
| Ctrl+Shift+C | copy (path, command, ...) where there is one |
| ← → (grids) | move in the emoji grid |
| Ctrl+F, Ctrl+Shift+F | next / previous filter (clipboard, files) |
| Ctrl+Shift+V | Clipboard History (also the button at the bottom left) |
| Esc | close actions panel, then clear query, then hide |

Log Out, Restart and Shut Down want a second ↵. On X11 the window hides
when it loses focus; clicking outside the frame hides it too.

With an empty query it shows only Recent: the 8 items used most, and
most recently. Everything else (apps, System, Commands, Quicklinks) is
found by typing.

## Quicklinks

Saved links, folders or any URI, in `~/.config/koi-launcher/quicklinks.ini`
(a few examples are written on first run):

```ini
[Debian Packages]
link=https://packages.debian.org/search?keywords={query}
```

Placeholders: `{query}` (or `{argument}`), `{clipboard}`, `{date}`; in web
links they are URL-escaped. Type the alias and the argument ("deb nginx");
Enter on a link that needs an argument completes its alias, or asks for it
if it has none. "Create Quicklink", and Ctrl+K > Edit / Delete, use forms
inside the launcher.

## Aliases and hotkeys

Ctrl+K on any app, command or quicklink: **Set Alias…** (one word; typed
exactly, it puts the item first, shown as a tag on the row) and **Set
Hotkey…** (press the combination). Both are kept in
`~/.config/koi-launcher/shortcuts.ini`. A hotkey is an Xfce keyboard
shortcut (`xfce4-keyboard-shortcuts`, `/commands/custom/<accel>`) running
`koi-launcher --run <id>`, so it works with the window closed; it
refuses combinations Xfce already uses. Hotkeys need Xfce (xfconf); on
other desktops bind `koi-launcher --run <id>` yourself.

## Emoji & Symbols

"Search Emoji & Symbols" opens a grid (arrow keys move, the footer names
the selection; Backspace on an empty query or Esc goes back). `:fire` in
the main search lists matching emoji directly. Enter copies; Ctrl+Enter
pastes into the app below (X11 with `xdotool`). Emoji names and keywords
come from GTK's emoji chooser data; symbols (arrows, maths, currency,
Greek, ...) from `data/symbols.tsv` (see above for its generator).

## Clipboard History

The launcher runs in the background (autostart), so it records everything
copied: text, links, emails, colours (`#3b82f6`, `rgb()`, `hsl()`, shown
with a swatch), files and images, with the app they came from and when.
"Clipboard History" opens a list with a preview pane; Ctrl+F switches the
type filter (All, Text, Images, Files, Links, Emails, Colors). Enter
pastes into the app below (X11 with `xdotool`), Ctrl+Enter copies; Ctrl+K
has Open, Copy as HEX/RGB/HSL, Pin (Ctrl+Shift+P), Delete (Ctrl+X) and
Delete All Unpinned (Ctrl+Shift+X). Open it with Ctrl+Shift+V or the
button at the bottom left of the launcher, or set a global hotkey on it
(Ctrl+K > Set Hotkey). The main search also lists up to 3 copied entries
matching the query (not images), under "Clipboard History", above the
web searches.

Stored in `$XDG_DATA_HOME/koi-launcher/clipboard/` (`history.ini` and
`images/`, readable only by you), at most 500 unpinned entries. Copies
marked secret by password managers (`x-kde-passwordManagerHint`) are
skipped. X11 only: on Wayland a client hears about clipboard changes only
while focused.

## File Search

"Search Files" searches the home folder by name (a query with `/` matches
the path), with a kind filter (Folders, Documents, Images, Audio & Video,
Code) and a preview: images, the first lines of text files, a folder's
contents. The empty query shows GTK's recent files, then what changed
lately in Desktop, Documents, Downloads, Music, Pictures and Videos.

The index is the launcher's own, in memory: a thread walks the home folder
at startup (skipping hidden folders, `node_modules`, `__pycache__`,
virtualenvs, `target`), and a file monitor on every folder (up to 4000)
schedules a new walk 2 s after a change. Actions: Open, Show in Folder
(selects the file in Thunar over `org.freedesktop.FileManager1`), Copy
Path, Copy File (pastes into a file manager), Open Terminal Here, Move to
Trash.

## Notes

"Create Note" opens a small floating editor; the first line is the title,
it saves as you type, and an emptied note is deleted. Light Markdown:
headings, `**bold**`, `*italic*`, `` `code` ``, lists that continue on
Enter (`- `, `1. `, `- [ ] `; Enter on an empty item ends the list).
Esc or Ctrl+W closes, Ctrl+N starts another note. Notes are found by
title in the main search, by content in "Search Notes" (with a preview),
and can have an alias or hotkey like any item. One Markdown file each in
`$XDG_DATA_HOME/koi-launcher/notes/`.

## Calculator

| Kind | Examples |
|---|---|
| arithmetic | `2^10/4 + sqrt(16)`, `sin(pi/2)`, `17 % 5` |
| units | `5 km in mi`, `100 f to c`, `2 GiB in MB`, `3 cups to ml`, `60 mph in km/h` |
| dates | `today + 30 days`, `now + 90 min`, `in 3 weeks`, `2 months ago`, `next friday` |
| counting | `days until christmas`, `weeks since 2026-01-01`, `2027-01-01 - today` |
| time zones | `time in tokyo`, `time in new york` (any city in the tz database) |
| Unix time | `unix`, `unix 1700000000` |

Units: length, mass, volume, area, time, speed, data, temperature, energy,
power, pressure, angle, frequency (`src/providers/units.c`). No
currencies yet (they need online rates).

## Providers

Each is a `Provider` whose `ProviderClass` (`src/koi-launcher.h`) holds its functions: `search()` for a query,
`browse()` for the empty query, `lookup()` to rebuild an item from its id
for "Recent". A scope with `detail_view()` gets a narrow list and a
preview pane (`Item.detail` builds one with `detail_view_new()`, `src/detail.c`);
`filters()` adds a dropdown to the search bar.

| Provider | Query | Results |
|---|---|---|
| `calculator.c` (+ `units.c`, `dates.c`) | maths, units, dates (see above) | answer; copy it |
| `emoji.c` | `:name`; the Emoji & Symbols scope | copy, paste, copy name or code point |
| `clipboard.c` | "Clipboard History" scope (type filter, preview) | paste, copy, open, pin, delete |
| `files.c` | "Search Files" scope (kind filter, preview) | open, show in folder, copy path or file, trash |
| `notes.c` | note titles; "Create Note"; "Search Notes" scope | open, copy text, delete |
| `quicklinks.c` | name, or alias + argument | open, copy, edit, delete; Create Quicklink |
| `shell.c` | `> command` | run it, run in a terminal, copy |
| `web.c` | `debian.org`, `https://...`; anything | open link; search with the default browser (Firefox family: `--search`, so its own engine; others: a Google URL; Xfce's "Web Browser" is resolved through `helpers.rc`), Wikipedia |
| `system.c` | lock, log out, suspend, restart, shut down (and synonyms) | via Xfce in an Xfce session, else logind (niri: `niri msg action quit`) |
| `apps.c` | app name, generic name, keywords, executable | open, desktop actions ("New Window"), show in file manager, copy .desktop path |

Ranking: `src/fuzzy.c` scores exact > prefix > word prefix > substring
> subsequence ("vsc" for Visual Studio Code); history adds up to 0.3
(`src/history.c`, `$XDG_DATA_HOME/koi-launcher/history.ini`). Results
below 40% of the best match are dropped. Order is by group: TOP
(calculator, link, shell) above "Results" above the web fallbacks.

## Styling

`data/launcher.css`, above the GTK theme, colours from `@theme_*` so it
follows Zinc and Bohurupi. Override in `~/.config/koi-launcher/gtk.css`
(reloaded on save). The widget tree is at the top of `src/window.c`.

No corner radius is written in `launcher.css`: `src/style.c` reads
them from the active GTK theme and adds them as a layer between the two
(redone when the theme changes). The frame and the actions panel float
like a popover, so they take the theme's popover radius; rows, key caps,
pills and fields take its button radius. A theme without either gets
square corners. Under koi-compositor the frame's radius is also what
picom rounds the blur and shadow to (`_KOI_CORNER_RADIUS`).

GTK 3 hides an entry's placeholder while it has focus, so the placeholder
is a label laid over the entry (`.query-placeholder`).

Three looks, picked by `update_look()` in `src/window.c` and switched
live when a compositor starts or stops:

- no compositor: a plain square window;
- a compositor without blur (xfwm4's, or Wayland): `.composited`, the
  frame draws its own shadow in a transparent margin, declared as
  `_GTK_FRAME_EXTENTS` so compositors leave the margin alone;
- koi-compositor's picom: `.frosted`, a see-through frame with no margin;
  the window sets `_KOI_EFFECTS` and `_KOI_CORNER_RADIUS` (the frame's CSS
  radius) and picom blurs behind it and draws the shadow
  (koi-compositor, Blur → Launcher).

## Next

- Open windows (switch to them; wnck on X11, like the panel's `WindowTracker`)
- Snippets (text expansion)
- Clipboard history on Wayland (needs `wlr-data-control` or the portal)
- Currency conversion
- Settings pages as results (once the settings app exists)
- Favourites; a settings channel in xfconf
- A filter field in the actions panel, like Raycast's

## License

Copyright (C) 2026 Ukay Khing Marma and Fahim Abrar Saikat.

koi-launcher is free software: you can redistribute it and/or modify it
under the terms of the GNU General Public License as published by the
Free Software Foundation, either version 3 of the License, or (at your
option) any later version. See [COPYING](COPYING).
