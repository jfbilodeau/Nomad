---
description: 'Nomad SDK project configuration, API discovery, commands, and validation.'
applyTo: '**/*.nomad,**/nomad.toml,**/module.toml'
---

# Nomad SDK

Use these instructions for Nomad applications and SDK modules, alongside the
[language instructions](nomad-language.instructions.md). Do not apply C++ engine
build steps to a script-only application change.

## Find the project and SDK

- Find the relevant `nomad.toml`, or `module.toml` for module work. Resolve the
  configured source and test roots before adding files; do not assume the
  current directory or `res/scripts` is the correct root.
- Prefer the project's existing `nomadw.cmd` on Windows or `nomadw` on Unix.
  Run it from the project root. Otherwise use the intended installed SDK's
  `nomad` tools, and inspect their version.
- The project wrapper selects the exact `nomad.version`. Ordinary development
  commands accept compatible SDKs meeting that minimum; packaging requires
  an exact runtime-bundle version match.
- Respect `NOMAD_DOWNLOAD_POLICY` and existing SDK selection. Do not silently
  approve downloads, change the version requirement, or switch SDKs to hide a
  validation failure.

## Project configuration

- Read the [configuration guide](../../docs/configuration.md) before changing
  manifests. Keep unrelated project settings intact.
- `scripts.directories` and `tests.directories` are project-relative.
  Game asset paths are relative to `resources.directory`; changing that
  resource directory does not move the script roots.
- `nomad.modules` is explicit and required. There is no implicit game module.
  Dependencies load automatically, but unrelated APIs do not: for example,
  selecting `game` loads `system`, not `log`.
- Module names do not automatically create language namespaces. Public names
  come from the actual declarations.
- The game module declares root-level `Entity` and `Scene` types.
  Creation handlers use `Entity.OnCreation` and `Scene.OnCreation`;
  named initializers take one explicit argument of the matching type.
  Movement arrival handlers use `Entity.OnArrival` and receive the
  arriving Entity as `this`.
  For multi-entity movement, iterate `Entity[]`; do not emit `other.moveTo`
  or `other.moveToThen`.
  Animation completion uses `Entity.OnAnimationEnd` with the animated
  Entity as `this`. For multiple entities, iterate `Entity[]`; do not emit
  `other.playAnimation` or `other.playAnimationAndThen`.
  Movement, playback, body setup, tracked velocity, and sprite-anchor actions
  use typed Entity members, not ambient `this.*`/`other.*` function names.
  A typed Entity `this` in class methods and messages uses ordinary member calls.
  There is no ambient `other` context, dynamic variable, or function family.
  Use explicit Entity references and Entity[] loops. Collision handlers use
  `Entity.OnBeginCollision`/`Entity.OnEndCollision` with `other:Entity[]`.
  Entity layer, text, selected-sprite information, and movement queries are
  available directly on the receiver. Text alignment remains a separate legacy API.
  Use `spriteName` to select a sprite and `textFont`/`text` to display text;
  do not emit the removed `this.setSprite`, `this.setText`, or dynamic
  animation/body/geometry/presentation/text property names. Use
  `setVelocityX`/`setVelocityY` for tracked axis writes; direct velocity-field
  edits do not refresh physics.
  Use explicit references, a message's `this`, or captures to access instances.
  Do not emit `game.entity`, `game.scene`, or hub-qualified Entity/Scene types.
- Game entry functions take no arguments and return `void`; `game.entry`
  defaults to `main`. Preserve the configured entry and script-derived names.
- Do not disable assertions, omit failing sources, alter resource exclusions,
  or edit consuming scripts merely to conceal a regression.

## Discover APIs rather than guessing

- For external applications, use the selected SDK's module declarations and
  documentation as the API authority. Main-branch sources and the documentation
  site may describe a different version.
- In this source repository, inspect the relevant
  [module scripts](../../modules) and existing call sites. In an installed SDK,
  module declarations live under each module's `scripts` directory.
- Check exact callable names, argument order/types, callback signatures,
  property mutability, and object-lifetime contracts before using an API.
  A declared foreign member is not an invitation to invent a native
  implementation.
- Consult [runtime modules](../../docs/modules.md),
  [game APIs](../../docs/nomad-game.md), and other module guides as needed.
  `nomadc docs --output <file>` can export the current project's registered API
  without running its scripts. Do not hand-maintain copies of generated API
  documentation.

## Validate the actual change

From the project root, use the appropriate command:

| Purpose | Windows wrapper | Unix wrapper |
| --- | --- | --- |
| Check scripts and project resources | `.\nomadw.cmd check` | `./nomadw check` |
| Run application tests | `.\nomadw.cmd test` | `./nomadw test` |
| Run the application | `.\nomadw.cmd run` | `./nomadw run` |
| Preview package contents | `.\nomadw.cmd package --dry-run` | `./nomadw package --dry-run` |

- Without a wrapper, use the corresponding `nomad` command and an explicit
  target directory when needed. See the [CLI reference](../../docs/cli.md).
- Add focused behavioral tests in the configured test roots where appropriate.
  Use [Nomad tests](../../docs/nomad-test.md) through the regular runtime, not a
  separate test runtime. `nomad test` selects the test module automatically.
  An empty suite fails; do not describe it as passing.
- Module tests require a built/staged module with its native library. A
  source-only module directory is not an executable test target.
- `nomadc check <path>` checks explicit scripts without executing them, but is
  not a substitute for project-aware resource checks or behavioral tests.
- Do not launch gameplay or create packages just to prove compilation.
  Report compilation, tests, and interactive runtime validation separately.
- For native module or binding changes, also follow the
  [embedding guide](../../docs/embedding.md) and repository build/test
  instructions. Script checks alone do not validate changed C++ code.
