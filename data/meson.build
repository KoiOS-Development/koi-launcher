# The built-in CSS and the symbol list, compiled into the program
resources = gnome.compile_resources(
  'koi-launcher-resources',
  'koi-launcher.gresource.xml',
  source_dir: '.',
)

# The full path in Exec: GLib hides entries whose program isn't in PATH,
# and a session's PATH often lacks ~/.local/bin.
desktop_file = configure_file(
  input: 'org.koi.Launcher.desktop.in',
  output: 'org.koi.Launcher.desktop',
  configuration: {'BINDIR': bindir},
  install: true,
  install_dir: datadir / 'applications',
)

# Started hidden at login, so the first toggle is instant and Clipboard
# History records the whole session. Xfce only: hotkeys and the clipboard
# watcher need Xfce on X11.
autostart_file = configure_file(
  input: 'org.koi.Launcher.autostart.desktop.in',
  output: 'org.koi.Launcher.autostart.desktop',
  configuration: {'BINDIR': bindir},
  install: true,
  install_dir: get_option('sysconfdir') / 'xdg' / 'autostart',
)

# AppStream: what software centres and the Debian archive show
metainfo_file = files('org.koi.Launcher.metainfo.xml')
install_data(
  metainfo_file,
  install_dir: datadir / 'metainfo',
)

# Debian Policy 12.1: every program has a man page
man_page = files('koi-launcher.1')
install_man(man_page)

# The app icon: dark is the default; the light one is installed beside it
# for a desktop file or theme that wants it.
install_data(
  'org.koi.Launcher.svg',
  'org.koi.Launcher-light.svg',
  install_dir: datadir / 'icons' / 'hicolor' / 'scalable' / 'apps',
)
