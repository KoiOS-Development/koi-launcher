koi_launcher_inc = include_directories('.')

koi_launcher_deps = [
  glib,
  gio_unix,
  gtk,
  gdk_x11,
  gtk_layer_shell,
  libm,
]

# Everything except main(), shared with the tests
koi_launcher_core = static_library(
  'koi-launcher-core',
  sources: [
    'config.c',
    'detail.c',
    'fuzzy.c',
    'glyph-grid.c',
    'history.c',
    'item.c',
    'style.c',
    'util.c',
    'window.c',
    'providers/apps.c',
    'providers/calculator.c',
    'providers/clipboard.c',
    'providers/dates.c',
    'providers/emoji.c',
    'providers/files.c',
    'providers/notes.c',
    'providers/quicklinks.c',
    'providers/shell.c',
    'providers/system.c',
    'providers/units.c',
    'providers/web.c',
    resources,
  ],
  include_directories: [config_inc, koi_launcher_inc],
  dependencies: koi_launcher_deps,
)

koi_launcher = executable(
  'koi-launcher',
  sources: ['main.c'],
  include_directories: config_inc,
  dependencies: koi_launcher_deps,
  # Whole: nothing calls into the resources by name, so a plain link
  # would leave them out
  link_whole: koi_launcher_core,
  install: true,
)
