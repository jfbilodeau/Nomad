# System module

Select `system` in `nomad.toml` for math functions, conversions,
callable discovery, live-object counts, and orderly application shutdown:

```toml
[nomad]
modules = ["system"]
```

This module does not open a game
window. It is loaded automatically when a project selects `game`, but does not
load the collections or log modules.
See [Runtime modules](modules.md) for module setup and startup behavior.

The `math` hub is closed: its functions are declared by the system module and
cannot be extended or redeclared by application scripts. The `system` hub remains
open; scripts may add members using `open hub system` blocks. Put custom math
functions in a separate hub.

## Invalid IDs

`system.INVALID_ID` is the integer sentinel `-1`, indicating that no valid engine
ID is available. Use this constant instead of a numeric sentinel in ID-based APIs.

## Object count

`system.objectCount` is a read-only `int` containing the number of live Nomad
objects across the process, including strings, collections, and closures. It
counts each object once regardless of how many references point to it, and
decreases when an object is destroyed. It is available in every build.

```nomad
print $"Live objects: {system.objectCount}"
```

The count includes other runtimes and host-owned Nomad objects. It is not a
count of allocation events, references, bytes, or all native heap allocations.
Inline structs do not add an object unless their contents allocate objects.

For lifetime checks, compare snapshots around a function call after normal
initialization and after the function's locals have been released. Intentional
retention in globals and concurrent allocations also affect the count; unchanged
counts alone do not prove that no leak occurred.

## Plain output and logging

Use the built-in `print` function for plain output; it requires no module:

```nomad
print "Application started"
```

For structured logging, select the independent [log](nomad-log.md) module.

## Math and conversions

| Function | Behavior |
| --- | --- |
| `math.ceiling value` | Round a `float` upward, returning a `float`. |
| `math.floor value` | Round a `float` downward, returning a `float`. |
| `math.round value` | Round to the nearest integral `float`; halfway values round away from zero. |
| `math.truncate value` | Round toward zero, returning a `float`. |
| `math.absolute value` | Return the nonnegative magnitude. |
| `math.minimum first second` | Return the smaller value. |
| `math.maximum first second` | Return the larger value. |
| `math.clamp value minimum maximum` | Limit a value to inclusive bounds. |
| `math.squareRoot value` | Return the nonnegative square root. |
| `math.power base exponent` | Raise the base to the supplied power. |
| `math.hypotenuse x y` | Return the length of a vector without unnecessary intermediate overflow or underflow. |
| `math.sine angle` | Return the sine of an angle in radians. |
| `math.cosine angle` | Return the cosine of an angle in radians. |
| `math.tangent angle` | Return the tangent of an angle in radians. |
| `math.arcSine value` | Return the inverse sine in radians. |
| `math.arcCosine value` | Return the inverse cosine in radians. |
| `math.arcTangent value` | Return the inverse tangent in radians. |
| `math.atan2 y x` | Return the quadrant-aware angle in radians; the vertical coordinate comes first. |
| `math.logarithm value` | Return the natural (base-e) logarithm. |
| `math.logarithm10 value` | Return the base-10 logarithm. |
| `math.exponential value` | Return e raised to the supplied power. |
| `math.toRadians degrees` | Convert degrees to radians. |
| `math.toDegrees radians` | Convert radians to degrees. |
| `toFloat value` | Convert an `int` or `string` to a `float`. |
| `toInt value` | Convert a `float` or `string` to an `int`. |

Math functions take and return `float` values, except that `absolute`, `minimum`,
`maximum`, and `clamp` also accept `int` arguments and return an `int`. All
arguments in an overload must have the same numeric type; use `toFloat` explicitly
when mixing integers with floating-point calculations.

Floating-point domain and range results follow standard numeric behavior:
for example, `squareRoot -1.0` returns NaN, `logarithm 0.0` returns negative
infinity, and overflow can return infinity. `minimum` and `maximum` ignore a
single NaN operand and return NaN when both operands are NaN. `clamp` returns NaN
if its value or either bound is NaN.

With assertions enabled, reversed clamp bounds fail a Nomad assertion rather than being reordered.
`absolute` also fails an assertion for the minimum `int`, whose positive magnitude
cannot be represented by an `int`. These errors identify the math function and
the failed assertion. These checks follow
[the application's assertion setting](configuration.md#assertions); they are
omitted when assertions are disabled. Reversed bounds and unrepresentable
integer magnitudes remain invalid inputs; do not rely on their unchecked results.

String conversions return zero when the string does not start with a number.

```nomad
amount = toInt "42"
rounded = math.ceiling 2.3
distance = math.hypotenuse 3.0 4.0
heading = math.toDegrees (math.atan2 1.0 0.0)
print $"Amount: {amount}, rounded: {rounded}"
print $"Distance: {distance}, heading: {heading} degrees"
```

## Shutdown

Call `system.exit` to request orderly shutdown after the current script
invocation completes:

```nomad
system.exit
```

This module supplies APIs only. Running an application requires a separate
runnable module, which owns its entry point and determines when execution ends.

## Delegate signatures

The system module provides read-only signature metadata through
`system.DelegateSignature`. Both bare `delegate` values and typed
`delegate<Signature>` selectors expose these properties:

| Property | Behavior |
| --- | --- |
| `name:string` | Qualified name of the declared signature. |
| `parameterCount:int` | Number of declared parameters. |
| `returnTypeName:string` | Source name of the return type. |

```nomad
delegate Measure value:int return float
signature = Measure
print $"{signature.name}: {signature.parameterCount} -> {signature.returnTypeName}"
```

These values describe signatures, not executable callbacks. They do not expose
`invoke` or `empty` members. `system.DelegateSignature` cannot be directly
constructed. Reading metadata from an unbound signature raises a runtime error.
See [Delegates and Messages](language.md#delegates-and-messages) for declarations
and invocation.

## Function discovery

`system.getFunctions signature:delegate<T> return T[]` returns a snapshot
of compiled, capture-free Nomad functions with matching parameter and return
types. Parameter names do not affect matching.

```nomad
class Sample
    value = 0
end

delegate Evaluate sample:Sample return int

fun readSample sample:Sample
    return sample.value
end

for callback in system.getFunctions Evaluate
    result = Evaluate.invoke (new Sample) callback
    print $"{result}"
end
```

Discovery does not run the functions, load files, or compile source. It includes
matching file-entry bodies and hub functions throughout the current Runtime.
It does not filter by names, modules, files, or source visibility. Native
functions, methods, constructors, uncompiled declarations, and callbacks needing
captured values are excluded.

Results use catalog registration order. An empty result is a valid zero-length
`T[]` (`Array1<T>`). Later compilation can change a subsequent query's membership without
changing an earlier array. Returned callbacks use normal closure ownership and
can be invoked on another VM in the same Runtime. Like other callbacks, they
must not outlive their Runtime.

The result keeps the statically selected callback type even when the argument
contains another compatible signature descriptor. A bare `delegate` cannot
supply the type argument. Unbound, incompatible, and foreign-Runtime signature
values raise an error.

## Closure target metadata

With the system module loaded, closures expose read-only target metadata declared
by `system.Closure`. A closure is the executable object containing a function
and its captures; a callback is a role that object can serve.

| Property | Behavior |
| --- | --- |
| `name:string` | Short name of the executable target. |
| `qualifiedName:string` | Qualified target name, including any enclosing hub. |
| `module:string` | Owning source module; `""` for application or unowned sources. This is not the hub name. |
| `fileName:string` | Source filename, including its extension. |
| `sourcePath:string` | Path relative to the owning script root, with `/` separators. |
| `isScriptEntry:bool` | `true` for a source file's entry body; `false` for helpers and nested callbacks. |

Use ordinary Nomad conditions to filter discovery results without executing
matching helpers accidentally:

```nomad
delegate RegistrationScript

for callback in system.getFunctions RegistrationScript
    if callback.module == "" && callback.isScriptEntry
        if callback.sourcePath == "tests/registration.nomad"
            RegistrationScript.invoke callback
        end
    end
end
```

Paths are relative to the configured script root, not the project directory.
For example, `res/scripts/tests/registration.nomad` under a `res/scripts` root
has source path `tests/registration.nomad`. Module-owned files are relative to
that module's scripts root. When a host supplies source directly without a
relative path, `sourcePath` retains its supplied source label.

Reading these properties does not invoke the target or copy its captured
values. Captured closures expose the same target metadata, although discovery
still excludes closures that require captures. Metadata belongs to the target,
not the signature: `Query.name` on a signature descriptor describes the declared
signature, while a closure's `name` describes the actual function.

Reading target metadata from an unbound closure raises a runtime error.
`system.Closure` cannot be directly constructed and is not an erased callback
parameter type; invocation and parameter annotations retain their existing
typed callback rules.
