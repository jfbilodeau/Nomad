---
name: nomad-development
description: 'Write, review, debug, and validate programs in the Nomad programming language (.nomad) using the Nomad SDK. Use for Nomad syntax, callbacks, game APIs, nomad.toml or module.toml configuration, SDK commands, and script regression tests. Not for HashiCorp Nomad, HCL, or deployment job specifications.'
---

# Nomad development

Use the existing Nomad compiler, project tools, and runtime. Prefer ordinary
language constructs and documented callable APIs over new syntax or special
runtime paths. Follow the user's approved scope; ask before making material
language, architecture, or behavioral decisions.

## 1. Establish the target

- Identify whether the task concerns an application, a native module, or the
  engine itself. Find the nearest relevant `nomad.toml` or `module.toml`.
- Read the manifest and affected sources. Identify source roots, test roots,
  selected modules, and any configured application entry.
- Find the project wrapper and required SDK version. For external projects,
  prefer that SDK's APIs over this repository's current source or website.
- Keep unrelated worktree changes intact. Do not install an SDK, approve
  downloads, or change SDK selection without the required permission.

## 2. Load only the relevant guidance

Read the [language instructions](../../instructions/nomad-language.instructions.md)
and [SDK instructions](../../instructions/nomad-sdk.instructions.md), then the
relevant references:

| Task | Reference |
| --- | --- |
| Syntax, types, hubs, structs, callbacks | [Language guide](../../../docs/language.md) |
| Manifests, paths, SDK/module selection | [Configuration](../../../docs/configuration.md) and [modules](../../../docs/modules.md) |
| Check, run, test, package, API export | [CLI](../../../docs/cli.md) |
| Behavioral regression coverage | [Test module](../../../docs/nomad-test.md) |
| Scenes, entities, input, game services | [Game module](../../../docs/nomad-game.md) |
| Resources | [Sprites](../../../docs/sprites.md), [audio](../../../docs/sound.md), or [text](../../../docs/text.md) |
| Runtime failures and interactive inspection | [Debugging](../../../docs/debugging.md) |
| C++ embedding or generated bindings | [Embedding](../../../docs/embedding.md) |

These links are relative to this repository's skill location. If the skill is
being used elsewhere, locate the matching installed SDK references instead of
assuming the same repository layout.

## 3. Verify the API and make the smallest change

- Inspect the relevant `.nomad` declarations in the selected SDK's module
  scripts, plus nearby working examples. For C++-only APIs, inspect their
  registration or export the registered API with that SDK's `nomadc docs`.
- Resolve exact signatures, module requirements, receiver context, callback
  argument order, visibility, and lifetime contracts before writing calls.
  Never invent an API because a similar name exists in another engine.
- Follow the surrounding code's naming and formatting. Avoid unrelated
  refactoring or configuration changes.
- Preserve reference versus value semantics and the distinction between
  delegate signature descriptors and executable callbacks.
- When fixing behavior, add a few focused Nomad cases in the configured test
  roots when feasible. Reuse the regular runtime and test module.
- For engine or native-module work, also follow the repository's existing
  native build/test and binding-generation instructions. Do not treat this
  SDK workflow as a substitute for them.

## 4. Validate without concealing failures

Run commands from the target project root with its wrapper when available.
On Windows use `.\nomadw.cmd`; on Unix use `./nomadw`. Otherwise use the
corresponding selected SDK executable.

1. Run `check` for changed scripts, manifests, or resources.
2. Run `test` when relevant tests exist or were added. For module tests,
   select a matching built/staged module, not a source-only directory.
3. Use `package --dry-run` when package selection is part of the task.
4. Run the application only when runtime or gameplay verification is needed
   and permitted. Checks do not execute scripts, and tests do not run the
   ordinary game entry or event loop.

Inspect failures and address their cause within scope. Do not disable checks,
change the SDK pin, remove tests, or substitute a standalone script check for
the failing project check. If validation is blocked by a missing SDK, assets,
native library, or existing failure, report that prerequisite explicitly.
Do not install dependencies or build the C++ engine merely to validate edits
to instructions or documentation.

## 5. Report evidence

Summarize what changed, which commands ran and their results, and remaining
limitations. Distinguish compiler/resource checks, automated behavioral tests,
and actual runtime or gameplay validation. Do not claim unrun checks passed.
