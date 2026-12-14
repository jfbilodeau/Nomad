# Runtime modules

Modules add native types, functions, and application services to the scripting
language. Select the modules a project needs; their APIs become available to
scripts, the compiler, and editor diagnostics.

Nomad projects select native modules in `nomad.toml`:

```toml
[nomad]
version = "0.1.8"
modules = ["game"]
```

The SDK provides:

| Module | Features |
| --- | --- |
| [collections](nomad-collections.md) | Typed lists, key/value pairs, and string-keyed maps with indexed access. |
| [log](nomad-log.md) | Structured logging through the open `log` hub. |
| [system](nomad-system.md) | Math functions, conversions, callable discovery, and orderly shutdown. |
| [game](nomad-game.md) | Windows, input, graphics, audio, scenes, entities, and game resources. Requires `system`. |
| [os](nomad-os.md) | Startup arguments, environment, platform and architecture enums, and paths through the `os` hub. Requires `collections`. |
| [test](nomad-test.md) | Named test cases and nonfatal expectations without a game loop. Requires `collections` and `system`. |

Dependencies are selected automatically. Listing only `game` also
loads `system`. A system-only project can select `["system"]`
without opening a game window. An empty list selects only the fundamental
language runtime, including built-in strings, fixed-size arrays, and `print`.

`log` is independent of the other modules. Select it explicitly for structured
logging; neither `system` nor `game` loads it automatically.

Selecting `os` automatically loads `collections`. It does not require
the game or system modules and does not open a window.

`nomad.modules` is required in development and packaged configurations.
There is no implicit module.

## SDK modules

Development commands use the modules in the selected SDK:

```text
modules/
  game/
    module.toml
    scripts/
  system/
    module.toml
```

Each module directory contains its native library, supporting libraries,
packaging inventory, licenses, and a `module.toml` manifest. For example:

```toml
schema = 1

[module]
name = "game"

[nomad]
modules = ["system"]
```

Module names start with a lowercase ASCII letter and contain only lowercase
ASCII letters, digits, and hyphens. Names do not contain paths or extensions.
Native filenames include a `.nomad` marker before the platform extension:
`game.nomad.dll` on Windows, `libgame.nomad.so` on Linux, and
`libgame.nomad.dylib` on macOS.

Keep each module's libraries and supporting files together when moving an SDK
or package. Use `--project-path` to launch a project from another directory.

Modules must be built for the same Nomad SDK, platform, architecture, and
compatible compiler/runtime settings. Native modules execute trusted native
code; only use SDKs and modules you trust.

The loader does not negotiate native C++ ABI versions.

## Native configuration entry

A module exports one `configureModule(ModuleContext*, ModuleCallbacks*)`
function. During configuration it registers runtime APIs, compiler extensions,
binding setup, and optional tooling services. It supplies up to three lifecycle
callbacks: `preRun(VirtualMachine&)`, `run(VirtualMachine&)`, and `shutdown()`.
Only the main module supplies `run`.

The host creates, owns, and passes its execution VM to pre-run and run; modules
only borrow it. Analysis and packaging do not invoke these execution callbacks.
Generated bindings supply a namespaced `configureBindings(context)` helper for
the module to call during configuration, not a separate export.
It provides a module-owned `ModuleBindings` implementation through
`context.tools.setBindings(bindings)`. The host borrows the instance; keep it
alive through binding release and until the module library is unloaded.
The former `registerModule` and `getModuleBindings` exports are unsupported.

Binding support is separate from the four lifecycle stages. The host invokes
`bindImplementations(Runtime&)` after declarations and before parsing bodies,
then `registerBindings(Runtime&)` after successful compilation, including
analysis. Following successful registration, `releaseBindings() noexcept` runs
once at host teardown, after Runtime and callback destruction and before library
unload; it must not access the destroyed Runtime. Modules without binding support
do not provide an instance.

Compiler hooks use the supplied Compiler's extension API. Exit notifications,
resource checks, and packaging are optional configuration services, not
additional lifecycle entry points.

`Module.hpp` declares this lifecycle entry and callback table. `ModuleContext`
holds configuration data and a borrowed `ModuleHostTools& tools`, not operation
fields. Use `tools.getRuntime()`, `getCompiler()`, and `getLogger()` for host
services, and `requestExit()`/`pollExit()` for orderly shutdown.
Configure optional services with `setExitNotification(...)`,
`setResourceCheck(...)`, and `setPackageHandler(...)`.
The host owns the tools; modules must not retain them beyond the host session.

Packaging receives a data-only `ModulePackageContext` with a borrowed
`ModulePackageTools& tools`. Its methods provide file/directory copying, file
writing, generated-file reservation, and resource exclusion checks.
Packaging has no Runtime or Compiler; requesting either through host tools
raises `ModuleException`. Native modules must be rebuilt for this context ABI.

## Module scripts

A native module can supply `.nomad` files under its fixed `scripts/` directory.
The directory is optional, must remain inside the module, and cannot be changed
through the manifest. Application roots remain configurable through
`scripts.directories`.

Selected modules and their transitive dependencies contribute their scripts
automatically to compilation, checking, instruction dumps, documentation, and
editor analysis. Discovery is recursive; overlapping application roots do not
load the same module file twice. Conflicting script names or module ownership
are errors.

Modules do not add a language namespace. Public functions, hubs,
classes, and enums keep their authored names and normal conflict rules.
Qualifying public APIs with a hub is recommended, not required. Module file
bodies are internal; declare a public function for callable helpers. Merely
loading or compiling a module does not execute its file bodies.

Modules may configure `[tests].directories` in `module.toml`, using the same
relative-directory rules as an application's test configuration. The default
is `["tests"]`. These paths are excluded from ordinary module script loading
and application packaging, including when nested below `scripts`. Opt-in source
loading selects one target module's tests, not its dependencies' tests. See
[Test directories](configuration.md#test-directories) and
[running module tests](nomad-test.md#run-module-tests).

## Ordering and startup

Nomad visits the requested modules in listed order, visits their dependencies
in manifest order, and initializes dependencies before their dependents.
Shared dependencies are initialized once. Missing modules, invalid manifests,
and dependency cycles are errors.

Modules configure the host's Runtime and Compiler during configuration. The host
then compiles scripts normally; modules do not invoke or wrap that compilation.

On the first execution request, the host validates native bindings and calls
optional module pre-run callbacks in dependency order. It then initializes
Nomad scripts and invokes the runnable module. Pre-run runs once per host
session, not after every compilation. Analysis, documentation generation, and
failed compilation do not invoke it.

Pre-run failure prevents script initialization and execution and cannot be
retried on that host. A pre-run shutdown request also prevents script
initialization and execution. Shutdown still runs in reverse module order.

The host supplies its VM to Game's pre-run callback. In application mode Game
then loads sprites and publishes the complete source Sprite descriptor batch,
before application initializers. Compilation does not load or publish sprites.
Resource failures are reported during pre-run rather than compilation.

All modules in a running or analyzed application share one Runtime. Embedding
hosts allow one active application/analysis module session per process; end that
session before starting another. Generated binding contracts are validated
automatically after successful compilation when configured by their module.
This validation does not execute script code.
Generated native modules also wire their required foreign implementations
automatically before function-body parsing. Their CMake integration rejects
stale generation and missing native definitions; see
[required implementations](embedding.md#required-module-implementations).

Exactly one configured module must provide a run callback to run an application.
Each runnable module owns its entry convention. The game module executes
`game.entry` (default `main`), which must take no arguments and return `void`,
then runs its main-thread event loop. API-only modules such as `system`
do not provide a runnable entry.
The `test` module instead runs registration file entries followed by their named
cases. For ordinary `run`, select it in a separate test-project configuration,
not alongside `game`.

`nomad test` loads modules in `Test` mode, with the same host-owned Runtime and
application VM used for execution. Modules own their test initialization and
must not register their ordinary application runner in this mode. The test
module supplies the run callback; the game module initializes headlessly and
does not launch its entry or event loop. The host applies the same module
callbacks and compilation rules without game-specific handling.

`system.exit` requests orderly shutdown after the current script invocation.

See [CLI](cli.md#runtime) for project selection and module options.
Startup errors produce a nonzero process exit status.

## Checking and editor diagnostics

The compiler and language server use the project's resolved modules and
configuration to expose the same script API as the running application.
They do not execute scripts or start the application loop.

Opening a project for analysis can load its configured native modules. Do not
enable language-server analysis for projects or SDKs you do not trust.

## Packaging

`nomad package` includes only the requested modules, their transitive module
dependencies, and required native libraries. It does not include every module
installed in the SDK.

The packaged `nomad.toml` contains the complete resolved module list in startup
order. Each module retains its native library, `module.toml`, and optional
`scripts/` directory under `modules/<name>/`. Shared native dependencies and
licenses remain at the application root.

Packaged applications resolve modules and their script directories from these
package-local manifests, without falling back to an SDK. Application script
directories do not need to list module sources, and resource exclusions do not
remove them.

Modules can transform their release settings and contribute files. Conflicting
outputs or failed contributions abort packaging. Packaging and dry runs do not
execute scripts. See [Sprites](sprites.md#source-and-compiled-sprite-roots) for
automatic sprite packing.
