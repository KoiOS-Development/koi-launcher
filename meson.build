project('koi-launcher', ['vala', 'c'],
  version: '0.1.0',
  meson_version: '>= 1.0')

gnome = import('gnome')

executable('koi-launcher',
  'src/main.vala',
  'src/item.vala',
  'src/form.vala',
  'src/config.vala',
  'src/fuzzy.vala',
  'src/history.vala',
  'src/util.vala',
  'src/style.vala',
  'src/detail.vala',
  'src/providers/apps.vala',
  'src/providers/calculator.vala',
  'src/providers/clipboard.vala',
  'src/providers/files.vala',
  'src/providers/notes.vala',
  'src/providers/units.vala',
  'src/providers/dates.vala',
  'src/providers/emoji.vala',
  'src/providers/quicklinks.vala',
  'src/providers/system.vala',
  'src/providers/shell.vala',
  'src/providers/web.vala',
  'src/glyph-grid.vala',
  'src/window.vala',
  gnome.compile_resources('resources',
    'data/koi-launcher.gresource.xml',
    source_dir: 'data'),
  dependencies: [
    dependency('gtk+-3.0'),
    dependency('gdk-x11-3.0'),
    dependency('gio-unix-2.0'),
    dependency('gtk-layer-shell-0'),
    meson.get_compiler('c').find_library('m'),
  ],
  # Vala's generated C is noisy; real problems show up as valac errors.
  c_args: ['-w'],
  install: true)

install_data('data/org.koi.Launcher.desktop',
  install_dir: get_option('datadir') / 'applications')
