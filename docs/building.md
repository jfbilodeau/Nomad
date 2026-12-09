# Building from source

Building Nomad requires:

- CMake 3.30 or newer.
- A C++20 compiler.
- Visual Studio 2022 with C++ tools on Windows, or Ninja and GCC/Clang on Linux.

Dependencies are pinned and downloaded by CMake during configuration.

CI temporarily uses CMake 4.4.5, which is also recommended for local builds.
CMake 4.5.0 cannot configure the bundled Boost.Locale release.

## Windows

```console
cmake --preset windows-debug
cmake --build --preset windows-debug
ctest --preset windows-debug
```

## Linux

```console
cmake --preset linux-debug
cmake --build --preset linux-debug
ctest --preset linux-debug
```

Optimized `windows-release` and `linux-release` presets are also available.
Linux developers can use `linux-sanitizers` for AddressSanitizer and
UndefinedBehaviorSanitizer builds.

VS Code tasks and launch configurations are included. Select the matching
CMake preset before building or debugging the runtime and tests.

The standard build presets build the enabled tools and tests together through
`nomad-development`. To build one target, add `--target <name>` to the build
command. Reuse the same preset and build directory for incremental builds.

## Running tests

The manually runnable Nomad test project is in `tests/nomad`, with its own
`nomad.toml` and language/public-API behavior cases under `tests/nomad/tests`.
From the repository root, use a matching built SDK:

```console
nomad test tests/nomad
```

Inside `tests/nomad`, run `nomad test` without a directory argument.

The [test module](nomad-test.md) uses the regular runtime and VM. CI runs this
same project after the build on Windows and Ubuntu, separately from CTest.
No module-test staging or extra build target is required. C++ suites retain
host-API, diagnostic, ownership, and low-level contract coverage.

Use **CMake: run unit tests** in VS Code to run the unit set together with the
unit-only preset matching the active configure preset. It is the default test
task. Each platform/configuration also has a `-unit` test preset, such as
`windows-debug-unit` or `linux-debug-unit`, which can be selected in CMake Tools.
Use **CMake: run tests** with the regular preset for the full test set.

The unit groups are `nomad_test_bindings`, `nomad_test_audio`,
`nomad_test_language`, `nomad_test_tooling`, `nomad_test_remaining`,
`nomad_test_game_state`, `nomad_test_game_storage`, `nomad_test_game_callbacks`,
and `nomad_test_game_startup`. The remaining group catches other suites and new
root-level cases. Game groups partition source-state, stored-object, other game
callbacks/services, and startup/support tests without duplicating cases.
The `unit` label also selects the separate value-cleanup contract test.

The integration test `nomad_foreign_binding_build_contract` builds an isolated
native module and runs it through the ordinary Nomad test runtime. It also checks
that missing implementations, incompatible signatures, and stale generated
bindings reject the native build.

Unit presets submit the complete unit set in one invocation, allowing up to four
concurrent processes. Selecting individual groups in separate invocations does
not parallelize those groups. Packaging and distribution tests remain serial.
Each unit group writes its own detailed `nomad_test_<group>-report.xml` in the
build's tests directory; assertion errors remain visible in the test output.
Binding assertion details also use `bindings-test-results.xml`.
Check the failed-test summary and detailed reports: a completed VS Code task
alone does not establish that every test passed.

The workspace CTest integration builds the required targets before testing.
Live-string allocation assertions require a Debug build.

For module tests, `ModuleTestFixture` owns one host and its test directory.
`start` destroys the previous session before creating its replacement; `reset`
ends it explicitly. Borrowed host/runtime/compiler/VM views expire at either
operation. Only one application/analysis module session can be active per
process. Tests requiring simultaneous independent module sessions need separate
processes. Language-only tests use the lightweight `LanguageTestFixture`;
`SystemLanguageTestFixture` explicitly loads the system module when a test needs
its source APIs. Data-table tests compile their functions together and then
execute each input separately, without sharing a Runtime between independent
test cases.

For a local language-server build, use the `nomad-lsp` target and follow the
[extension instructions](https://github.com/jfbilodeau/Nomad/blob/main/editor/README.md).
Configure with `-DNOMAD_BUILD_LSP=OFF` to omit it.
