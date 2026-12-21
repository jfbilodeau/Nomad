---
description: 'Nomad programming language syntax, typing, declarations, and callbacks.'
applyTo: '**/*.nomad'
---

# Nomad language

These files use the Nomad programming language, not HashiCorp Nomad or HCL.
Use the [language guide](../../docs/language.md) for detailed semantics and the
[SDK instructions](nomad-sdk.instructions.md) for project-aware validation.

## Syntax

- Follow the surrounding formatting; use four spaces for indentation.
- Blocks normally end with `end`. Do not introduce brace-delimited blocks,
  statement semicolons, Python colons, or `let`/`var` declarations.
- Declare functions as `fun add first:int second:int`. Ordinary function return
  types are inferred from `return` expressions, not written in the header.
  Value-returning functions must return a consistent type on every path.
- Call functions and methods with space-separated arguments: `add 10 20` and
  `point.moveTo 1.0 2.0`. A zero-argument call is just its name, without `()`.
  Parentheses group expressions and disambiguate nested calls; they are not
  conventional comma-separated argument lists.
- First assignment declares a compiled local and fixes its type:
  `score = 0`. Function parameters use `name:Type`; script-body parameters use
  `params name:Type`.
- Generic type arguments are space-separated, not comma-separated.
- Iterate with `for value in range 0 3` followed by a body and `end`. Range stop
  bounds are exclusive. Do not invent `for value = 0 to 3` syntax.
- Use `else if`, not `elif`. Conditions must be `bool`.

## Types and values

- Core scalar types are `int` (signed 64-bit), `float` (32-bit), `bool`, and
  `string`. Types are case-sensitive.
- Do not assume implicit numeric conversions or truthiness. Keep operand and
  argument types compatible; use float literals such as `1.0` where required.
  Check the selected modules before using conversion APIs.
- Use `$"Score: {score}"` for string interpolation.
- Put spaces around binary subtraction: `value - 3`. A minus immediately
  followed by a digit can belong to a negative literal.
- Construct classes and structs with `new Type arguments`; constructors use
  `init`. Classes have reference semantics. Struct assignments, arguments,
  returns, and captures copy their fields; contained class references remain
  shared. Do not assume struct equality or support as generic type arguments.

## Hubs and receiver context

- Hubs group declarations; they are not instantiable types. Repeated hub
  declarations must all be `open hub`. Even an `open class` has only one class
  declaration block.
- Fully qualify hub members and types, including inside the same hub. Declaring
  a member in a hub does not enable implicit current-namespace lookup.
- Preserve the distinction between an ordinary typed `this` receiver and
  host-provided contexts such as `scene.*`, `this.*`, and `other.*`. Do not
  invent contexts or assume engine variables exist in standalone scripts.
- Use `present` on a stored class or struct field for public reads and assignment
  restricted to its declaring type. It is shallow: contents and method receivers
  remain mutable. It is not a constant or a computed property. `present` is a
  reserved keyword, not a usable variable or function name.
- Script file bodies become callables named from their paths relative to their
  script roots: `entities/player.nomad` becomes `entities.player`. Do not add a
  named function that collides with that script entry.

## Callbacks and declarations

- A named `delegate` declares a signature, without a body or closing `end`.
  A closure is executable; a delegate name used as a value selects a signature.
  `delegate<T>` selects a compatible signature, not a closure.
- Class-owned delegates implicitly require a receiver of the owning class.
  Their values are already bound: invoke with ordinary arguments and the
  callback last, without another receiver argument. External declarations
  such as `delegate Owner.Signal` require an open owning class.
- Callback arguments can be named functions, compatible callback values, or
  inline `fun ... end` expressions. Inline parameter types come from the
  expected signature.
- Use `bind receiver methodName` or `bind receiver fun ... end` in callback
  positions for explicit receiver binding. The receiver is evaluated once and
  retained; binding does not invoke the method. Compound receivers use
  parentheses. `bind receiver then ...` keeps normal continuation rules.
- Invoke callbacks through the declared delegate's ordinary API, with the
  target callback last: `Measure.invoke 25 operation`. Do not emit
  `operation.invoke`.
- `then` consumes the rest of the current function body as its final callback;
  it does not introduce another closing `end`. Use explicit inline callbacks
  when the surrounding function must continue afterward.
- Custom events use ordinary delegate-valued fields and source broadcasts.
  Assign `<Delegate>.empty` to clear a field, test it with
  `<Delegate>.isEmpty`, and invoke through the delegate namespace. The old typed
  `this.on`/`this.trigger` engine APIs and the `event` declaration are removed.
- Foreign function and property declarations have no body or closing `end`.
  Use existing declarations as signature and setter-visibility references.

## Comments and a minimal example

Use `#` for ordinary comments. Adjacent `##` blocks document declarations;
callable parameter/return documentation follows a single `## ---` separator.
Document an open hub on only one declaration.

```nomad
fun add first:int second:int
    return first + second
end

total = add 20 22
if total == 42
    print $"Total: {total}"
end
```
