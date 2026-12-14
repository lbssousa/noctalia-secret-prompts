project('noctalia-secret-prompts', 'cpp',
  version: '1.1.0',
  license: 'MIT',
  default_options: ['cpp_std=c++23', 'warning_level=3', 'b_ndebug=false'],
)

add_project_arguments(
  '-DSECRET_PROMPTS_VERSION="@0@"'.format(meson.project_version()),
  '-DSECRET_TOOL_PATH="@0@"'.format(get_option('secret_tool')),
  '-DSSH_KEYGEN_PATH="@0@"'.format(get_option('ssh_keygen')),
  language: 'cpp',
)

core = static_library('secret_prompts_core',
  sources: files(
    'src/assuan_session.cpp',
    'src/askpass_plan.cpp',
    'src/keyring.cpp',
    'src/process.cpp',
    'src/prompt_bridge.cpp',
    'src/sk_helper.cpp',
    'src/ssh_key.cpp',
  ),
  include_directories: include_directories('src'),
)

pinentry = executable('noctalia-pinentry',
  sources: files('src/pinentry_main.cpp'),
  include_directories: include_directories('src'),
  link_with: core,
  install: true,
)

askpass = executable('noctalia-askpass',
  sources: files('src/askpass_main.cpp'),
  include_directories: include_directories('src'),
  link_with: core,
  install: true,
)

test_inc = include_directories('src', 'tests')
foreach name : ['assuan_session', 'askpass_plan', 'prompt_bridge', 'sk_helper', 'ssh_key']
  test(name, executable(name + '_test',
    sources: files('tests/' + name + '_test.cpp'),
    include_directories: test_inc,
    link_with: core,
  ))
endforeach

# The real programs against a fake shell and a fake secret-tool. Uses the real ssh-keygen.
test('keyring', find_program('python3'),
  args: [files('tests/keyring_test.py'), pinentry, askpass],
  timeout: 120,
)
