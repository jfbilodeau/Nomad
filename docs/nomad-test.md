# Test module

The `test` module runs named Nomad cases without opening a game window. It loads
`collections` and `system` automatically.

## Configure a test project

For now, use a separate project configuration that selects only test sources:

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

There is no `nomad test` command or automatic test-directory discovery yet.
The selected application script roots must contain registration files, not
ordinary application startup files. Do not select `game` alongside `test`:
both modules supply application runners.

Applications and modules can now configure separate
[test-source directories](configuration.md#test-directories). Ordinary checks,
runs, and packages omit those paths; opt-in host loading can load them
independently. The separate runnable project above uses `cases`, outside the
default `tests` directory, until CLI test-mode selection is available.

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

All selected application file entries run before any registered case executes.
Helpers, module file entries, and the case closures are not run as registration
entries. Registration files take no parameters and return nothing. Case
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
The module invokes `test.run` once on the ordinary application's VM.

The repository's initial arithmetic and control-flow cases are in
`tests/nomad`. They supplement the existing C++ tests; no C++ coverage has been
retired by this initial module.
