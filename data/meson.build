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

# The app icon: dark is the default; the light one is installed beside it
# for a desktop file or theme that wants it.
install_data(
  'org.koi.Launcher.svg',
  'org.koi.Launcher-light.svg',
  install_dir: datadir / 'icons' / 'hicolor' / 'scalable' / 'apps',
)
