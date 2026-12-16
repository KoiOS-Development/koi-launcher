# Contributing to Koi Launcher

## Reporting bugs

Open an issue with the form that fits: **Bug report** for things that do not
work, **Visual or layout issue** for things that look wrong, **Feature
request**, or **Packaging request or problem**.

The launcher runs once per session, so to see its warnings, stop the running
one and start it from a terminal:

```sh
pkill -x koi-launcher
koi-launcher
```

## Development setup

Install the build dependencies listed in the [README](README.md#building),
then build and run the tests:

```sh
meson setup build -Dwerror=true
meson compile -C build
meson test -C build
```

To try a change, stop the installed launcher and run the one you built:

```sh
pkill -x koi-launcher
./build/src/koi-launcher
```

Run it again to show or hide the window, as the key binding does. The
launcher keeps its data in the usual places (see
[Files](README.md#files)), so point `XDG_CONFIG_HOME` and `XDG_DATA_HOME`
at a scratch folder to try something without touching your own history,
notes and clipboard.

For memory and undefined-behaviour errors, build with the sanitizers:

```sh
meson setup build-asan -Db_sanitize=address,undefined -Db_lundef=false
meson test -C build-asan
```

### Where things are

| Path | What |
|---|---|
| `src/main.c` | The `GApplication`: options, single instance, `--run` |
| `src/window.c` | The window: search, the result list, actions, forms, keys, the look |
| `src/item.c`, `src/koi-launcher.h` | Items, actions, forms and the `Provider` interface |
| `src/providers/` | One file per kind of result (see [Providers](README.md#providers)) |
| `src/fuzzy.c`, `src/history.c` | Ranking, and what was used when |
| `src/config.c` | Aliases and hotkeys (`shortcuts.ini`, Xfce keyboard shortcuts) |
| `src/style.c`, `data/launcher.css` | The style, and the corner radii taken from the GTK theme |
| `tests/` | GTest programs for the parts without a window, and data file checks |
| `data/` | The desktop and autostart files, AppStream metadata, man page, icons |
| `packaging/` | Debian, RPM and Arch packaging |

A new kind of result is a new provider: a `ProviderClass` with at least a
`search` function, added to the list in `launcher_window_new ()`.

## Code style

- Four-space indentation, no tabs.
- Function return types on their own line, the opening brace of a function
  on its own line, other braces on the line they open.
- A space before the opening parenthesis of a call: `g_free (path)`.
- Functions are named after their module (`history_used`, `provider_search`);
  types use `CamelCase`. Everything that isn't used elsewhere is `static`.
- Comments say why, in full sentences.
- Build with `-Dwerror=true` before sending a pull request.

`.editorconfig` sets the indentation for each kind of file. When in doubt,
match the code around your change.

## Pull requests

- Every change starts from an issue: open one first if there is none.
- Keep each pull request focused on one change.
- Write commit messages in the imperative mood ("Add week numbers"), with a
  short summary line and a body explaining why.
- Include before and after screenshots for visual changes.
- Update the README and the man page (`data/koi-launcher.1`) when behaviour
  or options change.

## Releases

Releases come only from `main`, through a pull request:

1. Create a `release/<version>` branch from `main`.
2. Set the version, with the changes and the date, in:
   - `meson.build`
   - `packaging/debian/changelog`
   - `packaging/rpm/koi-launcher.spec` (`Version` and `%changelog`)
   - `packaging/arch/PKGBUILD`
   - `data/koi-launcher.1` (the `.TH` line)
   - `data/org.koi.Launcher.metainfo.xml` (a new `<release>`)
3. Open a pull request into `main`. CI checks that all the versions match,
   builds the `.deb`, `.rpm` and Arch packages and installs each of them.
4. Merge it. The Release workflow builds the packages from the merge commit
   and attaches them, with `SHA256SUMS`, to a draft release `v<version>`.
5. Check the draft, then publish it, which creates the tag.

## Translations

The interface is English only for now. Making it translatable is
[issue #13](https://github.com/KoiOS-Development/koi-launcher/issues/13).

## License

By contributing, you agree that your contributions are licensed under the
GNU General Public License v3.0 or later.
