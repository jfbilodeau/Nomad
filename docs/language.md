# Nomad Programming Language

Nomad is a compiled, strongly typed, case-sensitive scripting language used by
the Nomad game engine and embeddable in C++ applications.

---

## Table of Contents

- [Quick start](#quick-start)
- [Modules](#modules)
- [Comments](#comments)
- [Identifiers and naming rules](#identifiers-and-naming-rules)
- [Hubs](#hubs)
- [Class declarations](#class-declarations)
- [Object scripts](#object-scripts)
- [Struct declarations and value semantics](#struct-declarations-and-value-semantics)
- [Data types and numeric ranges](#data-types-and-numeric-ranges)
- [Class types and members](#class-types-and-members)
- [Variables and variable kinds](#variables-and-variable-kinds)
- [Constants and predefined values](#constants-and-predefined-values)
- [Enumerations (`enum`)](#enums)
- [Type rules and conversions](#type-rules-and-conversions)
- [Control flow and loops](#control-flow-and-loops)
- [Assertions](#assertions)
- [Format strings](#format-strings)
- [Operators](#operators)
- [Functions](#functions)
- [Scripts: file layout and compilation model](#scripts-file-layout-and-compilation-model)
- [Foreign functions](#foreign-functions)
  - [Overloading](#overloading)
- [Delegates and Messages](#delegates-and-messages)
- [Error handling](#error-handling)
- [Language rules and reserved words](#language-rules-and-reserved-words)

---

## Quick start

In a [Nomad project](index.md#create-and-run-a-game), edit `res/scripts/main.nomad`:

```nomad
fun add first:int second:int
    return first + second
end

score = add 10 20
print $"Score: {score}"
```

Run the project with `nomad run`. Functions and arguments are separated by spaces;
blocks end with `end`. Variable and return types are inferred.

---

## Modules

Modules provide additional types, functions, and services. Core language
features, including strings and `print`, require no module. See
[Runtime modules](modules.md) for available modules and project configuration.

---

## Comments

Nomad supports single‑line comments starting with `#`. Comments can appear after statements.

```nomad
# This is a comment

score = 0 # Initialize score.
```

### Documentation comments

Place a contiguous block of `##` comments immediately before a hub, class, struct,
constant, enum, enum value, stored class/struct field, property, function, method,
or constructor declaration, including `foreign`
declarations. Documentation supports basic Markdown, including **bold**,
_italics_, links, lists, and paragraphs.

Hub, class, struct, constant, enum, enum-value, field, and property documentation is
plain Markdown:

```nomad
## A controllable sound-effect instance.
foreign class Audio
    ## Playback volume, clamped to 0.0 through 1.0.
    foreign prop volume:float set
end
```

```nomad
## Opaque VGA brown.
const BROWN = 0xAA5500FF

## Playback modes.
enum PlaybackMode
    ## Play the resource once.
    Once

    ## Repeat the resource.
    Loop
end
```

The entire block describes the declaration, including foreign indexers.
Types and accessor visibility still come from the declaration. Explicit source
documentation replaces a native type description; an undocumented declaration
does not clear existing metadata.

Document a hub on only one declaration, including when it is open. An
undocumented extension preserves that description. A `##` block on a second
declaration of the same hub is a compile-time error, even if the documentation
is identical. Use ordinary `#` comments freely on extensions.
Classes remain single-declaration, even when open, so repeated documented class
declarations are also compile-time errors.

```nomad
## Shared application settings.
open hub settings
    enabled = true
end

# Add settings without repeating the hub documentation.
open hub settings
    volume = 1.0
end
```

For callables, use at most one `## ---` line to separate the description from its
parameter and return documentation. Parameters form a leading dashed list;
return text follows that list. A bare `##` is a blank Markdown line, not a
section separator.

```nomad
## Adds **two values**.
##
## The arguments are ordinary integers.
## ---
## - first: The first value.
## - second :The second value.
##
## The sum of the arguments.
fun add first:int second:int
    return first + second
end
```

Parameter entries start with `- name:` at the beginning of the documentation
line, after the `##` prefix and its optional space. Names come from the
declaration; whitespace around the colon is ignored. Indent continuation lines,
including nested Markdown lists, to keep them with that parameter. Blank lines
may appear between parameter entries and before the return description.
Types come from the declaration and need not be repeated.

The first non-blank, unindented line that is not a parameter entry begins the
return description. After that, all remaining text is Markdown, including
paragraphs and lists. Return text can immediately follow the parameter list
or be separated by any number of blank documentation lines.

Documentation after the separator is optional. If no parameter list is supplied,
the text describes the return value. For a parameterless callable, everything
after the separator is return documentation:

```nomad
## Reads the answer.
## ---
## The answer is **42**.
fun answer
    return 42
end
```

A second separator, duplicate parameter entries, or unknown names in the leading
parameter list produce compiler diagnostics.
Only the adjacent `##` block belongs to the declaration; an ordinary comment or
blank source line breaks that association.

Documentation appears in the generated API reference and editor hover; callable
and parameter documentation also appears in signature help. Comments do not
change execution. Stored variable documentation comments are not yet collected.

---

## Identifiers and naming rules

For project naming conventions, see [Naming conventions](naming-conventions.md).

Function names (whether compiled from a script or declared with `fun`), foreign function names, and variable names all follow the same identifier rules:

- Allowed characters: letters (A–Z, a–z), numbers (0–9), underscore (`_`) and dot (`.`).
- Must begin with a letter or underscore.
- Each segment after a dot must also begin with a letter or underscore, not a digit.
- Must end with a letter, number, or underscore (i.e. may not end with a dot).

Examples:

```nomad
player
_player
entities.player
score_1
```

Notes:

- Dots are used by the compiler to form function names from file paths (see compilation model). For example, the script `./entities/player.nomad` would be named as `entities.player` in the runtime.
- Within engine‑provided dynamic variables a full identifier such as `this.text.alignment` may be treated as a single identifier by the engine.
- Since the same rules apply to foreign functions, a foreign function like `log.info` is valid.

---

## Hubs

A hub groups variables, functions, constants, enums, and delegates in a namespace.
Hubs are optional, are not types, and cannot be instantiated. Hubs are closed by
default: `hub name ... end` permits one declaration block. Use
`open hub name ... end` when multiple blocks should contribute members.
Closed hubs still allow assignment to their existing writable variables.
`open` is a reserved keyword. Use it before `hub` to allow additional declaration blocks.

```nomad
open hub example
    x = 10
    name = "test"

    fun increment
        example.x = example.x + 1
        return example.x
    end
end

result = example.increment # 11
```

Hub variables are shared across function calls. Their types are inferred from
their initializers and cannot change. Circular dependencies that prevent type
inference are compile errors.

Safely resolved initial values are installed first. Remaining initializers run
once before the application entry, in script-name order and declaration order
within each script, even if the script itself is never called. Members awaiting
runtime initialization hold their type's default value. Renaming a script can
change initialization order; use explicit entry-function assignments when
sequencing matters. Initialization failure prevents application startup.

Declare new members inside a hub block. Qualified assignments outside a hub
can update existing variables, but cannot introduce new members:

```nomad
example.x = 20 # Updates the existing variable.
# example.y = 30 # Invalid: y has not been declared in a hub block.

open hub example
    y = 30 # Extends the same hub.
end
```

Every declaration of the same namespace must be explicitly open to allow
multiple blocks, including across scripts or after host registration.
Mixing open and closed declarations is an error in either source order;
repeating a closed declaration is also an error. Declaring the same variable
twice remains an error, not reassignment. Hubs may appear at script level or
inside other hubs, but not inside functions or control-flow blocks.

Namespaces are independent, even when their names contain dots. Declaring
`hub game.audio` does not require or create `game`, and does not extend `game`
if it exists. Nested syntax only prefixes declaration names:

```nomad
hub game
    open hub audio
        volume = 1.0
    end
end

open hub game.audio
    muted = false
end
```

The example declares `game` and `game.audio`, each with its own mode. Closing
`game` does not restrict declarations of `game.audio`. A hub has no parent or
child namespace members.

Only declaration names receive the hub prefix. All hub-member references require
their fully qualified names, including inside hub initializers, function
signatures, function bodies, and format strings. There is no implicit current-
or parent-namespace lookup. Globals, built-ins, local variables, and parameters
retain ordinary unqualified names. Hub initializers cannot read script locals,
parameters, or an object-script receiver. Inline callbacks created by an
initializer have no entry-script frame to capture. They may use their own
parameters and locals, and nested callbacks may capture those values normally.
Globals and qualified hub members remain accessible.
Enum types and values have qualified names too:
an enum `State` inside `hub game` is named `game.State`, with values such as
`game.State.Ready`.

A hub name is reserved and cannot also name a global value, function, or type.
Function and callback parameters may share a hub's name. Within their lexical
scope, parameters take precedence over same-named global declarations; qualified
references retain their normal lookup.
Existing dotted identifiers remain supported; they do not implicitly declare
hubs.

---

## Class declarations

Classes are closed by default. Use `open class` to allow external field
declarations during compilation. Declare method-callback types inside their
owning class with `message`.

Classes may be declared at script level or inside a hub, where their declaration
names receive the hub prefix. References to these types must use their fully
qualified names. Class symbols are available to function signatures across files,
regardless of whether the class appears before or after the function declaration.

Each class has one declaration block, even when open. Duplicate declarations and
conflicts with existing identifiers are errors. Classes cannot be declared inside
functions or control-flow blocks, or through the interpreter.

Classes containing fields, constructors, methods, and [properties](#computed-properties) can be compiled and
instantiated with `new` in compiled code and the interpreter:

```nomad
class Point
    name = ""

    init
        this.x = 0.0
        this.y = 0.0
    end

    init x:float y:float
        this.x = x
        this.y = y
    end

    fun moveTo x:float y:float
        this.x = x
        this.y = y
    end
end

point = new Point
point.moveTo 3.0 4.0
```

Stored fields use `name = initializer` to infer their type, or `name:Type` to
request the type's default value without an initializer. The latter also works
in structs; it does not call a reference type's constructor. Constructors use `init`, optionally
followed by typed parameters. Methods use `fun name` and the same typed parameter
syntax as functions. Member names are unqualified. Parameter types must be fully
qualified, including inside a hub; class types declared in other files are
available to member signatures regardless of source order.

Call an instance method through its receiver, such as `point.moveTo 3.0 4.0` or
`this.moveTo x y`. Methods may be overloaded by parameter count and types;
selection uses the receiver's type and prefers exact argument types over
compatible conversions. Method return types are inferred as for functions.
A call returning a value may be used in an expression or discarded as a statement;
a method returning no value can only be used as a statement.
Arguments follow the same [copy and return rules](#parameters-and-returns) as
functions. The interpreter can call methods of compiled classes but cannot
declare new classes.

### Auto-static methods

A named class/struct method that does not use `this`, including in its nested
callbacks or format expressions, is automatically static. No `static` modifier
is needed. Call it through the declaring type or through an instance:

```nomad
class NumberTools
    fun doubled value:int
        return value * 2
    end
end

assert (NumberTools.doubled 3) == 6
tools = new NumberTools
assert (tools.doubled 4) == 8
```

A type-qualified call does not create or require an instance. An instance-form
call still evaluates the instance expression once before the arguments and keeps
its result alive through the call, but does not supply it as `this`.
Arguments and results retain ordinary copy and ownership rules.

Static methods retain their declaring type's private-member access rights.
They can use private members on other instances of that type, but have no
implicit receiver. Foreign callbacks that evaluate `this` in a method frame
require the Nomad method to use `this` explicitly.

Method overload selection is unchanged. If a type-qualified call selects an
overload that uses a receiver, it is an error; selection does not fall back to
a different static overload.

An ordinary `$"..."` literal with a receiver reference, including `{this}`,
keeps the enclosing method instance-bound. Methods using dynamic `$(...)`
formatting also keep a receiver because the runtime string may reference
`this`. Constructors, field initializers, property accessors, and object-script
file bodies remain receiver-bound. Foreign methods are not automatically static.

`init` is contextual: at class-member declaration position it introduces a
constructor, and cannot name a field or an ordinary method (`fun init`).
Elsewhere it remains an ordinary identifier, including function names, variables,
and qualified members such as `example.init`.

Duplicate fields, field/property/method name conflicts, and duplicate callable signatures
are errors. Parameter names do not distinguish signatures.

Inside a receiver-bound member body, explicit `this` refers to the declaring class instance.
It is not a declared parameter and cannot be reassigned or used as a parameter
name. Bare names do not implicitly resolve to fields: `value = 2` creates or
updates a local, while `this.value = 2` denotes an instance field assignment.
Field types are inferred from explicit initializers and `this.field = value`
assignments in constructors, including conditional branches and constructor
overloads. Each field has one type shared by all instances; conflicting
assignments and field/method name collisions are errors. Methods may read and
assign existing fields but cannot introduce new fields. Property accessors follow
the same rule. Reads of unknown fields
are errors. These names never fall back to the game's `this.*` context.
Class initialization evaluates
explicit field initializers in source order, then gives the remaining fields
their type defaults before the constructor body runs. Explicit initializers
cannot use or capture `this`, including in callbacks or format expressions.
Bare names in initializers resolve normally outside the class fields, not to
other fields. Object-valued initializer expressions are evaluated separately for
each instance. Explicitly initialized fields do not receive a separate default
initialization. Each construction runs field initialization once;
failure stops subsequent initializers and the constructor body.
`new ClassName arguments` selects a constructor overload, allocates an instance,
initializes its fields, then runs the selected constructor body. If no `init`
is declared, the class has an implicit parameterless constructor. Declaring any
`init` suppresses that implicit constructor. The `new` expression produces the
new instance.
Script constructors return `void`: they may use a bare `return` but cannot return
an expression. An early return still completes `new` with the allocated instance.
Constructor and method parameters are declared in the header, not with a later
`params` statement. Property setters supply their implicit `value` parameter.

An assignment through an object reference may introduce a field on an open
type. The field belongs to the type, so all instances and aliases share its
name and type. Closed types permit updates to existing fields, not additions.
For example:

```nomad
open class Point
end

fun extend point:Point
    point.extra = 42
end

fun read point:Point
    return point.extra
end
```

The introducing assignment may appear after a read or in another file. A field
without a declaration or valid introducing assignment is an error; conflicting
types and field/method names are also errors. Externally introduced fields that
are assigned but never read produce a warning. These checks do not prove that
an assignment executes before a read.

The same extension rules apply to host-registered class types marked open.
Foreign properties retain their getter/setter contracts and do not need a script
assignment before a read. Host-declared fields are not subject to the
external-introduction warning.
Hub members must still be introduced inside a hub block, even for open hubs.

Foreign objects need host-provided storage to support stored fields; see
[embedding](embedding.md#script-object-storage).

## Computed properties

Variables store values. Properties compute a value when read and may handle
assignments through a setter. Declare a full `prop` block inside a class,
struct, or hub:

```nomad
class Gauge
    storedWidth = 0.0

    prop width
        return this.storedWidth + 1.0
    set
        this.storedWidth = value - 1.0
    end

    prop doubledWidth
        return this.width * 2.0
    end
end

gauge = new Gauge
gauge.width = 8.0
assert gauge.storedWidth == 7.0
assert gauge.width == 8.0
assert gauge.doubledWidth == 16.0
```

The getter is mandatory. Its return value determines the property's type, and
every path must return a consistent non-void value. The optional `set` section
has one implicit parameter, `value`, with that same type. Setters return no
value; a bare `return` may finish a setter early. The setter follows the getter
without an intervening `end`, and one `end` closes the complete property.

A property without `set`, such as `doubledWidth`, is read-only. Source properties
cannot be write-only; use a method for write-only behavior. Properties take no
arguments and cannot be overloaded. Their names must not conflict with fields,
methods, or other properties on the same type.

Use explicit `this` to access the receiver's members inside either accessor.
Bare names are locals or parameters, not implicit receiver members. Getter and
setter code can modify existing receiver fields, including inside a struct;
calling an accessor does not replace or clone its receiver. Ordinary arguments
and returned values still follow the [copy rules](#parameters-and-returns).
Use an ordinary variable when there is no accessor behavior to add.

### Struct-valued property snapshots

A getter returning a struct produces an independent value. Assigning one of
that value's fields, or calling a mutating method on it, does not automatically
invoke the property's setter:

```nomad
struct Offset
    x = 0.0
    y = 0.0
end

class Widget
    storedPosition = new Offset
    positionUpdates = 0

    prop position
        return this.storedPosition
    set
        this.storedPosition = value
        this.positionUpdates = this.positionUpdates + 1
    end
end

widget = new Widget
widget.position.x = 2.0
assert widget.position.x == 0.0
assert widget.positionUpdates == 0

position = widget.position
position.x = 2.0
widget.position = position
assert widget.position.x == 2.0
assert widget.positionUpdates == 1
```

Assign the complete replacement property value to persist changes. Getter-only
struct snapshots may also be modified, but those edits remain temporary. Class
references contained in a returned struct retain their ordinary shared-reference
semantics.

The interpreter can read and assign compiled properties, but cannot declare them.

### Property shortcuts

A getter expression may follow the property name. An optional setter statement
follows on the next nonempty, noncomment line:

```nomad
class Slider
    private _fraction = 0.0

    prop percent this._fraction * 100.0
    private set this._fraction = value / 100.0

    fun update amount:float
        this.percent = amount
    end
end

slider = new Slider
slider.update 25.0
assert slider.percent == 25.0
```

The expression is the getter's return value. The setter accepts one ordinary
statement, such as an assignment or a void method call. It attaches only to the
immediately preceding shortcut property; another declaration breaks the
association. Blank lines and comments do not.

Use matched forms: a block getter has a block setter, while a shortcut getter
has a shortcut setter. Inline `fun` callbacks in a shortcut expression or
statement retain their own `end`. A `then` continuation requires a full accessor
block. Shortcut properties retain the same typing, privacy, receiver, and
snapshot rules as full properties.

### Hub properties

Hubs support the same full blocks and shortcuts. Access their members with
qualified names, not `this`; hub accessors have no instance receiver:

```nomad
hub settings
    private _fraction = 0.0

    prop percent settings._fraction * 100.0
    set settings._fraction = value / 100.0
end

settings.percent = 75.0
assert settings.percent == 75.0
```

Hub properties have no variable storage. Private hub properties and private
setters are accessible only in their declaring source file. A public hub
property cannot expose a private type. Struct-valued hub getters produce
snapshots and require whole-property assignment to write back changes.

### Native-backed foreign classes

An embedding host can provide a native class factory for a source declaration:

```nomad
foreign class NativeCounter
    foreign prop value:int set
    foreign fun increment amount:int return int
end
```

Unlike an ordinary class, this creates the type through its native factory and
contains only foreign member declarations. It adds no stored fields or implicit
constructor. The type must not already exist. Executable compilation requires
the matching host factory. Source-only analysis can resolve the class interface
without a native factory or implementation; this does not make the class
executable. See [built-in core initialization](embedding.md#built-in-core-initialization)
for the source-declared string interface and its automatic availability.

## Present fields

Prefix a stored class or struct field with `present` to make it publicly
readable while restricting assignment to code with the declaring type's private
access rights:

```nomad
class Counter
    present value = 0

    fun update value:int
        this.value = value
    end
end

counter = new Counter
counter.update 7
assert counter.value == 7
# counter.value = 9  # Compile-time error outside Counter.
```

`present` fields use ordinary field storage and initializers. They are not
constants, constructor-only values, or computed properties. Constructors,
methods, accessors, receiver-bound object scripts, and their lexical callbacks
can assign them under the same rules as
[private members](#private-instance-members), including on other instances of
the declaring type. A free function in the same file has no special access.

The restriction is shallow: callers cannot replace the field, but its contents
remain mutable. Class references retain their shared-reference semantics.
Nested field edits and method calls on a stored struct operate on that stored
value normally; copies remain independent values. Reading a `present` struct
field does not introduce a computed-property snapshot.

The interpreter applies the same assignment rules, including declaring-type
access when evaluating an active member frame. API references describe these
fields as read-only for external assignment; editor help marks them `present`.
The modifier applies only to stored class/struct fields, not hub variables,
foreign declarations, properties, or callables.
`present` is a reserved keyword; existing identifiers with that name must be
renamed.

## Private instance members

Class and struct members are public by default. Prefix a stored variable,
constructor, method, or property with `private` to restrict it to the declaring type:

```nomad
class Gauge
    private _storedWidth = 0.0

    prop width
        return this._storedWidth + 1.0
    private set
        this._storedWidth = value - 1.0
    end

    private fun reset
        this._storedWidth = 0.0
    end

    fun resize width:float
        this.reset
        this.width = width
    end
end

gauge = new Gauge
gauge.resize 8.0
assert gauge.width == 8.0
```

`private set` keeps the getter public while restricting assignments to the
declaring type. A `private prop` restricts both accessors automatically, including
an ordinary `set` section.

The declaring type's constructors, methods, and accessors may use its private
members on any instance of that same type. Receiver-bound object scripts have
the same access rights, and nested callbacks and format expressions retain their
lexical declaring type. Explicit `this` is still required for the current
receiver. Possessing an instance, or declaring a free function in the same file,
does not grant access to its private members.

Method and constructor overload selection still chooses the best signature before checking
visibility. An inaccessible private match is an error, not a request to choose
a different public overload.

The interpreter follows the same rules: ordinary console expressions cannot
access private members, while evaluation in an active member frame retains
that frame's lexical access rights. Privacy is not a security boundary against
trusted embedding hosts.

Private setters do not change struct snapshot behavior. Mutating a struct
returned by a public getter remains allowed and does not write back to the owner.
Public API exports omit private members and describe properties with private
setters as read-only for external callers.

### Private constructors

`private init` restricts construction to the declaring class or struct:

```nomad
class Ticket
    number = 0

    private init number:int
        this.number = number
    end

    fun make number:int
        return new Ticket number
    end
end

ticket = Ticket.make 7
assert ticket.number == 7
# new Ticket 7 is an error outside Ticket.
```

Any explicit constructor, including a private one, suppresses the implicit
parameterless constructor. Private constructors remain accessible from that
type's methods/accessors, object scripts, and their nested callbacks and format
expressions. Free functions in the same file do not gain access.

Privacy does not change allocation, field initialization, or ownership. Public
API documentation, external signature help, and generated public C++ `create`
overloads omit private constructors. Trusted host invocation by constructor ID
remains available.

## File-private declarations

Prefix a class, struct, function, or constant declaration with `private` to
make its name available only in its source file. Inside a hub, `private` may
also prefix a stored variable declaration:

```nomad
private class CounterState
    value = 0
end

private const increment = 2

open hub counters
    private state = new CounterState

    private fun advance
        counters.state.value = counters.state.value + increment
        return counters.state.value
    end

    fun next
        return counters.advance
    end
end

assert (counters.next) == 2
assert (counters.next) == 4
```

Other files can call `counters.next`, but cannot name `CounterState`, `increment`,
`counters.state`, or `counters.advance`. Hub members still require qualified
names, including within the declaring file. Ordinary top-level assignments
remain script locals and do not need a `private` modifier.

Private names may repeat across files, including files with the same basename
in different directories. A file-private name takes precedence over a public
name with the same spelling within its source file; other files retain the
public name. Class and struct types with the same private spelling in different
files remain distinct types.

Functions, methods, callbacks, and format expressions retain their source-file
access rights. Interpreter evaluation in an active compiled frame has those
rights too; ordinary console input does not acquire them by supplying a source
filename. A `private fun` in an object script is instead a private method of
its receiver type, following the instance-member rules.

Public parameters, inferred returns, stored members, properties, and hub
variables cannot expose private types, including private types nested in
parameterized types. Private backing members may use private types. The public
members of a private class or struct may also use private types, because the
owner itself is not externally accessible. Public API exports omit file-private
declarations.

Private enum and hub declarations remain unsupported.

## Object scripts

An embedding host can associate source directories with a class receiver.
These object scripts are methods, not free functions. Inside an object script,
`this` is the typed receiver and cannot fall back to an engine context.

The file body can infer fields from `this.field` assignments, declare parameters
with `params`, and return values as an ordinary method. Named `fun` declarations
become shared class methods and can update existing fields, but cannot introduce
them. Receiver-using helpers need an explicit instance, such as `this.moveHome`;
auto-static helpers may also be called as `ClassName.method`.
Normal method overload and name-conflict rules apply across object scripts
targeting the same class.

Object scripts require host configuration; they are not enabled automatically
by the game project's script directories. See
[object-script embedding](embedding.md#object-scripts) for receiver mappings and
initializer invocation.

## Struct declarations and value semantics

Use `struct` for a value whose fields copy independently, rather than a shared
class instance:

```nomad
struct Point
    x = 0.0
    y = 0.0

    init x:float y:float
        this.x = x
        this.y = y
    end

    fun move dx:float dy:float
        this.x = this.x + dx
        this.y = this.y + dy
    end
end

fun moved value:Point dx:float dy:float
    value.move dx dy
    return value
end

point = new Point 1.0 2.0
copiedPoint = point
copiedPoint.move 3.0 4.0
movedPoint = moved point 10.0 20.0
assert point.x == 1.0
assert point.y == 2.0
assert copiedPoint.x == 4.0
assert copiedPoint.y == 6.0
assert movedPoint.x == 11.0
assert movedPoint.y == 22.0
```

### Declaration and construction

Structs may be declared at script level or inside a hub, not inside functions,
control-flow blocks, or other type declarations. Types are available across
files before callable bodies are compiled. Hub types require fully qualified
references, including in their own member signatures.

Structs use the same field, `init`, `fun`, and [property](#computed-properties) syntax as
[classes](#class-declarations). Fields are inferred from explicit initializers
and constructor assignments to `this.field`. Methods can update existing fields
but cannot introduce new ones. Structs are closed: `open struct` and external
field additions are errors. Different struct declarations have distinct types,
even when their fields match.

Inside a struct member, `this` always denotes that struct receiver, including
inside callbacks and format expressions. Its fields do not fall back to a
game/entity `this.*` context.

`new Point arguments` evaluates arguments right-to-left, runs explicit field
initializers once in source order, supplies defaults for remaining fields, then
executes the selected constructor. Initializers cannot use or capture `this`.
With no declared `init`, a struct has an implicit parameterless constructor;
declaring an `init` suppresses it. Constructor overloads follow the same rules as
class constructors. Constructors return no expression; a bare early `return`
still completes construction.

Copying or default-initializing nested struct storage does not run its
constructor or explicit field initializer expressions.

### Copies, fields, and methods

Assignment, ordinary arguments, returned values, and callback captures copy
struct fields. Nested struct fields copy recursively. Strings retain their value,
and class or collection fields retain references to the same objects:

```nomad
class Label
    text = "shared"
end

struct Location
    point = new Point 0.0 0.0
    label = new Label
end

location = new Location
copiedLocation = location
copiedLocation.point.move 5.0 6.0
copiedLocation.label.text = "shared edit"
assert location.point.x == 0.0
assert copiedLocation.point.x == 5.0
assert location.label.text == "shared edit"
```

This example uses `Point` from above. Methods borrow their receiver: calling
`point.move` changes `point`, whereas calling `value.move` inside `moved` changes
only that function's parameter copy. A method can return or pass `this` as an
ordinary value; those uses copy it.

Stored struct fields can be read, assigned, and used as method receivers through
locals, parameters, `this`, class-owned fields, and temporary construction or
function results. Nested paths such as `player.location.point.move 1.0 2.0`
update the selected stored value. A temporary receiver is evaluated once before
the method's arguments or an assignment's right-hand side and kept alive until
the operation finishes. Mutating a temporary changes only that temporary,
apart from shared class objects contained in it.

Whole-struct assignment evaluates its complete right-hand side before replacing
the destination. Self-assignment is safe. Right-hand-side side effects are not
rolled back if evaluation fails. A foreign getter returning a struct produces a
snapshot, not a stored-field alias; mutating that snapshot does not automatically
call the property's setter.

Callbacks capture struct snapshots when created, including struct parameters and
`this`. Each invocation receives independent struct copies; captured class
objects remain shared. Interpreter expressions can construct registered types
and invoke compiled methods, but cannot declare new structs or inline callbacks.

### Empty structs and limitations

An empty struct still has its own type, distinct from `void`. It can be copied,
passed, captured, returned, and used as a receiver. Its constructors and methods
still execute; copying does not rerun construction. Property accessors also
execute on an empty receiver.

- Structs cannot be type arguments, directly or nested: `List<Point>` and
  `Map<string List<Point>>` are rejected. Constructor inference also rejects
  struct type arguments. A struct may still contain a `List<int>` reference.
- Structs have no built-in `==` or `!=` operation, including empty structs.
  Compare the required fields explicitly.
- Inline struct layouts cannot contain direct or indirect value cycles.
  Class-reference fields do not form inline layout cycles.

## Data types and numeric ranges

Nomad provides the following built‑in types:

| Type | Literal examples | Description |
| --- | --- | --- |
| `int` | `10`, `-42` | Signed 64‑bit integer (range: -9,223,372,036,854,775,808 .. 9,223,372,036,854,775,807) |
| `float` | `0.5`, `10.0` | 32‑bit IEEE‑754 single‑precision float (approximate range ±3.4e38, ~7 decimal digits precision) |
| `bool` | `true`, `false` | Boolean value |
| `string` | `"hello"` | UTF‑8 string; supports escape sequences `\n`, `\r`, `\t` |

Scripts and the embedding engine may also define strongly typed enumerations. See [Enumerations](#enums).

Runtime names starting with `$` (for example `$function`) cannot be written directly
in Nomad code. A type may expose a public source spelling; `delegate` is the
source spelling of the internal generic signature-descriptor type.

### Parameterized type annotations

Registered parameterized types can be used in script parameters, function parameters,
and delegate/message declarations. Type arguments go between `<` and `>`, separated by spaces,
and may themselves be parameterized types:

```nomad
params values:List<int>

fun process items:List<List<string>>
    return items
end

delegate changed items:List<int>
```

Each type family defines its required number of type arguments and must be registered
before use. Parameterized types are not restricted to any particular module.
Different specializations, such as `List<int>` and `List<string>`, are distinct,
incompatible types. Type arguments cannot be `void`, internal types, or structs,
including structs nested in another type argument. Type annotations
must fit on one line; nesting is limited to 64 types.

String literal notes:

- The escape sequences `\n` (linefeed), `\r` (carriage return), `\t` (tab), `\"` (double quote) and `\\` (backslash) are supported inside double‑quoted strings and format strings.
- Example: `text = "Line1\nLine2\tIndented"`.
- Strings are managed automatically. Assignment, arguments, and returns preserve
  their value without manual cleanup; an uninitialized string is empty, not null.

Numeric literal notes:

- Integer literals may be written in decimal (`42`) or hexadecimal (`0x2A`) and cover the full 64‑bit range.
- A `-` immediately followed by a digit is part of the numeric literal. `a - 3` is a subtraction, but `a -3` is `a` followed by the literal `-3`. This lets foreign function arguments such as `this.getMaskAt 0.0 -1.0` be written without parentheses. Always put spaces around the binary `-` operator. A `+` is never part of a literal, so `5+3` is an addition.

---

## Class types and members

### Object construction

Use `new` followed by a constructor name to create an object:

```nomad
first = new List<int>
second = new List<int>
alias = first
nested = new List<List<string>>
```

Each `new` creates a distinct object. Assignment copies the reference, not the
object: `alias` and `first` refer to the same instance. Reassigning `first` does not
change `alias`. References are retained through function arguments and return
values, and an object is released when its last reference is discarded.

Available constructors depend on the selected modules.
Constructor arguments follow the name and any type arguments, separated by spaces, using the same
expression syntax as function arguments. Their number and types are checked at
compile time; value restrictions are checked by the constructor at runtime. 
Construction is also available in interpreter expressions.
Constructor and function arguments evaluate right-to-left in both compiled code
and the interpreter; a method receiver is evaluated before its arguments.

Constructors can be overloaded by argument count or types. The selected
constructor determines the result's type; overloads may return different types.
When passing a construction to another call, parenthesize it when needed to
delimit its positional arguments from arguments of the enclosing call.

### Properties and methods

Values expose the properties and methods provided by their type through dot syntax:

```nomad
name = "Nomad"
characterCount = name.length
upperName = name.toUpper
containsName = name.contains "mad"
```

Properties do not take arguments. Methods use Nomad's normal no-parentheses calling convention. Members can be chained when the preceding property or method returns a class type:

```nomad
upperLength = name.toUpper.length
literalLength = "Nomad".length
```

Foreign properties may be read-only, write-only, or read/write. Source-defined
properties always have a getter. Object methods may change
their instance even when its reference comes from a
parameter or a temporary; this does not reassign the reference.

Writable properties may also change an instance through a parameter
or temporary. Changes to an object's contents are immediate and are not rolled
back if a property setter or method fails.

Reassigning a parameter changes only the called function's copy, not the
caller's variable.

Script classes and structs support construction, methods, stored fields, and
computed properties in compiled code and the interpreter. See
[Class declarations](#class-declarations), [computed properties](#computed-properties),
and [struct value semantics](#struct-declarations-and-value-semantics).

The available members for each class type are listed in the [engine API](engine-api.md#object-members).

### Indexers

Use `value[index]` to read an indexed value and `value[index] = expression`
to assign through a writable indexer. Multiple indices use
`value[index1 index2 ...]`, with whitespace separating expressions and no
commas. The receiver's type determines the supported index counts, index
and value types, access permissions, and bounds behavior. Reading a write-only
indexer or assigning through a read-only indexer is a compile-time error.
Indexers can be chained with other indexers, properties, and methods.

A class can declare a read-only foreign indexer:

```nomad
class TextLookup
    foreign prop [index:int]:string
end
```

Index parameters are named and typed like function parameters. Multiple
parameters are separated by whitespace, for example
`foreign prop [row:int column:int]:float`. A class may have one indexer for each
number of indices; index types alone do not distinguish overloads.
The declaration has no body or closing `end`. Its C++ getter is supplied through
the [generated foreign bindings](embedding.md#source-declared-foreign-bindings).
`private foreign prop [...]` follows ordinary member visibility rules.
Source indexer declarations currently require class scope and do not accept `set`.

String indexing accepts an `int` index and returns the Unicode code point as
an `int`, not a one-character string. Indices count code points, consistent with
`length`, rather than UTF-8 bytes or complete grapheme clusters. An embedded null
returns `0`. Negative indices, out-of-range indices, and invalid UTF-8 cause a
runtime error. Assigning to a string index is a compile-time error.

```nomad
text = "Nomad"
codePoint = text[1] # 111 (U+006F, "o")
# text[1] = 97 # Invalid: string indexing is read-only.
```

Indexing binds more tightly than binary operators. Parenthesize a compound
receiver when needed: `("hello".toUpper)[0]`.
The receiver is evaluated once first. Indices are then evaluated once,
right-to-left, like function arguments. In an assignment, the right-hand side
is the last parameter, so it is evaluated after the receiver and before the
indices. Writable indexers can mutate an object through a parameter or
temporary without rebinding that reference. Object-valued elements keep reference
semantics. The number of indices must match an indexer registered for the
receiver type. Parenthesize indices when needed to keep them
separate: `value[0 (-1)]` supplies two indices, while `value[0 - 1]` supplies one
subtraction expression.

### Member names

Member names share the identifier namespace with dotted identifiers. Assigning a type to a variable is rejected if that type would introduce a qualified member name that already exists:

```nomad
name.length = 10
name = "Nomad" # Error: string would introduce the conflicting name.length member.
```

Names under a registered context prefix, such as `this.value`, remain context
variables when a foreign property has the same name. Assigning one creates the
context variable if it does not already exist.

---

## Arrays

Fixed-size arrays are built into the language runtime and require no module.
Array annotations put the rank after the element type:

| Annotation | Meaning | Existing equivalent |
| --- | --- | --- |
| `T[]` or `T[*]` | One-dimensional array | `Array1<T>` |
| `T[* *]` | Rectangular two-dimensional array | `Array2<T>` |
| `T[* * *]` | Rectangular three-dimensional array | `Array3<T>` |

The stars mark dimensions, not sizes. The two one-dimensional spellings denote
the same type; diagnostics and metadata use `T[]`.

```nomad
fun sum values:int[]
    total = 0
    for value in values
        total = total + value
    end
    return total
end

fun readCell grid:string[* *]
    return grid[1 2]
end

numbers = new int[10]
grid = new string[3 4]
volume = new float[2 3 4]
numbers[0] = 42
grid[1 2] = "array"
```

Construction supplies one `int` size expression per dimension between brackets.
Each is evaluated once, in the existing right-to-left argument order. Sizes must
be non-negative. Any zero dimension makes an empty array while preserving every
dimension. Negative or unsupported dimensions and nonzero element-count
overflow produce runtime errors. Sizes are not part of the annotated type, so
`int[10]` is not an annotation.
`new int[]` has no sizes and is not a construction expression.

The read-only `count` property is the total element count: the product of all
dimension sizes.
`shape` returns a new mutable `int[]` containing one size per dimension,
including for read-only arrays. Editing this snapshot does not resize the array.

```nomad
dimensions = new int[1 2 3].shape # [1 2 3]
empty = new int[2 0 3]
assert empty.count == 0
sizes = empty.shape # [2 0 3]
sizes[0] = 99
assert empty.shape[0] == 2
```

Empty one-dimensional arrays iterate zero times. All indexed accesses on an
empty array are out-of-bounds and keep the existing logged/default behavior.
Read-only snapshots preserve the full shape, including nonzero dimensions of
empty arrays.

Array annotations also work inside generic type arguments and foreign return
annotations, including generic patterns such as `T[* *]`.
Existing `Array1<T>`, `Array2<T>`, and `Array3<T>` spellings remain available.
Arrays keep their existing defaults, reference
semantics, indexing, `count`, and read-only snapshot behavior. See
[Fixed-size arrays](nomad-collections.md#fixed-size-arrays).

After `new`, a sized bracket constructs an array of the preceding type.
Parenthesize an ordinary constructor expression before indexing its result:
`(new Indexable)[0]`.

---

## Variables and variable kinds

Variables in compiled code are implicitly declared through assignment. The assigned value determines the variable type and that type is then fixed for that variable.

```nomad
value = 10           # int
ratio1 = 0.5         # float
ratio2 = 1.0         # float
text = "hello"       # string
flag = false         # bool
state = state.idle   # state enum
```

Nomad supports three variable kinds:

- Function variables: scoped to the function where they are defined. Type is inferred from first assignment and cannot change. For example, `a = 10` defines `a` as an integer variable and `b = 1.0` defines `b` as a float variable.
- Context variables: bound to a named context; identified by a prefix and a dot (for example `global.score`). Contexts are provided by the embedding engine and have engine‑specific semantics for storage and persistence. The `global.` context is pre-defined by the default Nomad runtime. The game engine additionally provides `scene.*` and `this.*` contexts, but no built-in `other.*`, `inventory.*`, or `settings.*` contexts.
- Dynamic variables: engine‑defined identifiers (for example `this.text.alignment`) managed directly by engine code; the engine decides read/write permissions and behavior.

The interactive interpreter is an exception to compiled-code typing rules. Interpreter variables may be created by assignment and reassigned with a value of a different type. Frame variables and parameters retain their compiled types but may be reassigned. Runtime context variables and engine-defined dynamic variables continue to follow the type rules of their contexts and definitions.

See [Embedding Nomad in C++](embedding.md) for the interpreter context API and ownership rules.

---

## Constants and predefined values

Constants are declared with `const` and are globally visible and immutable.

```nomad
const MAX_SCORE = 1000
```

Predefined constant:

- `pi` — the mathematical constant.

---

## Enums

Enumerations define a named type and a set of globally visible, immutable values:

```nomad
enum State
    idle
    walking = 10
    jumping
end

currentState = State.idle
```

Enum declarations and their values are globally visible across scripts. A value is referenced by its qualified name, such as `State.walking`, and variables infer the named enum type from assignment.

An element may specify a signed 64-bit integer literal with `=`, including zero,
negative values, and hexadecimal literals. Otherwise, the first element is `1`
and each later element is the preceding element's number plus one. In the example,
`idle` is `1`, `walking` is `10`, and `jumping` is `11`.

Duplicate numbers are errors, including duplicates introduced by inferred
numbering. A successor to the largest `int` must specify its own number; an
inferred successor would overflow and is rejected. Numbers outside the `int`
range are also rejected.

Default-initialized enum values contain `1`, including stored fields and array
elements. This does not depend on the first declared element or require an
element numbered `1`.

Enums are strongly typed:

- A value may be assigned only to a variable of the same enum type.
- Values from different enum types are incompatible, even when their internal values match.
- Enum values cannot be passed to an `int` parameter or assigned from an `int`.
- `toInt`, `toFloat`, and other conversion functions do not accept enums.
- The `==` and `!=` operators are available between values of the same enum.
- Arithmetic, bitwise, and ordering operators are not available for enums.

For example, each of these expressions fails to compile:

```nomad
currentState = State.idle
currentState = 1                   # int cannot be assigned to State
same = State.idle == 1             # State cannot be compared with int
next = State.idle + State.walking  # enums do not support arithmetic
```

Explicit numbering also preserves corresponding C++ enum values without weakening
Nomad's type rules.

---

## Type rules and conversions

- Nomad does not perform implicit type conversions. All operands of an operator call must be of the same type. Examples that are disallowed and will fail to compile:

```nomad
1.2 + 3      # float + int — not allowed
10 > "20"    # int > string — not allowed
true == 1    # bool == int — not allowed
```

- Use the built‑in conversion foreign functions to convert explicitly:

```nomad
r = toFloat 10   # convert int to float
i = toInt 13.2   # convert float to int
n = toInt "42"   # convert string to int
f = x == 1       # convert int to bool
```

Conversion to `string` should be performed via format strings. For example:

```nomad
score = 10
scoreText = $"{score}"  # scoreText == "10"
message = $"Score: {score}"
```
(See the section on [format strings](#format-strings) for more details)

---

## Control flow and loops

Only `bool` expressions are allowed in `if` conditions. Numeric values are not implicitly converted to `bool`.

```nomad
if condition
    # statements
end
```

### Conditional loops

`while` tests before each iteration and repeats while its condition is true.
`until` also tests before each iteration, but repeats while its condition is false.
Conditions must be `bool` expressions.

```nomad
while running
    # statements
end

until finished
    # statements
end
```

Use `do` for a body that executes at least once. Its closing line must include
`while` or `until` and a boolean condition.

```nomad
do
    # statements
end while running

do
    # statements
end until finished
```

### Iterating ranges and collections

Nomad provides the built-in functions `range <stop>`, `range <start> <stop>`, and
`range <start> <stop> <step>`. These functions return a reusable `Range` without
requiring any modules:

```nomad
for value in range 0 10
    print $"{value}"  # 0 through 9
end

for value in range 10 0 (-2)
    print $"{value}"  # 10, 8, 6, 4, 2
end
```

Range arguments are `int` expressions evaluated once when the function is called.
The start is inclusive and the stop is exclusive. The default start is `0` and
the default step is `1`. A direction mismatch or equal bounds produces an empty
range. A zero step raises a runtime error, including when supplied as a literal.
Iteration stops safely at integer limits without wrapping. Each traversal starts
an independent iterator; range values can be stored and traversed repeatedly.
Parenthesize negative arguments to distinguish them from subtraction.
Changing the original argument variables or reassigning the range variable does
not change an iterator that is already traversing the range.

```nomad
names = new List<string>
names.append "Ada"
names.append "Grace"
for name in names
    print name
end

for entry in scores.entries
    print $"{entry.key}: {entry.value}"
end
```

`for value in source` evaluates its source once and uses an independent iterator
for each execution, including nested loops. The loop variable is an ordinary
mutable local, or an existing local or parameter of the element type. Each
iteration assigns the next value to it. Assigning to the variable in the body
does not reposition the iterator. The variable remains available after the loop,
including after `break`, with its last assigned value. An empty loop preserves an
existing value; a new binding retains its normal default value. Nested loops may
reuse the same variable, but their iterators remain independent. Explicit
callbacks capture the value when the callback is created.

```nomad
value = 42
for value in range 0 3
    value = value + 10
end
print $"{value}"  # 12; the body assignment does not affect the next range value

for value in range 0
    # Empty: value remains 12.
end
```

Numeric iteration uses `for value in range ...`; `for value = ... to ... step ...`
is not supported.

`List<T>` and one-dimensional arrays (`T[]`) are iterable. Multidimensional arrays and
maps are not directly iterable; use a map's `keys`, `values`, or `entries` snapshot.
Iteration is live: replacing an element or changing an object stored in a
collection is allowed, and later advances observe updated elements.

Structural changes to a list invalidate its active iterators. Append, prepend,
insert, successful removal, and clearing a nonempty list succeed normally, but
the iterator's **next advance** faults. Failed removals and clearing an empty list
do not invalidate iteration. Mutation followed immediately by `break` is valid.

### Break and continue

`break` exits the nearest enclosing loop. `continue` skips the rest of its body:
conditional loops retest their condition and iterable loops request the next
element. Both statements must be inside a loop in the
same function; a callback cannot break or continue its caller's loop.

Single-line conditional forms do not need an `end`:

```nomad
if finished break
if skipValue continue
```

Loops are synchronous. They do not wait for callbacks or suspend
execution; an unbounded loop can block the calling thread.

---

## Assertions

Use `assert` to require a boolean expression to be `true`. When the expression is `false`, the runtime reports an assertion failure that includes the function name, source line and assertion text.

```nomad
assert score >= 0
```

Assertions are intended for detecting invalid runtime state and cannot be caught
from Nomad code. They default to enabled in development and disabled in packaged
games. Configure `compiler.assertions` or use `--assertions` / `--no-assertions`
to override that default; see [configuration](configuration.md#assertions).
When assertions are disabled, their conditions are still parsed and type-checked, but no condition
evaluation, assertion check, or failure message is emitted. Do not rely on side
effects in assertion conditions. Module assertions, including those in `math`,
follow the same setting as application assertions.

---

## Format strings

Format strings allow embedding values using `$"..."`. Simple `{name}` placeholders
use direct lookup of variables, parameters, constants, or parameterless script
functions. Other placeholders accept normal expressions, including operators,
parentheses, foreign and script function calls with arguments, and object members.
Each expression must return a non-void value. Placeholders are evaluated from left
to right using current values; expression results are converted to text.

Format literals are checked at compile time. `$template` evaluates a string's
`{...}` placeholders at runtime.

Format literals also work in the debug console: `$"{1+2}"` evaluates to `"3"`.

Empty placeholders and missing closing braces are compilation errors. A closing
brace outside a placeholder is ordinary literal text. Backslashes do not escape
placeholder braces; the supported string escape sequences apply to literal text.

```nomad
name = "J-F"
score = 10
text = $"Player {name} got {score} points"
# text is now "Player J-F got 10 points"
```

```nomad
x = 10
y = 20
print $"total = {x + y}"
print $"doubled = {(x + y) * 2}"
print $"nested = {$"total {x + y}"}"
print $"player = {name.toUpper}"
```

Expressions are compiled in the containing function's lexical scope, including
its parameters and captured variables. Quoted strings inside expressions may
contain braces, and nested format strings are supported. Invalid expressions
are compilation errors, not inline error text. Bare foreign function names still
use the simple-placeholder rules; use a call with arguments or a parenthesized
expression to select expression parsing. Object members such as `{name.toUpper}`
and `{name.length}` do not require parentheses. An exact qualified identifier takes
precedence over object member access.

Struct values use the same default representation as class objects: their type
name, without a field dump. For a `Point` struct, `{point}` produces `Point`;
`{point.x}` formats the selected field. Empty structs also produce their type
name. Nested fields, temporary construction/function results, parameters, and
struct `this` are supported in both compiled and dynamic format strings.

Compiled expression placeholders copy captured struct values for each
placeholder. A mutating method called through that capture changes only its
copy; contained class objects remain shared. Dynamic placeholders evaluate
against live interpreter/frame storage instead. For example, if `counter.next`
increments and returns a struct field initially equal to zero:

```nomad
compiled = $"{counter.next} {counter.value}" # "1 0"; counter.value remains 0
template = "{counter.next} {counter.value}"
live = $template # "1 1"; counter.value becomes 1
```

### Format string operator

The format string operator `$` interprets the value of a string-valued expression
as a dynamic format string at runtime:

```nomad
score = 10
message = "Score: {score}"
this.text = $message
```

The string operand is evaluated once. Placeholders are evaluated in order using
the current function's locals, parameters, existing captures, and runtime APIs.
The interpreter also supports this operator using its caller-maintained variables.
Each placeholder must be one value-producing expression; assignments are not allowed.

`$"..."` remains a compiled format literal. Use `$("...")` to dynamically format
a string literal, or `$(expression)` to group a string-valued expression.
Templates are parsed on each use; results and values are not cached. Runtime
formatting is slower than compiled literals and does not decode string escapes again.

Malformed dynamic placeholders preserve the surrounding text and insert an
inline error:

```nomad
score = 10
message = "Score: {sore}"
this.text = $message # "Score: {invalid identifier: 'sore'}"

message = "Score: {score"
this.text = $message # "Score: {missing `}`}"
```

Closed bad placeholders do not prevent later placeholders from being evaluated.
An unclosed trailing placeholder produces a marker and ends processing. Syntax,
name, and type errors are logged with the source location and template byte offset.
A placeholder is parsed and resolved completely before any of its calls execute.
Exceptions thrown by called functions are not converted into inline template errors.
Compiled format literals remain strict: malformed expressions are compilation errors.

---

## Operators

Nomad evaluates operators according to the following precedence order, from highest to lowest. All operator operands must be of the same type; mixed‑type operators are compilation errors.

| Precedence | Operator(s) | Category | Operand Types | Notes |
|-----------:|-------------|----------|---------------|-------|
| 1 | `( )` | Grouping | any | Explicit precedence control |
| 2 | function / foreign function call | Invocation | any | Calls are evaluated before surrounding operators |
| 3 | `!` | Logical NOT | `bool` | Produces a `bool` |
| 3 | `-` | Unary negation | `int`, `float` | Negates the operand |
| 3 | `+` | Unary absolute value | `int`, `float` | Returns the absolute value of the operand (`+(0 - 5)` is `5`) |
| 3 | `sin`, `cos`, `tan` | Trigonometric | `float` | Unary trigonometric operators |
| 4 | `*`, `/` | Arithmetic | `int`, `float` | Multiplication and division; operands must match |
| 4 | `%` | Modulo | `int` | Integer remainder |
| 5 | `+`, `-` | Arithmetic | `int`, `float` | Addition and subtraction; operands must match |
| 6 | `\|` | Bitwise OR | `int` | Integer only |
| 7 | `^` | Bitwise XOR | `int` | Integer only |
| 8 | `&` | Bitwise AND | `int` | Integer only |
| 9 | `>`, `>=`, `<`, `<=` | Comparison | `int`, `float` | Produces a `bool`; operands must match |
| 9 | `==`, `!=` | Equality | `bool`, `int`, `float`, `string` | Produces a `bool`; operands must match. Strings compare by content (case-sensitive) |
| 10 | `\|\|` | Logical OR | `bool` | Short-circuit evaluation |
| 11 | `&&` | Logical AND | `bool` | Short-circuit evaluation |
| 12 | `=` | Assignment | matching types | No implicit type conversion in compiled code |

Following standard arithmetic precedence, multiplication, division and modulo are evaluated before addition and subtraction.

Logical `&&` and `||` are short-circuited.

Examples:

```nomad
a = 10 + 2 * 3       # 16
b = (10 + 2) * 3     # 36
c = a > b && false   # false
d = 17 % 5           # 2
e = 6 ^ 3            # 5
f = !c               # true
```

Notes:

- String concatenation is not supported via operators; use format strings. The only string operators are `==` and `!=`.
- Bitwise operators operate on `int` only.
- Logical operators operate on `bool` only.
- No implicit type conversion is performed.

---

## Functions

### Declaring a function

```nomad
fun simple
    # statements
end
```

### Parameters and returns

Parameters are declared as `name:type` and can be reassigned without changing
their type. Rebinding a parameter does not change the caller's variable. Object
parameters still share their referenced object, so member mutations remain
visible to the caller:

```nomad
fun shout text:string
    text = $"{text}!"
    return text
end
```

Return type is always inferred from `return` expressions. If no `return` is used the function returns `void`.

```nomad
fun add v1:int v2:int
    return v1 + v2 # Returns an int
end

fun noReturn
    # no return -> returns void
end
# or
fun noReturn
    return # Nothing is returned -> void
end
```

Use `return` to return a value or to exit a function early. `return` with no value exits without returning a value (i.e. `void`).

If some branches return a value and others do not, that is a compilation error — return types must be consistent and inferred unambiguously.

A function that returns a value must end every path with a `return`. An `if` only counts as returning when it has an `else` and every branch (including each `else if`) returns. Functions that do not return a value (`void`) may fall through their end.

```nomad
fun clamp x:int
    if x > 10
        return 10
    end
    # Compile error: missing `return` at the end of function 'clamp'.
end
```

Statements after a `return` can never run, so they are a compilation error. This includes statements after an `if` whose branches all return. Declarations (`fun`, `const`, `delegate`, `on`) emit no code and may still follow a `return`.

```nomad
fun oops
    return 1
    x = 2   # Compile error: unreachable code.
end
```

---

### Caller information

Concrete function, method, constructor, and `params` headers may annotate
parameters with `filename` or `linenumber`:

```nomad
fun describe message:string file:filename line:linenumber
    return $"{file}:{line + 1}: {message}"
end

fun describe message:string description:string file:filename line:linenumber
    return $"{file}:{line}: {message}: {description}"
end

description = describe "example"
detailed = describe "example" "more context"
```

The compiler supplies these arguments automatically; do not pass explicit values
for them. `filename` supplies the calling source's basename, including its
extension. `linenumber` supplies the 1-based calling line. No module is required.
Inside the function they are ordinary `string` and `int` values: string members,
integer arithmetic, assignment, forwarding to ordinary parameters, and return
type inference work normally.

`filename` and `linenumber` are registered core type names and cannot be
redeclared as user types. A parameter retains its declared type for automatic
argument supply and signature display, while its value behaves as `string` or
`int`. Foreign declarations, including foreign callable templates, support the
same types.

Native APIs use these same types and values. For example, script log messages
receive the caller's basename, not its full path. The old internal `$file` and
`$line` type names are not registered.

Delegate signatures do not support caller-information annotations in this
increment. Direct calls select an overload using only the arguments written in
Nomad, then supply that overload's caller information. Overloads may have
different numbers or positions of automatic parameters. Those parameters do not
distinguish overloads: declarations with identical visible parameter types are
duplicates.
Caller information identifies the immediate call; forward the supplied values
to ordinary `string`/`int` parameters when a reporting helper needs the original
location.

### Calling a function

Using the functions declared above:

```nomad
simple
total = add 10 20
```

Calls execute synchronously. A value-returning call used as a statement discards
its result.

---

## Scripts: file layout and compilation model

Nomad source files are called *scripts*. A script is a `*.nomad` file on disk; once the compiler has processed it, the result is a *function* that the runtime can call. Scripts are the authoring unit, functions are the runtime unit.

The Nomad compiler is pointed to a directory (the compile root). It scans that directory and all subdirectories for scripts matching `*.nomad` and compiles each script into a function whose name is derived from the relative path.

- A script at `<compile_root>/init.nomad` becomes the function `init`.
- A script at `<compile_root>/entities/player.nomad` becomes `entities.player`.
- Directory separators become `.` in function names.

Name collision rules:

- A function declared inside code with the same fully qualified name as a compiled script will cause a compilation error. For example, a script `/scene/play/intro.nomad` compiles to `scene.play.intro`. You cannot also have a script named `/scene.play.intro.nomad` — that would create a conflicting name.

---

## Foreign functions

### Source declarations and C++ bindings

Declare a C++ implementation without a Nomad body:

```nomad
foreign fun measure amount:int return float
foreign fun notify message:string
```

The trailing `return Type` specifies a result type; omitting it means `void`.
Foreign declarations do not have an `end`. They may appear at script or hub
declaration scope. Class/struct members use the same forms:

```nomad
open hub sample
    class Counter
        private foreign init initial:int

        foreign prop value:int set

        foreign fun advance amount:int return int

        fun make initial:int
            return new sample.Counter initial
        end
    end
end
```

`foreign prop name:Type` declares a getter. Append `set` on the same line for
read/write access, or `private set` to restrict assignments using the existing
property visibility rules. For example:

```nomad
foreign prop playing:bool
foreign prop volume:float set
foreign prop value:int private set
```

Neither accessor has a body or an `end`. The former next-line `set` spelling is
not supported. Ordinary properties retain their existing setter bodies, and
foreign indexers remain read-only. Foreign instance methods retain a receiver;
they are not classified as auto-static.

`foreign` is a contextual modifier before `fun`, `prop`, or `init`, not a globally
reserved keyword. It remains an ordinary identifier elsewhere. This replaces the
former `native` modifier, which is no longer declaration syntax.

Foreign constructors have no return annotation. An explicit foreign constructor,
including a private one, suppresses the implicit parameterless constructor.
Privacy does not change allocation: the C++ constructor remains responsible for
returning a valid initialized object with compatible storage. Foreign struct
constructors use the existing typed struct-storage contract. Declaring foreign
callables does not change collection types or their constructors.

Compilation and source-only analysis resolve these signatures without their
implementations. Application modules bind them after compilation, before script
initialization or entry execution. Missing implementations stop startup with an
error. See [foreign binding APIs](embedding.md#source-declared-foreign-bindings).

### Foreign function templates

Foreign free functions and hub functions can infer type parameters from their
arguments:

```nomad
foreign fun echo value:Element return Element
foreign fun empty signature:delegate<Callback> return Callback[]
```

An otherwise unresolved, unqualified name in a parameter annotation introduces
a callable-local type parameter. Any such name is allowed, not just `T`.
Registered types keep their existing meaning; unknown qualified names and
unknown parameterized type families remain errors. Return annotations reuse
type parameters introduced in parameter annotations.

No `<T>` list follows the function name. Calls infer the types from argument
values, including nested registered families such as `delegate<T>`,
`T[]`, `T[* *]`, and `List<T>`. Repeated occurrences must agree. A typed signature
selector supplies its static callback type; erasing it to bare `delegate`
removes the information needed to infer `T`.
Array type families are built into the language runtime. Load the collections
module to use its list, map, and key/value type families.

Inferred callback parameters still form a contiguous final block. An untyped
inline callback cannot determine its generic signature alone; another argument,
such as a typed signature selector, must supply that information.

The existing overload rules apply: exact matches are preferred over compatible
matches, and equally matching generic and concrete declarations are ambiguous.
Foreign methods, properties, constructors, and ordinary Nomad function bodies
do not introduce implicit type parameters in this increment.

The C++ host binds a specialization factory, not a separate implementation for
every call. Missing factories stop startup like missing ordinary foreign
implementations. `T[]` and `Array1<T>` denote the same one-dimensional type.

Foreign functions are callable entities provided by the runtime/engine and invoked like functions.

```nomad
print "Example"
```

The built-in `print message:string` writes plain text followed by a newline
to standard output, independently of logging levels and sinks. It is available
without any modules. Use format strings to print non-string values.

Available foreign APIs depend on the selected modules. See the [engine API](engine-api.md),
[logging module](nomad-log.md), and [system module](nomad-system.md) for reference.

Foreign function naming follows the same identifier rules as variables and functions.

### Overloading

A function name may have multiple declarations with different parameter counts
or types. This applies to Nomad and foreign functions, including hub members and
overloads declared in different files. The call is resolved from the count and
types of its arguments:

```nomad
i = toInt 13.2    # calls toInt value:float
j = toInt "42"    # calls toInt value:string

hub example
    fun doubled value:int
        return value * 2
    end

    fun doubled value:float
        return value * 2.0
    end
end

assert (example.doubled 3) == 6
assert (example.doubled 1.5) == 3.0
```

An overload whose parameter types match the arguments exactly is preferred over one that merely accepts them. A call that matches no overload, or that matches several equally well, is a compile error.

Because a call is parsed before its overload is chosen, every free-function
overload of a name must be parsed the same way. Invalid native registrations or
source declarations are rejected:

- Overloads may take different numbers of ordinary value parameters, with or
  without automatic caller-information parameters. For nested calls,
  use parentheses to delimit the arguments of the inner call.
- Only ordinary value parameters distinguish overloads; compiler-supplied
  parameters are filled after selection. A free-function name that takes a
  callback, a `then` continuation, a predicate or a message cannot be overloaded.
- Two overloads may not have the same parameter types. Parameter names and return
  types do not distinguish otherwise identical signatures.

An overload set may mix source and foreign implementations; selection does not
prefer one implementation kind. Named callbacks select an overload using the
delegate's parameter types, then apply the ordinary callback compatibility rules.
Overloads may independently return values or return nothing. A statement discards
the selected overload's result; an expression is invalid if that overload returns
nothing. Selection does not fall back to another overload to obtain a value.
File-private declarations retain their own source-file scope rather than joining
same-named public functions or functions private to another file.

---

## Delegates and Messages

Delegates are ready-to-call closures, with any required receiver already bound.
Class messages are method callbacks whose receiver is supplied at invocation.
Both can retain ordinary local captures and be stored in fields, passed to
functions, and returned. Neither declaration creates a handler field or a
subscription collection.

`on` and `trigger` are not standalone Nomad statements. The class-scoped `message`
declaration does not restore the former engine event-registration APIs.

### Declaring a delegate

```nomad
delegate EntityInit
delegate Measure x:float y:float return float

class Scene
    foreign fun createEntity x:float y:float layer:int init:EntityInit
end
```

Declarations have no body or terminating `end`. Omitting `return Type` means
`void`; `return void` is also allowed. Declare delegates only at script or hub
scope, not inside or as members of a class. Names are collected before
signatures are resolved, so parameter annotations can refer to delegates declared
later or in another source file.

Compatible callbacks have the same parameter types/order and return type.
Parameter names document the signature and need not match the implementation.
Each delegate retains distinct declaration metadata, even when two delegate
signatures are compatible.

### Class messages

A message declaration defines a method-callback type with the owning class as
its receiver type. Store a value separately and supply an instance when invoking:

```nomad
class Counter
    message Measure value:int return int
    number = 40
    private operation:Counter.Measure

    fun add value:int
        return this.number + value
    end

    fun listen handler:Counter.Measure
        this.operation = handler
    end

    fun measureOn target:Counter value:int
        return this.operation.invoke target value
    end
end

counter = new Counter
selected = new Counter
selected.number = 50
counter.listen Counter.add
assert (counter.measureOn selected 2) == 52

offset = 1
counter.listen fun value
    return this.number + value + offset
end
assert (counter.measureOn selected 2) == 53
```

In a message argument position, `Counter.add` selects a compatible class method
without calling it or capturing an instance. An inline `fun` or `then` defines
an anonymous method: its `this` comes from invocation, while ordinary enclosing
locals are captured normally. In a delegate argument position, those forms keep
their ordinary lexical `this`. Existing closures are never implicitly rebound
as message handlers; `bind` creates delegate closures, not message callbacks.

Use `handler.invoke instance arguments...` for messages. The instance is always
explicit, including for messages with no ordinary parameters. Direct
`handler instance arguments...` calls and message namespace `invoke` functions
are not provided.

Messages may be public or private and may appear in open or closed classes.
`message` is contextual at class-member declaration position; it remains an
ordinary identifier elsewhere.
`private message OnCreate` limits the type to its declaring class. Message
declarations are not allowed outside a class, including external qualified
declarations. Use fully qualified annotations such as `Counter.Measure`, even
inside `Counter`.
The former `event` declaration spelling is rejected, without a compatibility alias.

The selected instance need not be the object holding the callback field.
Message ownership supplies a receiver type, not additional private access:
handlers declared outside `Counter` cannot access its private members.

Message compatibility includes the owning class, ordinary parameter types/order,
and return type. Equivalent signatures on the same class are compatible;
different owners and delegate closures remain distinct.

`Counter.Measure.empty` clears a value, and `Counter.Measure.isEmpty handler`
tests it. A typed default field such as `operation:Counter.Measure` starts empty.
Invoking an empty value raises a runtime error. Assignment replaces one handler;
it does not add a subscription.

### Signature descriptors

A delegate or message declaration describes a callable signature. Its executable
values are closures or method callbacks respectively. Using a declaration name
as a value selects its signature, not an executable value to invoke:

```nomad
delegate Measure value:int return float

fun describe signature:delegate
    return $"{signature.name}: {signature.parameterCount} -> {signature.returnTypeName}"
end

signature = Measure
assert signature.name == "Measure"
assert signature.parameterCount == 1
assert signature.returnTypeName == "float"
description = describe signature
```

Bare `delegate` parameters and return values accept any signature descriptor.
`delegate<Measure>` is a typed selector for signatures compatible with Measure;
it is not a callback type. For example:

```nomad
fun keepSignature signature:delegate<Measure>
    return signature
end
```

The [system module](nomad-system.md#delegate-signatures) supplies the read-only
`name`, `parameterCount`, and `returnTypeName` properties shown above. Select
`system` directly or select `game`, which loads it automatically. Signature
values themselves do not require that module. These properties describe the
declaration, not a particular executable function.
Copies share immutable signature metadata. A default typed selector selects its
declared signature; a default bare descriptor is unbound, and reading its
properties raises a runtime error. Descriptors have no `invoke` or `empty`
members and cannot be passed as executable callbacks.

An ordinary `Measure` parameter still accepts a compatible callback object, not
a signature descriptor. Concrete selectors require a declared callback type;
`delegate<int>` is invalid. Callable templates and implicit type variables are
not provided by this selector syntax.

### Callback values and invocation

A callback value can be assigned, returned, stored in a member, or forwarded
to a compatible callback parameter. Each delegate declaration provides a
namespace with `empty`, `isEmpty`, and `invoke`. Invoke a value by passing it as
the final argument to the delegate's typed `invoke` function, after its declared
arguments:

```nomad
delegate Measure value:int return int

fun keep operation:Measure
    return operation
end

fun make offset:int
    return keep fun value
        return offset + value
    end
end

operation = make 17
copy = operation
assert (Measure.invoke 25 copy) == 42
```

Copies retain the same closure rather than recapturing its surroundings.
Captured values remain alive after the creating function returns. Invocation
supports scalar, reference, struct, and empty-struct arguments, with those
result types or void.
Struct arguments and captured structs retain their usual value-copy semantics;
contained class references remain shared.

The former callback-first invocation order is removed. Keep the target delegate
last even when the declared arguments are themselves delegates. If an argument
and target have the same delegate type, reversing them can still compile but
invokes the wrong value.

Invocation uses ordinary right-to-left argument evaluation: the target closure
is created or read before the declared value arguments. A parenthesized or
dotted factory may run to produce the closure; its callback body runs only when
`invoke` executes.

Use `Measure.empty` to clear a callback variable or field. Each delegate type has one
preallocated empty value per runtime; assignment releases the previous reference
without changing other aliases or explicitly destroying captured objects.
`Measure.isEmpty operation` tests for an empty value, including a default-unbound
field or an empty value from a compatible delegate type. A real callback with no
statements is not an empty value.

Invoking an empty or default-unbound value raises a runtime error, including for
delegates returning a value. A bare name never implicitly invokes a callback.
For a delegate without parameters, write `Action.invoke operation`. Callback
values have no instance `invoke` member; the former `operation.invoke` form is removed.

With the system module loaded, closures expose read-only target metadata:
`name`, `qualifiedName`, `module`, `fileName`, `sourcePath`, and `isScriptEntry`.
These describe the executable target, not its declared delegate signature.
`sourcePath` is relative to the owning script root; `module` is empty for
application sources and does not come from the enclosing hub. Reading metadata
does not execute the callback. Reading it from an unbound value raises an error.
See [Closure target metadata](nomad-system.md#closure-target-metadata) for
ordinary source-filtering examples.

Generated C++ bindings preserve named delegate values through copyable typed
wrappers. See [generated delegate wrappers](embedding.md#generated-delegate-wrappers).

### Callback forms

A callback argument accepts an existing compatible delegate value, a named
function, an inline `fun ... end`, or a `then` continuation. Inline callbacks capture surrounding variables and
parameters when created.

A named callback supplies only the function name, without arguments.
A bare callable name in a callback position is one argument. Any following
arguments belong to the outer call, not to an implicit closure or partial
application.

Dotted member access and method calls may provide a compatible delegate value,
such as `holder.callback` or `holder.getDelegate value`. Other closure-producing
expressions must be parenthesized, such as `(getDelegate a b c)`. Reading or
producing the delegate value does not invoke its callback body.

When overloads put a value and a callback at the same argument position, a bare
callable name is interpreted as a callback. Parenthesize a nested value call in
that position: use `apply 20 (increment 20) increment`, not
`apply 20 increment 20 increment`. Unparenthesized nested calls remain supported
in positions that take only ordinary values.

For example, `entity.moveToThen x y speed (getDelegate a b c)` passes the returned
delegate. Without the parentheses, `getDelegate`, `a`, `b`, and `c` are separate
outer arguments, and overload lookup rejects the call.

In source declarations and native registrations, callback-typed parameters must
form a contiguous final block: value parameters come first, followed by one or
more callbacks. A value parameter cannot follow a callback. Native registrations
reject known invalid signatures immediately; signatures using deferred types are
checked after those types resolve, before they become callable.

Method and constructor overloads on the same type may have different ordinary
value prefixes, but must have identical callback tails: the same presence,
count, and types of callbacks, in the same order. An inline callback receives
its parameter types from that shared delegate signature. Its body does not
choose between different delegate return signatures. Use distinct method names
for different callback tails, or separately named factories for constructors.
The free-function and hub-function overload restrictions above are unchanged.
Foreign and native constructor overloads follow the same callback-tail rule.
Native methods retain their existing overload restrictions.

### Binding a callback receiver

Use `bind receiver callback` in a callback argument position to retain an
explicit receiver for a named method, inline `fun`, or `then` continuation:

```nomad
delegate Measure value:int return int

class Counter
    number = 40

    fun add value:int
        return this.number + value
    end
end

fun keep callback:Measure
    return callback
end

counter = new Counter
callback = keep bind counter add
inline = keep bind counter fun value
    return this.number + value
end

assert (Measure.invoke 2 callback) == 42
assert (Measure.invoke 3 inline) == 43
```

The entire binding is one callback argument. The receiver is evaluated once
when the callback is created; binding does not execute the method or callback
body. The method name is unqualified and is selected using the expected
delegate's parameter types. Its return type must also match. Use parentheses
around a compound receiver expression, such as `bind (makeCounter 40) add`.

`bind this add` retains the enclosing method's lexical receiver. With an inline
body, `this` refers to the explicitly bound receiver; other surrounding locals
and parameters retain their normal capture semantics. Ordinary callbacks
without `bind` keep their existing lexical receiver behavior and access rights.
Binding a receiver does not grant access to its private members.

Class receivers remain shared references. Struct receivers are captured value
snapshots, with reference-valued fields still shared. Nested callbacks may
capture the bound `this` normally. Later invocation supplies only the delegate's
ordinary arguments, followed by the callback value.

`bind receiver then value` retains the existing continuation behavior: `then`
consumes the remaining function body and must be the last callback argument.
`bind` is contextual in callback positions, not an implicit member on objects
or functions. Creating these callbacks requires compiled source; existing
callback values can still be passed and invoked through the interpreter.

```nomad
fun createSceneWithLogging
    return game.createSceneByNameThen "test" fun
        print $"Created scene {this.id}"
    end
end

sceneId = createSceneWithLogging

game.createSceneByNameThen "test" fun
    this.z = 100
end
```

`then` consumes the rest of the current function body as its callback, without
a closing `end`:

```nomad
game.createSceneByNameThen "test" then
this.z = 100
print "scene created!"
```

It may declare callback parameters, such as `then x y`, and must be the final
callback argument. Use it at the root of a script or function body, not directly
inside an `if` or loop. An explicit `fun ... end` inside a block establishes a
new function body and may use `then` at its own root.

### Custom events as callback fields

```nomad
delegate Changed value:float

class EventSource
    changed = Changed.empty

    fun listen callback:Changed
        this.changed = callback
    end

    fun notify value:float
        callback = this.changed
        if !Changed.isEmpty callback
            Changed.invoke value callback
        end
    end
end
```

Assignment replaces a handler; assigning `Changed.empty` clears it. Copying the
handler to a local keeps the active callback alive if it replaces itself.
Notifications run immediately on the calling VM. A loop over event sources can
broadcast using the same ordinary calls, with filtering and ordering chosen by
the application.

Callbacks must match the complete signature, including its return type.
Value-returning callbacks can be used in expressions; an invocation statement
discards its result normally. Callback errors propagate and do not roll back
earlier side effects.

---

## Error handling

Compile-time errors prevent execution. Runtime errors, such as division by zero,
stop execution and cannot be caught in Nomad code.

---

## Language rules and reserved words

- Nomad is line‑based: one statement per line.
- Line continuation is not (yet) supported.
- Indentation is optional but encouraged for readability.
- Blocks (functions, enums, if, event handlers, callbacks, etc.) are terminated with the `end` keyword. `end` is a reserved word.

Reserved words (cannot use as identifiers):

- `class`
- `const`
- `delegate`
- `else`
- `end`
- `enum`
- `fun`
- `hub`
- `if`
- `open`
- `params`
- `return`
- `struct`
- `then`
