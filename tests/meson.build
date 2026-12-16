# Dates and units are written in English and days are 24 hours long
test_env = ['LC_ALL=C.UTF-8', 'TZ=UTC']

foreach name : ['fuzzy', 'calc', 'units', 'dates', 'history']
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
