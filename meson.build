project(
  'koi-launcher',
  'c',
  version: '0.1.0',
  license: 'GPL-3.0-or-later',
  meson_version: '>= 1.0.0',
  default_options: [
    'c_std=gnu11',
    'warning_level=2',
    'buildtype=debugoptimized',
  ],
)

gnome = import('gnome')

prefix = get_option('prefix')
bindir = prefix / get_option('bindir')
datadir = prefix / get_option('datadir')

# GLib 2.68: g_string_replace, g_time_zone_new_identifier
glib = dependency('glib-2.0', version: '>= 2.68.0')
gio_unix = dependency('gio-unix-2.0', version: '>= 2.68.0')
gtk = dependency('gtk+-3.0', version: '>= 3.24.0')
# The X11 backend: window properties for the compositor, xdotool pasting
gdk_x11 = dependency('gdk-x11-3.0', version: '>= 3.24.0')
# 0.6: gtk_layer_set_keyboard_mode
gtk_layer_shell = dependency('gtk-layer-shell-0', version: '>= 0.6.0')
libm = meson.get_compiler('c').find_library('m', required: false)

conf = configuration_data()
conf.set_quoted('PACKAGE_VERSION', meson.project_version())
configure_file(output: 'config.h', configuration: conf)

config_inc = include_directories('.')

add_project_arguments(
  '-DG_LOG_DOMAIN="koi-launcher"',
  '-Wno-unused-parameter',
  language: 'c',
)

subdir('data')
subdir('src')
subdir('tests')
