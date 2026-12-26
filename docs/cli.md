# CLI reference

The project manager and compiler use `program <verb> [arguments] [options]`.
`--help`/`-h` and `--version`/`-v` are standalone top-level actions.
`help [verb]` and `version` are also verbs. Use `<verb> --help` for
command-specific help. Options belong to individual verbs.

## Project manager

| Command | Behavior |
| --- | --- |
| `nomad init [directory]` | Create a minimal project; refuse to overwrite generated files. |
| `nomad check [directory]` | Validate project scripts and sprite packing through the sibling `nomadc`. |
| `nomad run [directory] [--debug\|--no-debug] [-- application-arguments...]` | Launch the sibling runtime from the project root, forwarding application arguments unchanged. |
| `nomad test [directory] [-- application-arguments...]` | Run an application's or built/staged module's selected tests through the sibling runtime. |
| `nomad package [directory] [--force] [--dry-run]` | Create a standalone game ZIP using the included runtime bundle. |
| `nomad generate-bindings <module-directory> [--output <directory>] [--sdk <directory>] [--check]` | Generate experimental C++ enum, class, struct, delegate, and hub interfaces from module scripts. |
| `nomad version` | Print the SDK version. |

Project discovery searches the requested directory and its parents for
`nomad.toml`. Commands reject projects requiring a newer SDK.
Packaging additionally requires an exact match between the runtime bundle
version and `nomad.version`.

`check`, `run`, `test`, and `package` accept `--assertions` or `--no-assertions` to
override `compiler.assertions`. They are mutually exclusive. Assertions default
to enabled during development and disabled when packaging; an explicit TOML
setting applies to both. For example:

```console
nomad run --no-assertions
nomad package --assertions
```

Packages retain unchanged sources and record the selected assertion setting in
their configuration for compilation at startup.

For `run`, the first `--` ends launcher options. Everything after it, including
option-looking strings, belongs to the application. With `os` selected,
scripts read these strings through `os.argv`; the executable, project directory,
launcher options, and separator are excluded. For example,
`nomad run --debug -- "Player One" --help` supplies two application arguments.
`test` forwards application arguments the same way and preserves the test
runner's process status. Existing project wrappers forward `test` without a
separate test implementation.

Test targets use the nearest `nomad.toml` or `module.toml`, default to the
target's `tests` directory, and load dependencies from the SDK. Ordinary source
declarations are compiled, but application entry bodies and the game loop do
not run. A module target must contain its built native library; source-only
module targets and packaged project configurations are rejected. See the
[test module](nomad-test.md) for directory selection and failure behavior.

`package --dry-run` lists the selected files without writing a package.
Resources are selected using `package.exclude`. Output is named
`<project.executable>-<platform>-<project.version>.zip`.
Entries are sorted with normalized timestamps and permissions.
`--force` (`-f`) replaces only the matching archive, preserving other output files.
Cross-target runtime selection is not supported.

### Experimental module bindings

`generate-bindings` reads `module.toml` and the module's scripts without running
them or loading native modules. Pass `--sdk <directory>` when the scripts depend
on other SDK modules.

`foreign class` interfaces can be analyzed directly from source without a built
native module. Their generated direct-native bindings provide type registration
and member binding entry points for the owning C++ implementation. Referenced
dependency interfaces do not require loading their native libraries either.
Executable compilation still requires the real native type factories and
implementations.

Hub declarations also generate concrete `<Name>HubInstance<Native>` adapters
that own a native implementation and delegate to its methods with compile-time
signature checks. Source-only generation does not construct these instances or
run their initialization.

The default output is `<module-directory>/generated`. An explicit `--output` is
relative to the current working directory. Commit the generated files:

- `include/nomad/generated/<module-name>/Bindings.hpp`
- `src/Bindings.cpp`
- `src/ModuleBindings.cpp`
- `nomad-module.cmake`

The owning native module uses `nomad_add_module_bindings(target)` from the
generated inventory for automatic registration, required implementation wiring,
and strict linking. Ordinary C++ consumers use
`NOMAD_BINDING_SOURCES`; do not combine several module-registration exports in
one target.

Supported declarations are enums, classes, structs, named delegates, and hubs. Fields,
properties, methods/functions, and constructor overloads expose typed C++
interfaces. Signatures support primitive, string, enum, class-reference, named
delegate, complete struct values, and writable one-dimensional arrays with
non-array elements. `T[]` and `Array1<T>` use the existing `Array1dObjectRef`
in C++; they do not produce a separate collection wrapper. Generated type wrappers are trusted host interfaces:
private fields, properties, methods, constructors, and setters are accessible
from C++; Nomad source visibility is unchanged. Generated method and hub-function
calls use `invoke` followed by the capitalized member name, such as
`invokeSetVelocity`, without an inserted underscore. Field/property accessors
retain `get`/`set` names; constructors retain `create`. Referenced dependency types
are included without exporting unrelated
dependency APIs.

Anonymous callback signatures, other generic value types, read-only/multidimensional/
nested arrays, and stored hub struct variables are unsupported;
hub properties/functions can carry structs. Foreign declarations written in Nomad
are available to source analysis. Foreign class and public hub callables also
produce typed helpers and required C++ implementation entry points,
including trusted binding of private class constructors/methods and setters.
Public foreign hub function templates require generated specialization-factory
definitions rather than concrete invocation wrappers.
Generation does not load C++-only declarations. Existing primitive/enum
configuration classes retain their previous generated interface. See
[implementation bindings](embedding.md#generated-implementation-binding-helpers)
for callback types, ownership, and current limits.

Array references preserve shared mutable storage and are checked against the
expected element type and runtime at native boundaries. Null C++ references
are rejected; an ordinary zero-length array remains valid. Overloads whose
different array element types produce the same C++ signature are rejected
during generation.

`--check` reports stale or missing generated files with a nonzero exit code
without writing anything. Generation preserves unrelated output files and rejects
unsafe output paths or name collisions. CMake does not run generation automatically.
Including the generated inventory makes stale source inputs or changed generated
files a configuration/build error. Missing required C++ definitions fail native
linking; incompatible definitions fail C++ compilation.
See [embedding](embedding.md#experimental-generated-script-bindings) for CMake
integration and wrapper usage.

Packaging automatically packs raw sprites; see [Sprites](sprites.md#source-and-compiled-sprite-roots).

## Compiler

| Command | Behavior |
| --- | --- |
| `nomadc check [path]` | Compile-check without running scripts or opening a window. |
| `nomadc dump [path] [--function <name>]` | Print VM instructions as text without execution. |
| `nomadc docs [path] --output <file>` | Generate language and engine API Markdown. `-o` aliases `--output`. |
| `nomadc textmate [path] --output <file>` | Generate the TextMate syntax grammar without executing scripts. |
| `nomadc version` | Print the compiler version. |

A path may name one `.nomad` file or a directory to compile recursively.
Without a path, the compiler discovers the current project and uses its
resource directory. Project modules supply their own validation rules. For
game projects, checks require `game.entry` to exist, take no arguments, and
return `void`.

Checks expose the configured module APIs without opening a window or executing
scripts. Diagnostics include source locations; errors return a nonzero exit code.

`check` and `dump` accept `--assertions` and `--no-assertions`, with the same
precedence as project-manager commands. Disabling assertions does not suppress
syntax or type errors in their conditions.

Instruction dumps include script functions, methods, constructors, and generated
class initializers. `--function` limits the dump to a named free function.

Generated API Markdown includes registered types, constructors, variables, properties, methods,
and functions. Documentation generation does not execute scripts.

Project-aware checks also validate sprites and report packing results; see
[Inspect packing](sprites.md#inspect-packing).
An explicit `nomadc check <path>` remains a script-only check.

## Language server

`nomad-lsp` is a separate application. Run it with `--stdio` or no arguments to
serve LSP over standard input/output; logs go to standard error.
`--help`/`-h` prints usage and `--version`/`-v` prints the version.

It provides diagnostics, completion, hover documentation, and signature help using
the nearest project configuration and unsaved editor changes. Scripts are not
executed, but analysis can load trusted native modules. See the
[VS Code extension guide](https://github.com/jfbilodeau/Nomad/blob/main/editor/README.md)
for setup and current limitations.

## Runtime

`nomad-runtime` takes options without a command verb. With no arguments it
discovers the project from the current directory. `--help` or `-h` prints its
host options without loading a project. Additional module-owned options are
accepted before `--`; registered host options still require valid values.

`nomad-runtime` discovers the current project's configuration, initializes scripts,
and invokes its runnable module. The game module executes `game.entry` (default
`main`) before entering its event loop. `--project-path <directory-or-nomad.toml>` selects a project
instead of discovering one from the current directory. Resource paths are
resolved from that project's configuration. `--debug` enables the debug console and physics debug drawing;
`--no-debug` disables project-configured debug mode. Neither option changes logging settings.

`--assertions` and `--no-assertions` override assertion compilation for this
launch, independently of debug mode. They also work with packaged executables.

`--test` selects module-owned test mode and the regular Nomad test runner.
`--project-path` then accepts an application or built/staged module directory,
or its manifest. Each module handles its own test initialization; the host
contains no game-specific startup path. Test mode runs selected test
registration entries, not ordinary application entry bodies.

Direct launches accept application arguments after `--` as well:
`nomad-runtime --project-path MyProject -- "Player One" --help`.
Packaged executables use the same convention: `MyGame -- "Player One" --help`.
After the separator, `--help`, `--project-path`, `--debug`, `--no-debug`,
`--assertions`, `--no-assertions`, and `--test` are
application data, not runtime options. Without `--`, `os.argv` is empty.
See [os](nomad-os.md) for startup environment and path snapshots.

See the [debugging guide](debugging.md) for runtime logs, console controls,
physics debug drawing, and persisted settings.
