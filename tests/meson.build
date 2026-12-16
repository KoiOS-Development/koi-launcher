# Dates and units are written in English and days are 24 hours long
test_env = ['LC_ALL=C.UTF-8', 'TZ=UTC']

foreach name : ['fuzzy', 'calc', 'units', 'dates', 'history', 'text']
  test(
    name,
    executable(
      'test-' + name,
      'test-' + name + '.c',
      include_directories: [config_inc, koi_launcher_inc],
      dependencies: koi_launcher_deps,
      link_with: koi_launcher_core,
    ),
    env: test_env,
  )
endforeach

# Day counts in a zone with daylight saving (23- and 25-hour days)
test(
  'dates-dst',
  executable(
    'test-dates-dst',
    'test-dates-dst.c',
    include_directories: [config_inc, koi_launcher_inc],
    dependencies: koi_launcher_deps,
    link_with: koi_launcher_core,
  ),
  env: ['LC_ALL=C.UTF-8', 'TZ=Europe/Berlin'],
)

desktop_file_validate = find_program('desktop-file-validate', required: false)
if desktop_file_validate.found()
  test('desktop-file', desktop_file_validate, args: [desktop_file])
  test('autostart-file', desktop_file_validate, args: [autostart_file])
endif

# --version prints the version from meson.build, without a display or D-Bus
test(
  'version',
  find_program('sh'),
  args: [
    '-c', '"$1" --version | head -1 | grep -qx "koi-launcher $2"',
    'sh', koi_launcher, meson.project_version(),
  ],
)

appstreamcli = find_program('appstreamcli', required: false)
if appstreamcli.found()
  test('metainfo', appstreamcli, args: ['validate', '--no-net', metainfo_file])
endif

# The man page names the version in meson.build, and has no troff errors
test(
  'man-page-version',
  find_program('grep'),
  args: ['-q', '^\\.TH .* "koi-launcher ' + meson.project_version() + '"', man_page],
)
man = find_program('man', required: false)
if man.found()
  test(
    'man-page',
    find_program('sh'),
    args: [
      '-c', 'out=$(LC_ALL=C.UTF-8 MANWIDTH=80 "$1" --warnings -E UTF-8 -l "$2" 2>&1 >/dev/null); [ -z "$out" ] || { echo "$out"; exit 1; }',
      'sh', man.full_path(), man_page,
    ],
  )
endif
