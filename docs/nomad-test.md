# Test module

The `test` module runs named Nomad cases without opening a game window. It loads
`collections` and `system` automatically.

## Run application tests

Put registration files under the application's `tests` directory, then run:

```console
nomad test path-to-project
nomad test path-to-project --no-assertions
nomadw test
```

The command adds the `test` module automatically. It compiles ordinary
application/module declarations together with the selected target's tests, then
executes only the selected test-file entries and their registered cases.
Application entry bodies and dependency tests do not run. Ordinary hub and
class initialization still occurs.

Configure other roots with [tests.directories](configuration.md#test-directories).
An empty or absent default test directory produces the ordinary empty-suite
failure. Explicitly configured missing directories are errors.

Modules are loaded in `Test` mode and are responsible for their test
initialization. The game module supplies its APIs headlessly without running
the application entry or event loop. `expect` continues to work independently
of assertion compilation.

The runtime also supports direct launches:

```console
nomad-runtime --test --project-path path-to-project
```

Both launchers accept application arguments after `--`. With `os` selected,
cases can inspect them through `os.argv`. Test failures and compilation errors
produce a nonzero process exit status, including through project wrappers.

## Run module tests

Pass a built/staged module directory containing `module.toml`, its native
library, ordinary `scripts`, and configured test roots:

```console
nomad test path-to-built-module
nomad test path-to-built-module/module.toml
```

Only that module's tests are selected. Its dependencies and the framework
dependencies are resolved from the running SDK, with the supplied target
module taking precedence over an SDK copy of the same name.
Native libraries must match that SDK's platform and compiler/runtime ABI.
Source-only module directories without their built native library are
rejected; there is no native-library fallback.

Target discovery walks up from the requested directory, selecting the nearest
`nomad.toml` or `module.toml`. If both are present in one directory, select the
desired manifest explicitly. Packaged application configurations cannot be
used as development test targets.

## Standalone test projects

The explicit test-only application workflow remains available:

```toml
schema = 1

[project]
name = "Language tests"
identifier = "org.example.language-tests"
version = "0.1.0"
executable = "language-tests"

[nomad]
version = "0.2.0"
modules = ["test"]

[scripts]
directories = ["cases"]
```

Save registration files under `cases`, then use the ordinary commands:

```console
nomad check path-to-test-project
nomad run path-to-test-project
```

This ordinary `run` workflow treats application script roots as registration
files and must not include ordinary application startup bodies. Do not select
`game` alongside `test` for ordinary `run`: both supply application runners in
that mode. Use `nomad test` to test an existing game project instead.

## Register cases

Each selected file's body registers cases through the ordinary `it` function:

```nomad
base = 20

it "adds integers using captured values" fun
    expect base + 22 == 42
    expect base > 0 "the base is positive"
end

it "sums a range of values" fun
    total = 0
    for value in range 1 4
        total = total + value
    end

    expect total == 6
end
```

Write each name as a present-tense behavior that completes the sentence
"it ...", rather than naming the language feature used by the case.

All selected registration file entries run before any registered case executes.
Helpers, ordinary application/module entries, and the case closures are not run
as registration entries by `nomad test`. Registration files take no parameters
and return nothing. Case
closures also take no parameters and return nothing; they may retain captured
values. Cases execute sequentially in registration order.

Register cases from file bodies, not while iterating the running suite. Ordinary
list mutation and closure ownership rules apply. Runtime and hub state are
shared across cases; each case has its own locals, but the runner does not reset
application state.

## Expectations and results

`expect condition` and `expect condition "description"` record a check. A false
condition reports the caller's basename and 1-based line, marks the case failed,
and continues through the rest of that case and subsequent cases.

For example:

```text
arithmetic.nomad:8: FAIL adds integers using captured values: the base is positive
FAIL adds integers using captured values
PASS sums a range of values
Tests: 2; passed: 1; failed: 1; expectations: 3; failed expectations: 1
```

A false expectation outside a running case is reported as a `<suite>` failure.
It still causes a failing process result, even if all cases pass. A suite with
no registered cases reports `No tests registered.` and fails.

The runner returns process status `0` when every expectation passes and at least
one case is registered; otherwise it returns `1`.

Expectations remain active with `--no-assertions`. Ordinary `assert` statements
retain their normal compiler settings and fatal behavior. Unexpected runtime
errors also stop the run; the runner does not catch errors and continue on a
faulted VM.

## Test hub

The `test` hub exposes:

| Member | Meaning |
| --- | --- |
| `count` | Number of registered cases. |
| `expectationCount` | Total checks, including checks outside cases. |
| `failureCount` | Total failed expectations. |
| `passedCount` | Cases completed without failed expectations. |
| `failedCount` | Cases completed with failed expectations. |

`test.TestInstance` holds a case's name, `test.TestCallback` closure, and completed
expectation/failure counts. `test.TestScript` describes registration file entries.
The module invokes `test.run` once on the host's ordinary VM. Test mode uses the
selected source owner and entry-identity prefix to filter compiled closures;
it does not create another Runtime or VM.

The repository's manually runnable test project is in `tests/nomad`. Its
`nomad.toml` uses the default `tests` directory for language and public-API
behavior cases under `tests/nomad/tests`, organized into `language`, `collections`,
and `system` subdirectories. Test discovery includes these subdirectories
automatically. Supporting sources under
`tests/nomad/scripts` provide declarations and callable entry fixtures. Their
entry bodies run only when a case calls them. Run the project from the repository
root with a matching built SDK:

```console
nomad test tests/nomad
```

Inside `tests/nomad`, run `nomad test` without a directory argument.

CI runs the same command with the just-built SDK on Windows and Ubuntu,
independently of CTest. No module-test staging is required. The source project
complements the remaining C++ host-API, diagnostic, ownership, and low-level
contract tests.

Cases can use [system.objectCount](nomad-system.md#object-count) snapshots around
completed function calls to check for unexpected retained objects. The count is
process-wide and available in every build; no separate leak-checking syntax is
required.
