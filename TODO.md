# TODO
Things the author wants to do.

## Issues
[ ] Sprites that are consolidated in spritesheets are still exported during `nomadw package`
[ ] `$init` shows up in LSP

# This iteration
[ ] Remove `Compiler` dependency from Runtime
[ ] Add `init this.name:string this.value:int`...
[ ] Clean/speed up unit tests
[ ] Clean up documentation
[ ] Auto static methods (Auto `this` detection`)
[ ] Support "external" implementation:
```nomad
# File A
hub example
    # Closed hub but class A declared outside hub
    class A end  # The `end` keyword indicates the class is defined outside the hub.
end
---
# File B or same file
class example.A
    # Class A can be defined in `example` hub even though it's closed.
    # ...
end
```
[ ] Support for Nomad unit testing
[ ] "Nomad Doc" strings for script functions, enums, events, etc...

## Open
[ ] Compiler inline functions
[ ] Object serialization
[ ] `object` dynamic type
[ ] Code: distinguish between property and variable
[ ] Line continuation. Use operator? (`myMethod.nextMethod` -> `myMethod\n.nextMethod`)
[ ] Use `Task<T>` for callbacks?
[ ] Improve animations declaration (avoid duplicate files...)
[ ] Finish converting `NomadId` to strong types (Game module).
[ ] Script fault handling
[ ] File IO module.
[ ] Replace ref counting with garbage collector.
[ ] Game debug console--root should be Game/Inventory/Windows/etc.
[ ] Need to add `game.mouse.x/y`, `scene.mouse.x/y` and `this.mouse.x/y`
[ ] Sample game/apps
[ ] Native GUI?
[ ] Select text (`t.*`) language--"en", "fr", etc.
[ ] `this.wait`, `scene.wait`, `game.wait`
[ ] Support to tween properties
[ ] MacOS
[ ] WASM
[ ] Persist/load scene
[ ] First decompiled script should start at index 1 instead of 0 in decompiler (instructions.txt). Or add a 'default' function at start that just stops execution.
[ ] Function overloading (WIP)
[ ] Auto publish Nomad plugin to VS Code extensions
[ ] Compile to binary
[ ] LLVM
[ ] Gen game docs for modding
[ ] Implicit constructor name:
```nomad
a = new Array<int> 10  # Type named, `a` now `Array<int>
...
a = new 20  # Type for `a` is known. Reused.
```
 
## Completed
[X] Add private hub/class members
[X] `struct` (Embedded types, pass by copy)
[X] Refactor module names. `<module_name>` -> `<module_name>.nomad.dll`. Drop the `nomad-*` prefix. Replace with `nomad.*`?
[X] Nomad scripts in modules
[X] Configure logging via `nomad.toml`
[X] `args`
[X] Rename `init` to `main`
[X] Indexer notation.
[X] `$"{1+2}"` in interpreter causes fault
[X] Readonly collections
[X] LSP
[X] Make runtime plugable (Game, system, etc...)
[X] Make `font` an intrinsic instead of ID.
[X] Display physics bodies in debug mode
[X] Automatic sprite texture packing
[X] Objects (intrinsic)
[X] Switch from `const NomadString&` to `NomadStringView`
[X] Ensure scripts that return a value early also have a valid `return` statement at the end.
[X] Add column number to parser
[X] Language unit tests
[X] Ensure there's no duplication between `execute()` and `parse`
[X] Rename Interpreter to something else.
[X] Replace exceptions in compiler with a CompilerContext.
[X] Implement debug command console.
[X] Replace Context/Var ID with single ContextVariableID
[X] Save/load variable context/dynamic
[X] Window events
[X] Enums
[X] Sound

## Defered
[ ] Strings might leak if a script faults
[ ] Borrowed (no-copy) getter for dynamic string variables. Deferred: as of 2026-10 the game scripts read string dynamics 0 times in `==`/`!=` and 6 times in format strings. Constraints if revisited:
    - Opt-in third callback per variable; not every getter can lend (`Scene::getName()` returns by value, entity getters fall back to a default when there is no entity).
    - Only safe where nothing runs between read and use: format-string segments, and `==`/`!=` when the other operand is side-effect free.
    - Never for command/script arguments: a later argument or the call itself may change the source.