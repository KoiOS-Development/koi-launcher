project('koi-launcher', 'c',
  version: '0.1.0',
  meson_version: '>= 1.0',
  default_options: ['c_std=gnu11', 'warning_level=2'])

gnome = import('gnome')

executable('koi-launcher',
  'src/main.c',
  'src/item.c',
  'src/config.c',
  'src/fuzzy.c',
  'src/history.c',
  'src/util.c',
  'src/style.c',
  'src/detail.c',
  'src/providers/apps.c',
  'src/providers/calculator.c',
  'src/providers/clipboard.c',
  'src/providers/files.c',
  'src/providers/notes.c',
  'src/providers/units.c',
  'src/providers/dates.c',
  'src/providers/emoji.c',
  'src/providers/quicklinks.c',
  'src/providers/system.c',
  'src/providers/shell.c',
  'src/providers/web.c',
  'src/glyph-grid.c',
  'src/window.c',
  gnome.compile_resources('resources',
    'data/koi-launcher.gresource.xml',
    source_dir: 'data'),
  include_directories: include_directories('src'),
  dependencies: [
    dependency('gtk+-3.0'),
    dependency('gdk-x11-3.0'),
    dependency('gio-unix-2.0'),
    dependency('gtk-layer-shell-0'),
    meson.get_compiler('c').find_library('m'),
  ],
  c_args: ['-Wno-unused-parameter', '-DG_LOG_DOMAIN="koi-launcher"'],
  install: true)

# The full path in Exec: GLib hides entries whose program isn't in PATH,
# and a session's PATH often lacks ~/.local/bin.
configure_file(input: 'data/org.koi.Launcher.desktop.in',
  output: 'org.koi.Launcher.desktop',
  configuration: {'BINDIR': get_option('prefix') / get_option('bindir')},
  install_dir: get_option('datadir') / 'applications')

# The app icon: dark is the default; the light one is installed beside it
# for a desktop file or theme that wants it.
install_data('data/org.koi.Launcher.svg', 'data/org.koi.Launcher-light.svg',
  install_dir: get_option('datadir') / 'icons' / 'hicolor' / 'scalable' / 'apps')
