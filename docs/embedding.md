# Embedding Nomad in C++

Nomad's scripting language can be embedded without the game engine. When building
as part of the Nomad source tree, link your host target to `Nomad::Language`.
See [building from source](building.md) for toolchain requirements and the
[language guide](language.md) for script syntax.

## Ownership

The host owns the `Runtime`, interpreters, virtual machines, and interpreter
contexts. Destroy contexts before their borrowed interpreter, interpreters before
their borrowed VM, and VMs before the runtime.
Types and callables used by a context must remain valid.

- `Runtime` owns registered APIs, types, callables, and bytecode.
- `VirtualMachine` executes compiled functions and provides the execution
  environment for native calls, object members, and dynamic variables.
- `InterpreterContext` borrows an interpreter and owns interpreter
  variables, its latest typed result, and its latest error. It can additionally
  borrow a script frame.
- `Interpreter` borrows one VM and provides execution and value operations.
  Pass the interpreter when constructing a context; the context obtains its VM
  from that interpreter. Keep the context to retain interpreter
  variables between executions. `context.getInterpreter()` returns the supplied
  instance by const reference; contexts may share an interpreter without sharing
  their variables or results. Temporary interpreters cannot be borrowed.

Neither the interpreter nor its context creates or owns a VM. Interpreters are
noncopyable, and `interpreter.getVirtualMachine()` returns the borrowed VM by reference.

Create an owning Runtime with `Runtime::create()`, which returns
`std::unique_ptr<Runtime>`. Direct construction is private. The factory initializes
the compiled-in core before returning; a core initialization failure throws.

`Runtime::createVirtualMachine()` returns a new caller-owned VM. Retain that VM
for repeated execution; Runtime does not cache or own an ordinary execution VM.
Each VM has independent stacks, results, receivers, and execution state, while
registered APIs and shared variables belong to their common runtime.

`Runtime::getObjectCount()` counts all live NomadObjects, including strings.
The string-only `NomadStringObject::getLiveCount()` and
`RuntimeValue::getLiveStringCount()` diagnostics have been removed. Compare
object counts over an appropriate ownership scope: retained values and shared
empty values also contribute to the total.

Use `machine->executeFunction(functionId, arguments)` to execute and discard a
scalar/reference/void result without copying it. The overload taking a
`RuntimeValue& returnValue` supplies an owned copy; free that copy through the
function's return type. Supply separate output storage, not the VM's result
register. Closure-pointer overloads provide the same ownership contract; the
no-result closure overload additionally discards full and empty struct results
without copying them and restores the enclosing VM registers. Explicit struct
arguments and returned struct values require typed interpreter calls instead.

The host is responsible for calling `Runtime::initializeScripts()` before
executing scripts that need shared initialization. VM execution does not
perform initialization or check whether it has run.
Runtime executes that once-only initialization using a temporary VM, then
discards it.
Raw VM `run` and prepared-frame execution retain their lower-level contracts.

## Built-in core initialization

`Runtime::create()` is the single public creation factory:

```cpp
#include <nomad/core/Bindings.hpp>
#include <nomad/script/Runtime.hpp>

auto runtime = nomad::Runtime::create();
auto compiler = runtime->createCompiler();
```

The factory compiles the embedded core declarations, creates the canonical
native-backed string type, and binds its generated foreign implementations
before callers configure or compile optional modules. Core is compiled into
`Nomad::Language`, not loaded as a DLL module. No SDK directory or source-file
access is required, and core is available with no configured modules. Do not
list it as an optional DLL module.

Core registration runs outside the Runtime constructor. A failure propagates
without returning a partially initialized Runtime. Repeating `registerCoreModule`
on a ready Runtime is harmless; separate runtimes have separate metadata.
The former `createForBootstrap()` factory and legacy string registrations are
removed.

Core source declares all existing string properties, methods, and the read-only
indexer: `length`, `byteLength`, `isEmpty`, casing, trimming, case-sensitive
searches, and `foreign prop [index:int]:int`. String indexing returns the Unicode
code point as an integer, not a string. Other member behavior is unchanged.
`byteLength` and `isEmpty` remain usable with malformed UTF-8. Operators retain
their native registration. `StringBinding`
aliases the generated core string handle; string parameters/results still use
`NomadString`. Bindings retain no VM or Runtime; keep their Runtime alive.

ModuleHost uses the same factory. Optional modules retain their shared
compilation lifecycle; creating core does not run application initializers or
the application entry point.

### Native-backed source declarations

For executable compilation, `foreign class` creates a type using a previously
registered native class factory. It does not attach to an existing type or allocate ordinary
ScriptObject storage:

```nomad
foreign class string
    foreign prop length:int
    foreign prop byteLength:int
    foreign prop isEmpty:bool
    foreign prop [index:int]:int
    foreign fun contains text:string return bool
    foreign fun endsWith text:string return bool
    foreign fun startsWith text:string return bool
    foreign fun toLower return string
    foreign fun toUpper return string
    foreign fun trim return string
    foreign fun trimEnd return string
    foreign fun trimStart return string
end
```

Hosts register factories through `Runtime::registerNativeClassFactory`.
The factory receives the owning Runtime and a reserved TypeId, and must return
a closed ClassType with that owner, ID, and declared name. It runs only when
the source declaration creates the type. Missing factories during executable compilation, duplicate type
names, incompatible descriptors, and non-foreign members are rejected.
No implicit constructor or stored-field initializer is added.

`CompilationTarget::Analysis` can resolve foreign class interfaces without
registered factories. Binding generation and source-only editor analysis use
this path without loading native modules. A registered factory still takes
precedence, including its validation errors; analysis does not replace a failed
factory with source-only metadata.

Source-only descriptors cannot be used for executable compilation or script
initialization. For execution, create a fresh Runtime, register the actual
native type factories before compiling the declarations, then bind their
implementations before initialization. No object state or instances are created
for source-only foreign class metadata.
`Runtime::validateNativeBindings()` rejects these descriptors;
`TypeManager::validateNativeClassFactories()` performs that descriptor-only
check. Compiler phase callbacks can inspect `CompilerContext::getCompilationTarget()`
to distinguish analysis from executable compilation.

### Direct native binding POC

Internally, the generated core interface provides `registerStringType<Native>(runtime)`
before source compilation and `bindStringMembers<Native>(runtime)` after its
declarations exist. Core uses the existing `NomadStringObject`; it adds no
adapter object, separate state allocation, or host-handle forwarding on native
calls.

The implementation supplies a `TypeDescriptor` alias and exact native member
signatures. The generated `StringImplementation` concept checks the descriptor
constructor and members. Getters use `get<Property>(VirtualMachine&) const`,
setters use `set<Property>(VirtualMachine&, value)`, and methods use their source
name with the VM first. A method implementation may be const or non-const;
either form must have the exact generated parameter and return types. Getter
and setter constness requirements are unchanged. Parameters use the generated C++ value types, including
const references for strings. Missing or incompatible declarations fail
compilation; referenced methods without definitions fail native linking.

Each generated entry point validates the native payload, marshals arguments,
and calls the implementation directly. The string `getLength(machine)` overload
counts Unicode code points; its existing parameterless `getLength()` remains
the native byte count. The const `startsWith(machine, text)` method checks both
strings for valid UTF-8 before comparing the full stored prefix.
`getIndexedValue(machine, index)` and the generated
`StringBinding::invokeGetIndexedValue(machine, index)` return a `NomadInteger`
containing the Unicode code point; an embedded null returns zero. They reject
malformed UTF-8, negative indices, and out-of-range indices.

The casing and trimming methods return owning `NomadString` values. Generated marshalling
returns an owned Nomad string without changing the receiver. The result remains
valid after its receiver or invoking VM is released, while its Runtime lives.
Unicode casing, embedded nulls, and malformed-UTF-8 errors follow the existing
string method contract.

This POC supports constructors, properties, methods, and read-only foreign
indexers on factory-backed class interfaces, including opaque declarations with
no members. Memberless interfaces still generate native type-registration and
metadata-binding entry points; they do not add an implicit constructor.
An indexer implementation uses
`getIndexedValue(VirtualMachine&, indices...)`, with the generated argument and
return types; it may be const or non-const.
For each declared `foreign init`, generated native-backed bindings require an exact
static `Native::create(VirtualMachine&, arguments...)` overload returning
`Native*`. Argument types match the generated C++ interface, including
`const NomadString&` for strings. The factory receives the caller's VM and
transfers one owned reference to a non-null object. Do not retain the VM.
Returning null or throwing reports a constructor failure; factories must release
their own partially allocated state when throwing.

Generate native-backed interfaces with the ordinary `nomad generate-bindings`
command; no handwritten binding model or built native module is required.
Use `register<Type>Type<Native>(runtime)` before executable compilation and
`bind<Type>Members<Native>(runtime)` afterward to bind these factories alongside the
class members. Missing or incompatible factory declarations fail compilation;
declared factories without definitions fail linking. Only explicitly declared
constructors are exposed. The built-in string still has no constructors.

This does not change ordinary generated foreign implementation contracts or
add writable string indexing. Generated host handles remain available for C++ callers
invoking Nomad, but are not used on the direct native invocation path.

## Experimental generated script bindings

`nomad generate-bindings <module-directory>` produces a C++ header, binding source,
module-registration source, and `nomad-module.cmake` inventory.
Generate explicitly and commit the outputs; use
`--check` to verify freshness without writing files. See [CLI reference](cli.md#experimental-module-bindings)
for supported declaration shapes and dependency discovery.

Consume the inventory explicitly; it never invokes a generator:

```cmake
include("${MODULE_DIRECTORY}/generated/nomad-module.cmake")
target_sources(my_host PRIVATE ${NOMAD_BINDING_HEADERS} ${NOMAD_BINDING_SOURCES})
target_include_directories(my_host PRIVATE "${NOMAD_BINDING_INCLUDE_DIRECTORY}")
target_link_libraries(my_host PRIVATE Nomad::Language)
```

For the owning native module, use the generated CMake function:

```cmake
include("${MODULE_DIRECTORY}/generated/nomad-module.cmake")
add_library(my_module SHARED Module.cpp Implementations.cpp)
nomad_add_module_bindings(my_module)
target_link_libraries(my_module PRIVATE Nomad::Language)
```

This includes `${NOMAD_BINDING_MODULE_SOURCES}` and enforces strict native
linking: a missing required foreign implementation fails the module build.
The inventory also rejects changed, added, or removed script inputs and changed
generated files. Regenerate bindings before building after these changes.
Line-ending differences between LF and CRLF do not invalidate the inventory.
These checks do not run the generator during a build.

The owning module's single `configureModule` export calls
`generated::<module>::configureBindings(*context)`. This supplies
binding setup through `context->tools.setBindings(...)` so ModuleHost can bind required native implementations
after source signatures exist and validate/register the generated contracts
after successful compilation, including VM-less analysis. The generated
module-only source supplies this namespaced helper, not another DLL export.
Compile it into the owning module with its required native implementations;
standalone consumers need only the generated header and binding source.
Configuration does not require script types to have been compiled.

Source-only binding analysis recognizes the existing conversion primitives
when analyzing `system` or a module that depends on it. It still loads no
native module libraries and executes no module initializers.

The generated module state borrows its session's Runtime; it does not own it or
retain a VM. Resolved metadata stays in the Runtime-owned cache. The host clears
that borrowed state during teardown before unloading the DLL, allowing a later
session to register a different Runtime even when the library remains loaded.
Contract validation errors are compilation diagnostics and prevent startup.
The same generated module entry automatically wires required foreign
implementations during the existing parse phase, before function bodies need
generic specializations. No handwritten bind-all call is required.
Native modules provide a `ModuleBindings` instance through
`context->tools.setBindings(bindings)` during `configureModule`.
The generated `configureBindings(context)` helper supplies an implementation
automatically. The host borrows it; the module must keep it alive through binding
release and until its library is unloaded.

Custom DLL hosts invoke the interface's `bindImplementations(runtime)` after
declaration collection and before parsing bodies, and `registerBindings(runtime)`
after successful compilation, including analysis. After successful registration,
call `releaseBindings()` once during host teardown, after the Runtime and module
callback objects are destroyed but before DLL unload. Release is `noexcept`
and must not access the destroyed Runtime. These operations are binding support,
not extra module lifecycle stages. Modules without binding support need not
provide an instance.

Registration against a different Runtime without releasing the previous module
state fails explicitly. The former binding callback table is unsupported.
Rebuild native modules and hosts together against the same SDK.

Generated names live in `nomad::generated::<module-name>` with module hyphens
changed to underscores. Qualified script type names use underscores in C++;
for example `log.FileSinkConfiguration` becomes `log_FileSinkConfiguration`
in `nomad::generated::log`. Stored fields expose `getXXX()` and `setXXX(value)`.
Enum numeric mappings and script names are preserved. Enum members that are C++
keywords receive a trailing underscore in C++ (`static` becomes `static_`);
other member names are unchanged. Collisions after escaping and other unsupported
names are errors.

The generator supports class and struct fields, properties, methods,
and constructor overloads, plus hub variables, constants, properties, and
functions. Fields and callable signatures can contain primitive, string, enum,
class, named delegate, complete struct values, including empty structs, and
writable one-dimensional arrays with non-array elements. Referenced dependency
types receive wrappers; unrelated dependency declarations are omitted. Generated
type wrappers are trusted C++ interfaces: private members, setters, and constructor
overloads are accessible without relaxing Nomad source visibility.

Generated method and hub-function names start with `invoke`, followed directly
by the capitalized source name: `setVel` becomes `invokeSetVel`, not
`invoke_SetVel`. Overloads keep the same generated name. Stored-variable and
property accessors retain their `get`/`set` names, so a `vel` property can coexist
with a `setVel` method without a C++ naming conflict. Leading underscores are
preserved after the prefix: a private `_v` field exposes `get_v` and `set_v`.
Constructors, binding helpers, and delegate invocation retain `create`, `bind...`,
and `invoke`, respectively.

Generation analyzes scripts without running them or loading native modules.
Anonymous callback signatures and other generic value types are unsupported. Stored hub struct variables
are also unsupported; use a struct-valued hub property or function instead.
General class/struct/hub usage is described under
[bound wrappers](#runtime-type-adapters-and-bound-wrappers).

Configuration classes with primitive/enum fields and a single parameterless
constructor retain the existing interface below.

Enum fields additionally expose an integer getter and setter overload:

```cpp
log_Level getLevel() const;
NomadInteger getLevelAsInteger() const;
void setLevel(log_Level value);
void setLevel(NomadInteger value);
```

Each generated enum also provides `<enum-name>ToInteger(value)` and
`<enum-name>FromInteger(value)`, such as `log_LevelToInteger` and
`log_LevelFromInteger`. These are `constexpr`, `noexcept` static casts.
Enum accessors and conversions preserve every `NomadInteger` value, including
unnamed enum values; they do not validate membership. The receiving native API
is responsible for rejecting values it does not support.

Class wrappers expose `typeReference()` without requiring a runtime or compiled
scripts:

```cpp
using Settings = nomad::generated::log::log_FileSinkConfiguration;
auto configurationType = Settings::typeReference();
auto levelType = nomad::generated::log::log_LevelBinding::typeReference();
```

Both return `nomad::TypeReference`, declared in
`<nomad/modules/TypeReference.hpp>`. Its `name` owns the fully qualified script
type name, such as `log.FileSinkConfiguration` or `log.Level`; it contains no
runtime pointer or resolved ID. An enum retains its C++ `enum class` API and
gets a separate `<enum-name>Binding` companion for `typeReference()`. Companion
name collisions are generation errors. These references describe types only:
they do not register or resolve types, validate contracts, or enable deferred
native registration by themselves.

For native registration, call the generated `deferTypes(Compiler&)` once to
obtain a `DeferredTypes` bundle containing all generated enum and class types:

```cpp
const auto types = nomad::generated::log::deferTypes(*context->compiler);
const auto parameter = nomad::defParameter("configuration", types.sinkConfiguration, "");
// types.level is available for enum parameters and return types as well.
```

Bundle fields use camelCase qualified names, omitting a leading hub matching the
module name: `log.SinkConfiguration` becomes `sinkConfiguration`, while
`dependency.Mode` becomes `dependencyMode`. Field and bundle-name collisions are
generation errors. Repeated calls reuse that compiler's placeholders; nothing is
cached globally or registered in the runtime's type catalog. Every requested
type must be supplied by the script declarations before compilation completes.
Bundle pointers remain placeholders, not forwarding types; use resolved native
signatures or runtime type lookup after compilation.

Compile the module scripts into the host runtime before using a wrapper.
`ModuleHost` includes selected modules' scripts automatically and invokes the
generated DLL registration hook when the owning module includes it. Bare runtimes
must compile those declarations explicitly; ordinary generated value operations
and `bind(runtime)` still validate their contracts on demand.

```cpp
#include <nomad/generated/log/Bindings.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

// runtime already contains the compiled module script declarations.
nomad::VirtualMachine machine(&runtime);
using Settings = nomad::generated::log::log_FileSinkConfiguration;
const auto& binding = Settings::bind(runtime); // Optional eager validation.
auto settings = Settings::create(machine);
settings.setDirectory("logs");
auto sameObject = Settings(machine, settings.getObject());
```

- `create(machine)` runs the ordinary script constructor and class field
  initializers. Defaults are not copied into C++. Compiling/generating bindings,
  wrapping an existing receiver, and copying a wrapper do not run initializers.
- The first `bind(runtime)`, construction, or wrapping validates the runtime-local class, exact stored-field
  names and types, ordinary zero-argument constructor, and referenced enum
  names/numeric mappings. Accessor properties and unsupported shapes are rejected.
  The helper caches the resolved class, constructor ID, member-variable IDs, field
  indexes. Equivalent contracts share one binding in the Runtime-owned cache,
  never global mutable IDs. All VMs belonging to that Runtime reuse it.
- Configuration-class wrappers derive from `ScriptBindingObject`, inheriting receiver
  ownership, `getObject()`, `getRuntime()`, and `getBinding()`. Field accessors use
  numeric contract slots mapped to cached runtime field indexes, not string
  lookups or repeated schema validation. Contract slots are independent of script
  declaration order. Adding class members does not freeze the class or invalidate
  existing slots; bindings do not automatically revalidate later extensions.
- Wrapping borrows the input pointer and retains its own intrusive reference.
  Copies retain another reference; moves transfer it. Destruction releases it.
  `getObject()` is borrowed; use `addRef()` if retaining it beyond the wrapper.
  No `shared_ptr` is put in a `RuntimeValue`.
- The runtime owns the cache and must outlive returned binding references,
  reference-valued wrappers, and receivers. Do not
  unload or replace registered types/bytecode while wrappers are live. Neither
  bindings nor wrappers extend runtime lifetime or make access thread-safe.
- Wrong runtime, VM, class receiver, missing declarations, field-type mismatch,
  and enum mapping mismatch throw `NomadException`.
  Moved-from handles cannot be accessed. Strings cross the interface by value
  with their full length, including embedded nulls.

`<nomad/modules/ScriptBindingObject.hpp>` supplies the shared wrapper base.
`Runtime::getScriptBindings()` returns the canonical runtime-owned cache; hosts
do not need to construct or retain a separate `ScriptBindings`.
Its `getClassBinding(contract)` retains a contract snapshot, so
the input contract need not outlive the call. The returned `ScriptClassBinding`
and reference-valued wrappers must remain within the runtime's lifetime. Its primitive slot
accessors check bounds and access types; integer access can also read/write a
contracted enum without validating its numeric value.

Host-side binding support is available under `<nomad/modules/...>`, including
`BindingGenerator.hpp` for programmatic generation.

## Source-declared foreign bindings

Foreign declarations use ordinary class/struct/hub metadata and existing native
call instructions. Module configuration registers native APIs and compiler
extensions; module and user sources compile together. Generated modules call
`configureBindings(*context)` to supply their required implementation bindings.
Manual compiler extensions can register `Compiler::registerPhaseHook` during
configuration to attach implementations after the declarations are available.

Nomad uses the contextual `foreign` modifier; the C++ `Native*` API names below
remain unchanged.

`Runtime::bindNativeFunction(id, function)`, `bindNativeMethod(id, function)`,
and `bindNativeConstructor(id, function)` accept existing callable IDs and
`NativeFunctionFn` callbacks. They do not register another signature. An invalid
target kind/ID or empty callback throws `NomadException`; a successful binding
may be replaced later without freezing declarations.

For a foreign property, obtain its getter/setter callable IDs from property
metadata. Class/struct accessors are native methods; hub accessors are native
functions. Bind only declared accessors. The implicit setter parameter is named
`value` and has the property's declared type.

`declareNativeFunction`, `declareNativeMethod`, and `declareNativeConstructor`
register signatures without requiring callbacks. Ordinary `registerNative*`
APIs still require their implementations. `registerAccessorProperty` connects
class/struct method accessors; `registerHubAccessorProperty` connects hub
function accessors. Both accept native or Nomad callables. The former
`registerScriptAccessorProperty` API has been replaced.

`Runtime::validateNativeBindings()` reports missing native implementations.
Application startup validates bindings before script initializers and entry
execution; `initializeScripts()` also validates before starting initialization.
Missing-binding failures do not execute initializers and can be retried after
binding the implementation. Source-only analysis does not require bindings and
does not execute them.

C++ native constructors keep their existing allocation/initialization contract:
return an owned, non-null object reference for class construction, or populate
the supplied typed storage for struct construction. Host code must supply
compatible receiver/storage pairing and initialize any required Nomad fields;
foreign declarations do not unify native and script allocation paths.

### Foreign function template bindings

Source foreign free/hub function templates have their own
`NativeFunctionTemplate` metadata in the Runtime callable catalog. Their
declaration IDs are not executable native functions.
`Runtime::getNativeFunctionTemplate(id)` borrows that metadata; ordinary
`getNativeFunction(id)` returns null for a template declaration. Parameter and
return spelling is available through `Callable::getParameterTypeName(index)` and
`getReturnTypeName()`, including generic patterns.

Bind the source declaration using
`Runtime::bindNativeFunctionTemplate(id, factory)`. The factory receives the
inferred type arguments, concrete parameters, and concrete return type, and
returns an ordinary `NativeFunctionFn`. It may capture the supplied type pointers,
which belong to the Runtime; do not retain references to the supplied vectors.
The generated callback receives the caller's VM through the existing native-call
contract. It must obey the ordinary result ownership and aggregate-storage rules.
The VM result register is borrowed scratch. Build an owned copy in initialized
local storage and transfer it with `setResult`; do not use `getResult()` as an
owned destination for `Type::copyValue`.

For a source declaration such as:

```nomad
foreign fun empty signature:delegate<Callback> return Callback[]
```

a host using the fundamental language runtime can bind:

```cpp
runtime.bindNativeFunctionTemplate(
    runtime.getFunctionId("empty"),
    [](
        const std::vector<const nomad::Type*>&,
        const std::vector<nomad::Parameter>&,
        const nomad::Type* returnType
    ) -> nomad::NativeFunctionFn {
        const auto* array = dynamic_cast<const nomad::Array1Type*>(returnType);
        if (array == nullptr) {
            throw nomad::NomadException("Expected an Array1 specialization");
        }

        return [array](nomad::VirtualMachine* machine) {
            nomad::RuntimeValue result;
            array->initValue(&result);
            machine->setResult(result);
        };
    }
);
```

Include `<nomad/collections/Array1Type.hpp>` and
`<nomad/collections/Array1dObject.hpp>` alongside the Runtime/VM headers.
Array types are registered automatically by Runtime and are supplied by
`Nomad::Language`; no collections module is required for this binding.
The source array spellings normalize to the existing native descriptors:
`T[]` and `T[*]` use `Array1<T>`, and two/three stars use `Array2<T>`/`Array3<T>`.
`Type::getTypeName()` preserves those native names; `getSourceTypeName()` reports
the bracket spelling for mutable arrays. No additional storage type is created.
Concrete specializations are shared across VMs in the Runtime and reused for the
same inferred type arguments. Binding after compilation populates already
created specializations. Replacing a factory updates those implementations
without freezing declarations.

Invalid IDs, empty factories, and factories returning empty callbacks raise
`NomadException`. Binding prepares existing implementations before replacing the
factory; a failing replacement does not publish an empty implementation.
Startup validation requires factories even for unused template declarations.
Source-only compilation and analysis do not require or execute implementations.

Readonly `Runtime::resolveFunction`/`resolveCallables` do not instantiate
templates; use the compiler or Interpreter source-call path for inference.
`Runtime::specializeNativeFunctionTemplate` registers a validated concrete
signature and returns its ordinary native callable ID.

Generated public hub bindings support foreign function templates through
specialization factories. A template does not receive a concrete invocation
wrapper: its generated `bind<Name>Factory` helper accepts the ordinary
`NativeFunctionTemplateFactory` signature. The owning module must define the
generated `create<Name>Specialization` implementation entry point.
Overloaded generic declarations that would share the same factory-helper name
are rejected during generation.

### Required module implementations

For each source foreign class or public hub callable, generation declares a
`<Type>ForeignImplementation` or `<Hub>ForeignImplementation` class in
`Bindings.hpp`. Define every declared function in the owning module's C++
sources. The generated module entry references each definition automatically.

For example:

```cpp
namespace nomad::generated::sample {

NomadObject* sample_CounterForeignImplementation::construct(
    VirtualMachine&,
    NomadInteger initial
) {
    return new CounterObject(initial);
}

NomadInteger sample_CounterForeignImplementation::getValue(
    VirtualMachine&,
    const sample_Counter& receiver
) {
    return static_cast<CounterObject*>(receiver.getObject())->getValue();
}

NomadInteger sample_CounterForeignImplementation::invokeAdvance(
    VirtualMachine&,
    const sample_Counter& receiver,
    NomadInteger amount
) {
    return static_cast<CounterObject*>(receiver.getObject())->advance(amount);
}

} // namespace nomad::generated::sample
```

Required methods and hub functions use `invoke<Name>`, properties use
`get<Name>`/`set<Name>`, and constructors use `construct`. Every declared
overload and accessor needs its own definition, including private class members
and setters. Definitions take the active `VirtualMachine&` explicitly and
instance definitions also borrow the generated receiver handle. Constructors
transfer an owned, non-null `NomadObject*`; the host remains responsible for
compatible native allocation and storage.

For a class declaration such as `foreign prop [index:int]:string`, define
`invokeGetIndexedValue(VirtualMachine&, const <Type>&, NomadInteger)` on its
generated `<Type>ForeignImplementation`. The result uses the ordinary generated
C++ value type, such as `NomadString` here. Multiple index counts generate C++
overloads. Generated host handles expose `invokeGetIndexedValue(machine, ...)`;
manual bindings use `bindGetIndexedValue<Receiver>(runtime, callback)`.
These C++ names do not add a named Nomad method: source code uses `value[index]`.

Foreign templates instead require a factory returning `NativeFunctionFn` from
the type-argument vector, resolved parameter vector, and resolved result type.
Factories run during specialization, without a VM. Their returned callbacks
receive the actual caller's VM through the existing native callback interface.

A definition with an incompatible signature fails C++ compilation. An omitted
definition fails native linking, even if no script currently calls it. Added
foreign declarations first fail the CMake freshness check; after regeneration
their missing definitions fail linking. Runtime-loaded source overrides still
receive shared binding-contract validation, since they are not visible to the
C++ compiler. These checks do not freeze Runtime declarations or prevent rebinding.

Generation rejects unsupported owned foreign declarations rather than silently
leaving them outside the required contract. This includes foreign struct
receivers, foreign free functions outside hubs, and inaccessible foreign owners
or file-private hub declarations. Such language declarations remain available
to hosts using the manual runtime APIs instead of generated module contracts.

### Generated implementation-binding helpers

`generate-bindings` emits a separate `<Type>ForeignBindings` class for foreign
class callables and `<Hub>ForeignBindings` for public foreign hub callables.
Qualified Nomad names are flattened in the same way as other generated names.
These lower-level helpers remain available to embedded hosts and for deliberate
runtime rebinding. They do not replace the required definitions in an owning
generated module. Do not register duplicate signatures or manually unpack VM
arguments when a typed helper is available.

For `sample.Counter`, for example:

```cpp
using CounterBindings = nomad::generated::sample::sample_CounterForeignBindings;

CounterBindings::bindConstructor<CounterObject>(
    runtime,
    [](nomad::NomadInteger initial) {
        return new CounterObject(initial);
    }
);
CounterBindings::bindGetValue<CounterObject>(
    runtime,
    [](const CounterObject& object) {
        return object.getValue();
    }
);
CounterBindings::bindAdvance<CounterObject>(
    runtime,
    [](CounterObject& object, nomad::NomadInteger amount) {
        return object.advance(amount);
    }
);
```

`CounterObject` must derive from `NomadObject`. Constructor callbacks transfer an
owned, non-null pointer; method/accessor callbacks borrow a correctly paired C++
receiver by reference. The host remains responsible for compatible allocation
and field storage. Hub callbacks take only their declared parameters.

Helpers are named `bind<Method>`, `bindGet<Property>`, `bindSet<Property>`, and
`bindConstructor`. Overloads are selected by the callback's exact C++ signature,
without repeating Nomad parameter names or types at the binding site. Private
class methods/constructors and private setters can be bound by the trusted host
and invoked through the generated type wrapper.
Referenced dependency types do not gain implementation-binding helpers.

Parameter/result mappings are the same as generated wrappers: `NomadBoolean`,
`NomadInteger`, `NomadFloat`, `NomadString`, generated enums, class-reference
wrappers, generated named-delegate wrappers, and full struct-value wrappers. Numeric and enum types must match
exactly; no implicit C++ numeric conversions are accepted. Parameters may use
values or const references when copyable; noncopyable wrappers use const
references. Return values are owned values, or `void`. Strings retain embedded
nulls; struct arguments/results are independent snapshots. Enum values preserve
their underlying integer without imposing a range restriction.

Writable one-dimensional `T[]` and `Array1<T>` values map directly to the existing
`nomad::Array1dObjectRef`, including in fields, properties, constructors, delegate
signatures, and foreign callbacks. No per-element collection wrapper is generated.
Aliases share the ordinary Nomad array and mutations; returning an array does
not copy its elements. Zero-length arrays remain real array objects. Null C++
references, wrong payloads, and incompatible element types or runtimes raise
`NomadException` rather than becoming an empty array.

Use the existing `Array1dObject` constructors and `getValue`/`setValue` methods
for native access. Construct it with the receiving runtime's element descriptor
and retain it with `Array1dObjectRef`. These references do not retain a VM or the
runtime's type metadata; release them before that runtime is destroyed.
Different element types share the same C++ reference type, so overloads that
would have identical C++ signatures are rejected during generation.

Copyable non-generic lambdas, free-function pointers, and matching `std::function`
callbacks are supported. Mutable capture state persists across calls. Null/empty
callbacks, wrong callable categories, stale signatures, and incompatible
reference-valued results raise `NomadException`. A binding may be replaced; a failed replacement
does not install an empty callback.

Declaration-binding helpers take `Runtime&` and work without a VM. Generated
wrappers acquire the cache from the active VM's Runtime automatically. Captured
references must outlive the callback's use. Do not
retain references to callback argument wrappers after returning; copy the value
or typed object/delegate handle instead. Struct values and ordinary class handles
retain neither an interpreter nor a VM. Reference-valued fields must still belong
to the runtime receiving them. Scalar/string-only structs can be passed between
runtimes with matching generated layouts.
Callback exceptions follow the existing VM contract; these helpers add no global
unwind policy or thread safety.

Anonymous callback signatures, read-only/multidimensional/nested arrays, and other
concrete generic collection signatures remain unsupported by typed wrappers.
Foreign function templates use factory bindings
as described above. Ordinary Nomad callables do not receive required native
implementation entry points.

## Runtime type adapters and bound wrappers

`TypeAdapter` resolves a `BindingType` contract against one runtime. Contracts
describe the stored variables, properties, method signatures, and constructor
overloads a wrapper uses; additional class members are allowed. Generated struct
contracts require the exact physical layout, including private fields and nested
structs. Changed field types, ordering, counts, or widths require regenerating
bindings. Each requested
signature must match exactly, including its return type. Missing members or
incompatible types raise `NomadException` when the adapter is bound.

`ScriptBindings::getTypeAdapter(contract)` owns a contract snapshot and caches
the resolved type, member IDs, field indexes/offsets, accessor IDs, and callable
IDs. Obtain it through `Runtime::getScriptBindings()`; all VMs in one Runtime
share the cache, which does not retain any VM. Equivalent contracts reuse the
same adapter. Failed binding
does not publish an adapter. Existing generated configuration-class bindings use
the same metadata resolver and keep their stricter shape and enum contracts.
Adapters do not freeze declarations or automatically rebind later overloads.

`HubAdapter` resolves a `BindingHub` contract, and
`ScriptBindings::getHubAdapter(contract)` caches hub, variable, constant,
property/accessor, and function IDs independently of object/struct adapters.
`HubWrapper` exposes live hub state without an object receiver. Its functions
and computed properties take the caller's VM explicitly and use the existing
typed execution machinery. No interpreter or VM is retained. Multiple facades for the
same hub observe the same variable state.

`ObjectTypeWrapper` holds only an owning reference to an existing `NomadObject`.
It does not retain an adapter, binding cache, VM, interpreter, or allocated
receiver. Construction and each operation take the required adapter explicitly;
properties and methods also take an interpreter. It supports stored fields, script properties,
native callback properties, and methods through the existing interpreter APIs.
A native object must match its registered C++/Nomad pairing; objects without
script storage do not expose a runtime type tag for the wrapper to verify.
Callable adapters additionally validate the object's signature, runtime, and
message receiver contract. They accept typed empty values for storage and
forwarding; those values cannot be invoked.

`StructTypeWrapper` either borrows an `InterpreterStorage&` or owns a copy of an
`InterpreterValue`. Stored fields use cached offsets; properties and methods
invoke their actual Nomad callables. This dynamic-storage facade remains available
for handwritten host contracts; generated structs no longer derive from it.
The low-level facades offer field, property, and method operations with
contract slot indexes. These return or accept complete typed `InterpreterValue`
values, including structs and empty values. Receiverless methods use ordinary
function invocation. Host access remains trusted, including private setters
explicitly requested by a handwritten contract.

Generated ordinary classes use pointer-sized `ObjectTypeWrapper` handles and
still reference ordinary `ScriptObject` instances or registered native objects.
Copying a class handle retains the same object; it does not allocate another
object or receiver. Hubs use `HubWrapper`. Qualified names use underscores;
hub wrappers add a `Hub` suffix, so `api.nested` becomes `api_nestedHub`.
Class/struct constructors, including private constructors, expose
`create(machine, arguments...)`. Instance
methods, computed properties, wrapping existing values, and stored class-field
access also take the caller's VM. The generated API has no `Interpreter`
overloads or explicit `ScriptBindings` parameters. Calls still use the existing
typed interpreter machinery internally, without storing its temporary facade.
Receiverless methods are static C++ functions. Declaration validation uses
`bind(runtime)`, including in VM-less analysis.

Generated structs own an inline `std::array<RuntimeValue, N>` with no contextual
pointers or per-value storage allocation. Stored scalar/string/enum access does
not need a VM; other stored fields take the VM for runtime-local type validation.
Reference-free structs are standard-layout and trivially copyable. Structs with
owned strings, objects, or delegates retain/release those slots during ordinary
C++ copy, move, assignment, and destruction; nested struct values are copied
while their object/delegate fields remain shared references. Constructors still
run the actual Nomad initializers and constructor bodies. The public C++ default
constructor on reference-free values only clears slots; use `create` for Nomad
defaults. Reference-owning values must be constructed from Nomad or typed storage.

Computed struct getters and instance methods are non-const C++ calls because
Nomad code can mutate the receiver. Stored-field getters remain const. Executing
Nomad code still uses ordinary call-frame and argument/result storage; inline
values do not promise allocation-free invocation.

### Generated delegate wrappers

Each public named delegate or class message produces a copyable C++ wrapper derived from
`CallbackTypeWrapper`. For example, `delegate api.Measure value:int return int`
produces `api_Measure`. It retains the existing callable object; copying the wrapper
preserves closure identity and does not recapture surrounding values.

`CallbackTypeWrapper` uses `ObjectTypeWrapper` ownership and a runtime-cached
`TypeAdapter`, like ordinary object bindings. Generated `bind(runtime)` and
`getAdapter()` return `const TypeAdapter&`, not `HubAdapter`.
Handwritten callable contracts use `BindingType` with the invocation method in
method slot zero: the private `$invoke` method for a delegate, or `invoke` for
a message. Message method parameters start with the selected instance type.
`CallbackTypeWrapper(adapter, closureRef)` and `(adapter, interpreterValue)` take
that type adapter. Existing hub bindings remain independent.

Construct a wrapper from `(machine, closureRef)` or
`(machine, interpreterValue)`. The value must have a compatible delegate
signature and belong to the same runtime; a nonempty closure must reference a
compiled script function registered in that runtime. Incompatible values throw
`NomadException`. `(machine)` constructs an unbound value. Unbound delegates
can be stored, passed, and returned without becoming valid call targets.

Call `operation.invoke(machine, arguments...)` for typed arguments and a
typed result. Nomad source uses `MyDelegate.invoke arguments... operation`;
the C++ wrapper invokes the callable object on the supplied VM and
supports void results, strings with embedded nulls, enums, object references,
complete/empty structs, and other named delegates. The VM must belong
to the wrapper's runtime; unbound invocation fails explicitly. Callback
exceptions propagate without changing the saved captures.

For a class message such as `message Measure value:int return int` inside `Counter`,
the generated `Counter_Measure` wrapper instead takes a `Counter` wrapper before
the ordinary arguments: `operation.invoke(machine, counter, value)`. This matches
source `operation.invoke counter value`. The selected instance is not retained
as the callback's receiver between calls; ordinary captured values are retained.
Message callbacks and ready-to-call delegate closures are not interchangeable.

Low-level host calls to a delegate's `invoke` function also pass its declared
arguments first and the target delegate last. The generated C++ method signature
is unchanged. For recursive signatures where an argument has the same delegate
type as the target, type checking cannot detect a reversed target.

Delegate wrappers do not retain an interpreter or VM. Their runtime-owned
metadata must outlive the delegate wrapper. Object/struct results retain no
execution context, so the supplied VM only needs to live through the
call. `getClosure()`
returns an owning `ClosureRef` by value, so the returned reference remains valid
when the originating wrapper is replaced or destroyed. `getObject()` borrows
the object pointer and returns `nullptr` for an unbound or moved-from callable
wrapper; it does not retain the object.
`getValue()` returns an owned typed `InterpreterValue`.

Generated foreign helpers accept/return the corresponding typed delegate
wrappers, not callable IDs or arbitrary C++ lambdas. A foreign implementation
may copy a delegate argument for later invocation. Creating a Nomad delegate
from an arbitrary C++ callable is not supported by these wrappers.

The game module supplies generated integer `nomad::generated::game::Point` and
`nomad::generated::game::Rectangle` wrappers, and floating-point
`nomad::generated::game::PointF` and `nomad::generated::game::RectangleF` wrappers.
Use the `F` names for existing Entity/physics geometry; the base names now use
`NomadInteger` fields and constructor arguments. The former handwritten
`NomadPoint`/`NomadRectangle` headers and names are removed without aliases:

```cpp
#include <nomad/generated/game/Bindings.hpp>
#include <nomad/script/VirtualMachine.hpp>

// Compile the game module scripts and initialize the runtime before construction.
using PointF = nomad::generated::game::PointF;
using RectangleF = nomad::generated::game::RectangleF;
auto point = PointF::create(machine, 10.0f, 20.0f);
point.setX(12.0f);
point.invokeMove(machine, 3.0f, -2.0f);

auto rectangle = RectangleF::create(
    machine,
    0.0f,
    0.0f,
    100.0f,
    50.0f
);
auto corner = rectangle.getTopLeft(machine);
corner.invokeMove(machine, 10.0f, 5.0f); // Changes the PointF, not the RectangleF.
```

These wrappers expose named field getters/setters, `invokeMove`, and the rectangle's
read-only properties. `getTopLeft()` and `getSize()` return independent owned
point snapshots of the corresponding coordinate type. Nomad constructors and
computed accessors run the supplied Nomad code rather than reproducing it in C++. Construction from
`PointF(machine, interpreterValue)` or `PointF(machine, storageSpan)` copies the
complete value and validates its layout; neither form borrows storage or runs a
constructor. `toValue(machine)` creates an owned typed `InterpreterValue` for
marshalling without colliding with a field accessor named `getValue()`.

Use ordinary C++ copying for independent struct values. Moving an inline value
does not preserve its slot address; regenerate pointers/spans from the new
owner. Reference-free moves can leave the source unchanged. Reference-owning
moves clear the source's slots; string-field access on an unbound/moved-from
value raises `NomadException`. `getStorage()` borrows read-only slots;
`getReference()` exposes mutable or const contiguous slots for existing VM
storage APIs. These views expire when their owning value is destroyed and must
not be retained across moves. Raw mutation must honor each slot's type and
reference ownership. Use existing interpreter storage/receiver APIs when
borrowing a live Nomad struct rather than copying it.

Generated class references are non-null wrappers, not optional values.
A null or incompatible class reference raises `NomadException` when wrapped;
game objects and native resources keep their existing removal/validity checks
when used. Class-valued fields, parameters, and results retain
normal reference semantics; struct-valued results are owned snapshots and need
explicit assignment to write back. Strings preserve their full length,
including embedded nulls.

Generated ordinary class handles and inline structs do not retain
`ScriptBindings`, adapters, a VM, or an interpreter. Runtime-owned metadata must
still outlive referenced ScriptObjects, closures, and native resources. A
scalar/string-only value can outlive the runtime; its field access and cleanup
need no metadata. Legacy generated configuration-class handles and hub/delegate
facades borrow cached metadata owned by the Runtime, not a separately owned
cache. No generated wrapper retains an interpreter or VM. Wrappers do not
make VM access thread-safe or extend runtime lifetime. C++-only declaration analysis and
game-object adoption remain separate work.

### C++ logging

Include `<nomad/log/Logger.hpp>` to use a standalone `Logger` or the engine's
`nomad::log::getLogger()`. A new logger owns a default console sink, uses the
global minimum level `Info`, and buffers ordinary messages until `flush()`.
Error, critical, and fatal messages flush immediately; fatal then throws.

The logger owns all its sinks. `createConsoleSink(ConsoleSinkConfiguration)`,
`createFileSink(FileSinkConfiguration)`, and
`createMemorySink(MemorySinkConfiguration)` return a strong `LogSinkId`.
All configuration structs inherit `active` and `level` from
`SinkConfiguration`. Sinks default to active with a minimum level of `Info`;
the global logger level still filters messages first.
To deliver debug messages, lower both the global level and the receiving sink's
level to `Debug`.

The `log` module also exposes typed script logging configuration,
including ordinary `ScriptObject` settings and distinct `log.ConsoleSink` and
`log.FileSink` objects. See
[Programmatic configuration](nomad-log.md#programmatic-configuration).
Script factories use the module context's logger and copy the supplied settings;
discarding the configuration or script handle does not remove a sink.

`<nomad/log/LogSinkObject.hpp>` provides the C++ `LogSinkObject` wrapper.
Construct it with the owning `Logger&` and a registered `LogSinkId`.
`getLogger()` returns the owning logger. `getSinkId()` retains the ID even after removal;
`getSink()` resolves it on each
call and throws for an unknown or removed sink. Construction also rejects
unknown or removed IDs. The wrapper does not own or cache the concrete sink;
destroying it does not remove or deactivate that sink.
The logger must outlive the wrapper. Coordinate lookup and use with concurrent
sink removal, just as for `Logger::getSink()`.

`log` registers the wrapper under the independent closed class types
`log.ConsoleSink` and `log.FileSink`. Both expose read/write `level` and `active`
properties; only `log.FileSink` exposes file settings. Native property access resolves the sink
ID on every read and write; removed sinks throw rather than accessing stale
storage. There is no script constructor; each script sink factory returns
its corresponding class type. `log.removeSink` has an overload for each type.
Sink functions reject objects belonging to a different logger.
Hosts must supply non-null objects matching the declared script type when
invoking native callbacks directly.
Type registration is internal to the logging module; C++ hosts obtain the
registered descriptor from the module's runtime.

The base configuration, level, and sink ID are declared in
`<nomad/log/LogSink.hpp>`. Each concrete configuration is declared in its sink's
header: `<nomad/log/ConsoleSink.hpp>`, `<nomad/log/FileSink.hpp>`, or
`<nomad/log/MemorySink.hpp>`. `<nomad/log/Logger.hpp>` includes these headers and
declares `LogDeliveryMode`.

```cpp
nomad::Logger logger;
nomad::ConsoleSinkConfiguration console;
console.active = false;
console.level = nomad::LogLevel::Warning;
const auto consoleId = logger.createConsoleSink(console);

logger.replaceSinks({consoleId});
logger.setDeliveryMode(nomad::LogDeliveryMode::Synchronous);
logger.warning("Configuration applied");
```

An inactive sink remains owned and addressable but receives no delivery
callbacks. Use inactive factories to prepare a replacement:
`replaceSinks(ids)` validates the IDs, flushes pending entries to the currently
active sinks, retains and activates the specified sinks, and destroys every
other sink. Requested IDs remain unchanged. Failed validation or delivery does
not commit the replacement.

`getSink(id)` returns a borrowed `LogSink*`, or null for an unknown or removed
ID. The const logger overload returns `const LogSink*`. Include the concrete
sink header when casting to `ConsoleSink`, `FileSink`, or `MemorySink`. The base exposes
`getActive`/`setActive` and `getLogLevel`/`setLogLevel` for later adjustment.
The pointer remains valid until that sink is removed, discarded by replacement,
or destroyed with its logger.
The global level is checked when submitting a message; sink activation and
levels are checked when delivering it.

- `removeSink(id)` flushes before destroying the specified sink; an unknown ID
  throws.
- `clearAllSinks()` flushes before destroying all sinks, without installing a
  replacement console sink. It also destroys inactive staged sinks.
- `clear()` discards pending entries without changing sinks.
- Removed IDs are never reassigned by that logger. IDs belong to the logger
  that created them; `isValid()` checks the numeric range, not registry membership.
- `setDeliveryMode(Synchronous)` flushes the buffered backlog before changing
  mode. Subsequent accepted messages are delivered before the call returns.
  `Buffered` preserves the usual host-controlled flushing behavior.

The `nomad::log` namespace offers the same factory, lookup, removal, replacement,
level, delivery-mode, and flushing operations for the engine logger.
The former borrowed-pointer `Logger(LogSink*)`, `addSink(LogSink*)`, and
pointer-based removal APIs are no longer supported.

For custom sinks, derive from `LogSink`, pass a `SinkConfiguration` to its
constructor, and transfer ownership with `createSink(std::unique_ptr<LogSink>)`.
Do not delete a pointer obtained from `getSink`. A module providing custom sink
code must remove its sinks before its native library unloads. Core console,
file, and memory sink code does not depend on the game or log module remaining loaded.

Submission, delivery, factories, replacement, and removal are serialized.
Borrowed pointers and concrete sink data still require coordination with any
thread that may remove a sink or deliver entries. In particular, do not inspect
or clear a memory sink's entries while another thread writes to it.
Sink callbacks may change activation/levels, but must not recursively log,
flush, remove, or replace sinks through the same logger; those operations throw
instead of recursing or destroying a sink while its callback is running.

Sink exceptions propagate to the caller. A failed delivery batch is consumed,
not replayed: earlier sinks or entries may already have received it. Explicitly
handle `flush()` or configuration errors if delivery is required for shutdown.
Delivery stops at the first exception; custom sinks must use RAII for cleanup
rather than relying on `end()` being called after a failed callback.
The logger destructor reports standard exception failures to standard error and
releases owned sinks without allowing those exceptions to escape.

#### File sinks

Include `<nomad/log/FileSink.hpp>` to inspect a file sink or adjust its rotation
settings. C++ callers supply an explicit `directory`; relative directories are
resolved when the sink is created. The selected `log` module supplies
project-relative defaults through its
[project logging settings](nomad-log.md#project-logging-schema).

```cpp
nomad::FileSinkConfiguration file;
file.directory = projectDirectory / "logs";
file.name = "application";
file.active = false;
const auto fileId = logger.createFileSink(file);
logger.replaceSinks({fileId});
logger.info("File logging configured");
logger.flush();
```

`name` is a base filename, not a path or extension. It defaults to `application`,
producing `application.log`. Archives are `application.1.log`,
`application.2.log`, etc.; `.1` is newest.

| Setting | Default | Behavior |
| --- | --- | --- |
| `rotationMode` | `FileRotationMode::Size` | Select `None` or `Size` for ongoing rotation. |
| `rotateAtStartup` | `true` | Rotate a nonempty existing log once when the sink starts, independently of `rotationMode`. |
| `maxSizeBytes` | 10 MiB (10,485,760 bytes) | Positive byte limit, used by `Size`. |
| `maxFiles` | 10 | Number of archives, excluding the active file. Zero discards old active contents when rotating. |

`maxSizeBytes`, `maxFiles`, their getters, and `setRotationLimits` use signed
`NomadInteger` values. The sink rejects nonpositive byte limits, negative archive
counts, and limits exceeding the platform's native size capacity. Invalid
settings are rejected before creating files, even for inactive sinks.
Invalid limit updates leave both previous settings unchanged.

- `None` disables ongoing rotation, allowing unlimited growth after startup.
  To append across runs without rotating or pruning archives, also set
  `rotateAtStartup = false`.
- Startup rotation does not repeat when disabled/re-enabled, but creating a new
  sink starts a new lifetime. Empty files are not archived.
- `Size` rotates before a complete new record would
  exceed the byte limit. A record includes its final newline. One oversized
  record is allowed in an empty file; the next record rotates it.
  With startup rotation disabled, existing content is appended and counted
  toward the limit.
- Output preserves message bytes and uses a single LF newline on every platform.
  The full formatted log entry, including timestamp and source location, counts
  toward the limit.
- Rotation prunes matching numbered archives outside retention. Other files are
  left alone. Lowering retention takes effect at the next rotation.

An active factory creates directories and opens the file immediately, including
startup rotation unless disabled. An inactive factory validates options without
filesystem writes. Such a sink starts on its first active delivery callback
(including an empty logger flush), or an explicit `begin()` call.

`getPath()` returns the resolved active file path. `getRotationMode()`, `getRotateAtStartup()`,
`getMaxSizeBytes()`, and `getMaxFiles()` inspect rotation settings;
`setRotationMode()`, `setRotateAtStartup()`, and
`setRotationLimits(bytes, archives)` adjust them.
`LogLevel`, `LogDeliveryMode`, and `FileRotationMode` have `NomadInteger`
underlying types. Logger and sink APIs reject unsupported enum values without
narrowing them first. C++ consumers must be rebuilt after this representation change.
The startup flag can be changed before a staged sink starts; changing it after
startup does not trigger or undo rotation. Other changes affect subsequent writes.
Coordinate
these operations with delivery; unlike base activation/level changes, they are
not independently synchronized. To change the directory or base name, create
a replacement sink.

Use only one sink/process per output path; external writers and external
rotation are not supported. Open, write, flush, close, rename, and retention
failures propagate to the caller. Rotation is not a filesystem transaction:
an error can leave archives partially shifted. Do not retry an entire failed
delivery batch, because some records may already have been written.

### Creation inputs and metadata

API structures use these naming conventions:

- `*Definition` contains inputs for creating or registering an item. It has no
  newly assigned ID, but may reference existing items through IDs. An owning
  type is not repeated when the operation supplies it separately.
- `*Info` describes an already registered item. An assigned primary ID comes
  first when the item has one. Metadata is borrowed through const access or
  returned as a detached snapshot; modifying a snapshot does not change the
  registered item.
- `*Declaration` is reserved for source-language declarations in the compiler.

Include `<nomad/script/Runtime.hpp>` for `ParameterDefinition`,
`NativeMethodDefinition`, `NativeConstructorDefinition`,
`NativePropertyDefinition`, `NativeIndexerDefinition`, and
`NativeInterableDefinition`. These aggregate inputs own their names,
documentation, parameter lists, and callback objects. Referenced type IDs are
runtime-local; captured callback state follows the host's C++ capture lifetime.

`ParameterDefinition` begins with its referenced `TypeId`:

```cpp
const ParameterDefinition distance{
    runtime.getTypeId("float"),
    "distance",
    "Distance to move."
};
```

These input structures do not register anything when constructed.
Use the explicit Runtime registration APIs, including `registerNativeClassIndexer` and
`registerNativeClassIterable`. The latter registers a native factory method
and its iterable association. Include `<nomad/script/NativeMember.hpp>` for
the native member creation definitions.
Register native class accessors through
`runtime.registerNativeClassProperty(ownerId, definition)`.
Their metadata structures are now named `NativePropertyInfo`,
`NativeIndexerInfo`, and `IterableInfo`. Corresponding lookup operations are
`Runtime::getNativePropertyInfo`, `Runtime::getNativeIndexerInfo`, and
`TypeManager::getIterableInfo`;
`NativeProperty::getInfo()` returns a property snapshot.

The low-level `catalogNativeProperty(id)` and `catalogNativeMethod(id)` calls
publish an already-owned descriptor for native-member lookup. Failed publication
leaves native-member enumeration and name lookup unchanged. It does not undo
earlier type/property/callable registration: after an allocation failure, retry
cataloging the same descriptor ID rather than registering another descriptor.
Cataloging an already published ID is rejected without adding another entry.

Fallible metadata snapshot lookups return `std::optional<Info>`. An empty
optional means the item is absent, invalid, or of the wrong kind. No output
parameter is retained or reused from an earlier lookup. A getter on an
already-valid descriptor, such as `NativeProperty::getInfo()`, returns its
snapshot directly.

`Runtime::getNativeIndexerInfo(id)` instead returns borrowed const metadata,
or `nullptr` for an invalid or unregistered ID. It does not copy callbacks.

### Native property execution

`Runtime::getNativeProperty(id)` borrows the registered `NativeProperty`
descriptor, or returns `nullptr` for an invalid or non-native property.
Descriptors remain stable when the catalog grows and must outlive their use.
Include `<nomad/script/NativeProperty.hpp>` for the descriptor API.

`getGetterMethodId()` and `getSetterMethodId()` identify method-backed accessors;
an absent method has an invalid ID. `hasGetterCallback()` and
`hasSetterCallback()` report raw callback availability without invoking it or
requiring value-type completion.

`NativeProperty::getValue(machine, result)` and `setValue(machine, value)`
invoke the stored raw callback. The corresponding callback must exist; callers
handle receiver binding and value ownership. Incomplete value types throw
before callback invocation. Getter outputs follow the owned-result contract;
setter inputs remain borrowed.

For checked lookup, accessor validation, and receiver binding, use
`VirtualMachine::getNativeProperty` and `setNativeProperty`. They reject invalid
IDs, missing callbacks, and method-backed access before binding the receiver,
and restore the previous borrowed receiver on return or exception.
Method-backed properties use typed interpreter access instead.

VM access and object-receiver interpretation invoke the same registered callback
without copying its state or metadata. Mutable value-captured state persists
across calls and throws and is shared by all receivers and VMs using that
registration. It is not per-object or per-VM state, and getter/setter state is
not automatically shared. Reentrant calls use the same instance; the host
remains responsible for captured lifetimes and state synchronization.

Explicit resolved `getInfo()` snapshots still copy callbacks and text.
Invoking such a snapshot does not advance value-captured state in the registered
callback; referenced objects and pointer/reference captures remain shared.
Snapshots obtained before type completion retain guarded descriptor-backed
callbacks and can be invoked after successful completion; the descriptor must
outlive those callbacks.

### Type lookup

Include `<nomad/script/Type.hpp>` for the base `Type`, storage categories, and
lifecycle and bytecode-emission APIs. Concrete built-in descriptors such as `IntegerType`,
`StringType` and the hidden source-location types are declared in
`<nomad/script/BaseTypes.hpp>`. Include `<nomad/script/EnumType.hpp>` for
`EnumType` and `EnumValueDefinition`. The category bases have dedicated headers:
`<nomad/script/ValueType.hpp>`, `<nomad/script/CompositeType.hpp>`, and
`<nomad/script/ClassType.hpp>`. Include the descriptor's header when deriving
from it or accessing its category-specific APIs.

Use `Type::isClass()`, `isStruct()`, and `isComposite()` to query type categories.
Classes and structs are composite types; an empty struct is still a struct and
not `void`. Use `asClassType()`, `asStructType()`, or `asCompositeType()` when you
need the corresponding descriptor instead of a boolean result.

`CompositeType::getVariable(name)`, `getProperty(name)`, and `getMethod(name)` return borrowed
descriptors or `nullptr` when absent. Method lookup includes native and script
declarations owned by the composite, even when not indexed for native-member
lookup. It returns the first declaration for an overloaded name without
selecting an overload. Returned pointers remain stable as members are added.

`Type::getDocumentation()` and `Property::getDoc()` return Markdown descriptions.
Adjacent source `##` blocks populate these fields for ordinary and foreign
classes, structs, and properties. They become available when the declarations
are compiled and appear in API documentation and editor hover.
An explicit source block replaces native type documentation; absent comments
leave existing metadata unchanged.

`Type::setDocumentation(text)` and `Property::setDocumentation(text)` replace
the description on a mutable descriptor without changing its identity, layout,
accessor visibility, or execution. TypeManager's mutable composite/property
accessors provide access to registered descriptors.

`Runtime::getTypeManager()` returns the runtime-owned `TypeManager` by reference;
the const runtime overload returns a const reference. Include
`<nomad/script/TypeManager.hpp>` to use its APIs. The manager and its descriptors
remain valid for the lifetime of the runtime; returned descriptor pointers are
borrowed, remain stable as types are registered, and must not be deleted.

`TypeManager::getTypeId(name)` returns a `TypeId`, or `TypeId::INVALID`
when the type is not registered. Pass it to `getType(id)` to retrieve an optional
`const Type*`; invalid or unregistered IDs return an empty optional. Type IDs
belong to the runtime that issued them and remain stable as more types are
registered. They do not implicitly convert to integers or other ID categories.
Event parameter definitions use `TypeId` for their `typeId` field.

`getTypeByName(name)` returns a borrowed descriptor or `nullptr`.
All Runtime convenience type getters, including `getStringType()`, return
borrowed `const Type*` views. Use the type-category queries above when accessing
class-specific metadata.

The getters for void, scalar, and hidden source-location types are available
immediately after construction. They preserve descriptor
identity through later registrations and remain valid until the owning runtime
is destroyed.

`getFunctionType()` instead returns the first descriptor named `callback`, or
`nullptr` if none is registered yet. It does not select a callback signature.
Use `TypeManager::getCallbackType(parameters, returnType)` for signature lookup.

`getTypes(types)` appends registered descriptors to the supplied vector without
clearing its existing entries. `getTypeCount()` counts all reserved IDs,
including IDs that do not yet have a descriptor. `ownsType(type)` checks both
runtime ownership and catalog identity.

`TypeManager::getParameterShape(type)` classifies catalog source/event types,
callback types, and ordinary value parameters. A null type has ordinary value
shape. The query does not register types or validate names.
`Runtime::getParameterShape` exposes the same classification. Constructor
inference permits omitted arguments for source parameters (`filename`,
`$function`, and `linenumber`).

The existing Runtime lookup methods remain available with the same behavior.
Finalize layouts through `runtime.getTypeManager().finalizeCompositeFieldLayout(id)`.
Declare stored fields with
`TypeManager::registerScriptClassVariable` or `registerScriptStructVariable`.
Register native class accessors with `Runtime::registerNativeClassProperty`.
Register class methods and constructors with the explicit
native/script class APIs on Runtime. The runtime also exposes
`registerNativeStructMethod` and `registerScriptStructMethod`.
Native property accessors remain class-only and are registered through Runtime.
Register struct constructors with
`Runtime::registerNativeStructConstructor(ownerId, definition)` or
`registerScriptStructConstructor(ownerId, parameters, path, source)`.
Struct constructors construct their declaring type; unlike class native
factories, they cannot specify a different constructed type. Invalid owners,
invalid parameters, empty native callbacks, and duplicate signatures are
rejected without publishing a callable. Native/script duplicates share the
same owner constructor catalog.

The former TypeManager execution-member registration entry points have no
forwarding aliases. Register methods, constructors, native properties, indexers,
and iterable factories directly on Runtime. Type declarations, stored-field
declarations, layout finalization, and variable/property catalogs remain on TypeManager.
Member-variable and property IDs come from separate catalogs; both categories
are available through TypeManager and Runtime lookups.

Struct constructor callables return `void`; `Constructor::getConstructedType()`
identifies the struct value produced by construction. Their call layout includes
one borrowed destination receiver pointer after the explicit argument slots for
a nonempty struct, and no receiver pointer for an empty struct. There is no
separate return pointer. Finalize the composite layout before querying this ABI.
Class factories still return their declared constructed class type.

Registered native and script struct constructors support `new` expressions into
local destinations, including staged assignments, argument copies, returns,
and class field initializers. Compiled source can declare closed structs with
field initializers, constructor-inferred fields, overloaded `init` bodies, and
methods. Structs may be nested inline in structs and classes. Copies, ordinary
parameters, and returns have independent struct storage; contained class fields
retain reference semantics. Methods mutate their stored receiver. Empty structs
occupy no slots but still run constructor and method side effects. The interpreter
supports owned struct values, construction, and free-function arguments/results;
it can also read and assign stored struct variables through named, frame-backed,
nested, class-owned, and temporary roots. Interpreted method calls borrow named, frame-backed,
nested, object-owned, and temporary struct receivers. Host snapshot-based
struct-method calls return explicit updated receiver/result values.

Use `Runtime::registerClass`, `registerStruct`, `createEnum`, and
`registerOpaqueIdType` when declaring public APIs. They coordinate type
registration and namespace publication. TypeManager owns the type and event
catalogs, allocates type/member-variable/property/event IDs, and provides
catalog-only creation APIs. Callable IDs belong to Runtime.
`TypeManager::getVariable(id)` and `Runtime::getVariable(id)` expose the same
stored-variable descriptor; their `getProperty(id)` counterparts expose accessor
properties. Invalid or unregistered IDs return `nullptr`.
For custom member descriptors, construct them with the ID from
`Runtime::getNextCallableId()` (methods and constructors),
`TypeManager::getNextMemberVariableId()` (stored variables), or
`TypeManager::getNextPropertyId()` (accessor properties), then pass them to
`Runtime::registerMethod(owner, method)`, `registerConstructor(owner, constructor)`,
`TypeManager::registerVariable(owner, variable)`, or
`TypeManager::registerProperty(owner, property)`. IDs are fixed at construction
and cannot be changed. These calls transfer descriptor ownership to the declaring
type and return an invalid ID on rejection without publishing a catalog entry.

TypeManager treats type and family names as opaque strings, including empty or
internal-purpose names. Its creation APIs do not publish namespace members,
enum constants, or enum operators. Catalog-only declarations are not adopted
when hubs are registered later.

`TypeManager::reserveTypeId()` reserves an unused catalog slot, or returns
`TypeId::INVALID` when the ID space is exhausted. An unused ID is absent from
lookup and enumeration. `TypeManager::registerType(descriptor)` transfers
descriptor ownership into that slot and returns its ID. Null descriptors,
foreign ownership, invalid/used IDs, and duplicate nominal type names return
`TypeId::INVALID` without logging. Callback and event descriptors retain their
non-nominal identity rules and may share display names. The former `catalogType`
entry point is removed; use `registerType` and check its returned ID.

`Runtime::registerType(descriptor)` performs the same catalog registration plus
namespace publication, returning an invalid ID on rejection. It accepts a
fully constructed descriptor with a reserved ID; it does not run constructors
or initializers. Callback and event metadata are not published as nominal
hub types; events use their separately registered declarations.

`Runtime::canRegisterTypeName(name)` checks hub-name/member collisions without
checking source syntax or catalog duplication, and does not log.
`publishTypeNamespace(type)` is the low-level explicit publication operation:
the descriptor must already be registered in the receiving runtime's catalog.
Invalid identity, duplicate publication, and namespace conflicts throw
`NomadException`. It borrows the descriptor rather than taking ownership.
Ordinary hosts should use Runtime's creation/registration APIs instead.

`TypeManager::finalizeCompositeFieldLayout(id)` finalizes class or struct
stored-field layouts, including nested inline structs. Invalid IDs and
non-composite types throw `NomadException`. Mutable category accessors return
only catalog-owned descriptors, or `nullptr` when the requested owner does
not match; stored-field additions remain subject to layout freezing.

`Type::getSize()` returns the number of `RuntimeValue` slots occupied by a value,
not its size in bytes. `void` occupies zero slots; current value types and class
references occupy one slot. A class reference occupies one slot regardless of
the number of fields in its instance. Types deriving directly from `Type` must
implement this pure virtual method; `ValueType` and `ClassType` provide the
one-slot implementation. Querying the size of an unresolved compiler-deferred
type throws `NomadException`, as does querying its storage category.

Strong IDs are invalid when default-constructed. Use `isValid()` and
`isInvalid()` to check their numeric validity; these checks do not verify that
the ID belongs to a particular runtime or is registered. `IdHash` supports
strong IDs as keys in standard unordered containers.
Streaming an ID prints its type and numeric value, for example `CallableId{42}`
or `CallableId{-1}`.

#### Type-owned bytecode emission

`OpCodeEmitter` and `ExpressionTarget` are declared in
`<nomad/script/OpCode.hpp>`. `ExpressionTarget` selects the result register,
intermediate register, or stack. `Compiler` implements `OpCodeEmitter` directly.
Custom emitters implement `addOpCode(InstructionFn)`, `addId(NomadId)`, and
`addIndex(NomadIndex)`; each returns the position of the appended instruction word.
`addLoadTarget` selects one of three supplied instruction functions, writes it
and its ID operand, and returns the operand position. Invalid targets raise
`NomadBug`.

Type descriptors provide virtual `emitInit*`, `emitFree*`, `emitLoad*`,
`emitStore*`, and register copy/move/push/pop operations. These accept an
`OpCodeEmitter`, not a compiler, and write directly to its output without an
intermediate instruction collection. Operand IDs and offsets retain their
existing VM meanings.

Default value operations use bitwise register traffic and emit no initialization
or cleanup. Class types emit reference-aware loads, copies, transfers, and
cleanup; string types specialize initialization for empty strings. Runtime
`initValue`, `copyValue`, and `freeValue` remain separate from bytecode emission.
`needsFree()` is a virtual ownership query, independent of opcode selection:
false by default and true for class references.

The former `TargetOpCodes`, `TypeOpCodes`, and `getTypeOpCodes()` APIs have been
removed. Custom descriptors must override emission operations instead of setting
opcode-table fields. Types deriving directly from `Type` also implement
`emitFreeParameter`; `ValueType` and `ClassType` supply their category's behavior.


### Class registration

`Runtime::registerClass(name, mode, documentation = {})` declares a public class
type and returns its `TypeId`. `TypeManager::registerClass` creates only a
catalog entry, without interpreting the name or publishing it to a hub.
The mode is required for both:
`ClassMode::Opened` permits external script member declarations, while
`ClassMode::Closed` prevents them. Neither mode makes existing properties
immutable or prevents the type's own declarations. Native and script objects
use the same `ClassType` descriptor; `isOpen()` reports its mode.

The runtime owns the descriptor and its name and documentation. Use
`getType(id)` to retrieve a borrowed descriptor. Public class registration
rejects empty names, invalid modes, already-registered type names, and conflicting
hub declarations with
`TypeId::INVALID` without logging. The compiler, interpreter, or host caller
decides how to report a rejected registration. Duplicate creation is rejected even when the mode
and documentation are identical, without replacing the existing type.

Every type descriptor receives a non-null owning `Runtime*` and a `TypeId`
as its first two constructor arguments. `Type::getRuntime()` returns that runtime,
which must outlive the descriptor. `Type::getId()` returns the immutable,
runtime-local ID. Use it when passing an existing descriptor to an ID-based API;
name lookup does not distinguish callback signatures.

`Runtime::registerClass<Descriptor>(name, mode, arguments...)` creates specialized
`ClassType` subclasses. It calls
`Descriptor(Runtime*, TypeId, name, mode, arguments...)`, forwarding additional arguments.
Invalid registration requests are rejected before calling the descriptor constructor.
The constructor initializes the descriptor without registering it; the runtime
registers the completed descriptor and returns its `TypeId`. The descriptor's
runtime, ID, name, and mode must match the registration request.

Names are checked again after descriptor construction. A type or hub conflict
introduced by that constructor returns `TypeId::INVALID` without logging. The rejected
descriptor is destroyed; declarations made by its constructor are not rolled back.
Descriptor identity or mode mismatches also return `TypeId::INVALID`.
Construction and allocation exceptions propagate unchanged rather than being
converted into invalid IDs.

The ID is reserved before construction and is not resolvable through `getType()`
until the descriptor is registered. Constructors may create other types without
changing the reserved ID. Rejected descriptors and failed construction leave
their reserved IDs unused; IDs are never
reassigned, and `getTypes()` lists only registered descriptors. Construct
standalone, unregistered descriptors with `TypeId::INVALID`. Registration is
managed by the runtime-owned manager's creation APIs. Runtime's class creation
APIs additionally coordinate namespace publication. The TypeManager variants
accept opaque names and check only mode, nominal uniqueness, and matching
descriptor/catalog identity.

Type creation does not register constructors or finalize a script field layout.

### Enum creation

`Runtime::createEnum(name, values, documentation = {})` declares an enum and
returns its `TypeId`. Each `EnumValueDefinition` supplies a member name, an
explicit integer value, and an optional `doc` string. The runtime owns the
resulting type and copies or moves the supplied names, values, and documentation.
Enum-member descriptions are also available through their registered constant
IDs. Source `##` blocks above enum types and individual values populate the same
metadata used by the API reference and editor hover/completion.

Enum constants and equality operators are registered with their existing IDs
and calling conventions. `TypeManager::createEnum` creates only the descriptor;
it validates enum value definitions but does not publish constants or operators.
`Runtime::registerEnumOperators(type)` registers enum equality/inequality for
an already registered same-runtime enum. Invalid ownership throws
`NomadException`; duplicate operators are rejected. Ordinary hosts should use
Runtime enum creation rather than register operators separately.

`Runtime::registerOpaqueIdType(name, documentation)` declares an opaque-ID type
and returns a borrowed descriptor. Its TypeManager counterpart creates only a
catalog entry with an opaque name.
`TypeManager::getCallbackType(parameterTypes, returnType)` interns callback descriptors by
compatible parameter and return types. Matching signatures reuse a
descriptor; different signatures have distinct IDs even when their type names
match. `TypeManager::getPredicateType()` returns the parameterless callback whose
result is this catalog's boolean type. It reuses the same descriptor as
`getCallbackType({}, booleanType)`. If the catalog has no boolean entry, it throws
`NomadException` without logging or creating a callback; it does not borrow a
return type from another catalog.

`Runtime::getCallbackType(parameterTypes, returnType)` also prepares the callback
type's ordinary runtime methods. Use it when exposing callback-valued signatures
from C++; TypeManager remains the catalog-only interface. The returned
`FunctionType` uses object-reference storage and has a typed native `invoke`
method discoverable through the normal class member APIs.

`Runtime::getCallbackConstructor(type)` returns the trusted native construction
adapter for a resolved callback type owned by that Runtime, preparing its
methods if necessary. Invalid or unresolved types throw `NomadException`.
The constructor is private to Nomad code. Hosts normally create closure values
with `VirtualMachine::createClosure` instead.

Creation also registers typed constants named `EnumName.MemberName` and
same-enum equality and inequality operators. Existing script enum syntax is
unchanged. Use `getType(id)` to retrieve the descriptor and `asEnum()` for enum
member lookups; `getDocumentation()` returns the supplied type documentation.

Invalid definitions are logged and return `TypeId::INVALID`: empty names or
value lists, unnamed members, duplicate member names or integer values,
already-registered type names, and conflicts with existing constants or hub
declarations. Duplicate type creation is rejected even when the definition is
identical. Rejected definitions do not replace existing registrations.

### Instruction IDs

`registerInstruction` returns a runtime-local `OpCodeId`.
`getInstructionId(name)` and `getInstructionId(callback)` return
`OpCodeId::INVALID` when no instruction matches. `getInstructionFn(id)` returns
the registered callback, or `nullptr` for an invalid or unregistered ID without
logging. The caller decides how to report a failed lookup.

`getInstructionName`, `getInstructionOperands`, and `getInstructionStackEffect`
return the registered metadata, or throw `NomadException` for an invalid or
unregistered instruction ID without logging. Registered empty names and operand
lists remain valid results.

### Constant IDs

Include `<nomad/script/Runtime.hpp>` for `ConstantId`.
`Runtime::registerConstant(name, value, type, documentation = {})` returns a `ConstantId`, or
`ConstantId::INVALID` when registration fails. Duplicate names are logged and
rejected without replacing the original value. `getConstantId(name)` returns
`ConstantId::INVALID` when absent. Constant IDs belong to the runtime that issued
them and remain stable as more constants are registered.

Direct and hub constant registration require a non-void, non-internal type
registered with the same runtime. Struct types are rejected, including empty,
one-slot, multi-slot, and unfinalized structs. Invalid types are logged and
return `ConstantId::INVALID` without publishing a constant or hub member or
retaining the supplied value. Strings and class references remain supported.

`getConstantDocumentation(id)` returns the constant's Markdown description, or
an empty string when undocumented. Source `##` blocks above global and hub
constants populate it; native hosts can supply the optional registration
argument. Enum-valued constants can have their own descriptions independently
of enum type and member documentation.

`getConstantName`, `getConstantDocumentation`, and `getConstantValue` throw
`NomadException` for invalid or unregistered IDs; a failed value read leaves its output unchanged.
`getConstantType` returns `nullptr` for an invalid or unregistered ID.
None of these lookups log. Successful value reads are borrowed and do not retain
the value; the runtime retains ownership. Do not free a borrowed result; copy it
through its type when an owned value is needed.

`getUncheckedConstantValue` and `getUncheckedConstantType` require a registered,
compiler-resolved ID and do not validate it. The value getter has the same
borrowed-output contract. Compiled constant loads copy into owned destinations;
the unchecked accessors themselves do not add references.

`getFirstConstantId` and `getNextConstantId` enumerate registered constants in
registration order, ending at `ConstantId::INVALID`. Hub constant members also
contain a `ConstantId`. Constant IDs do not implicitly convert to integers or
other ID categories.

### Delegate IDs

Include `<nomad/script/Delegate.hpp>` for `DelegateId` and `DelegateDefinition`.
`Runtime::registerDelegate(name, parameters, returnType, receiverType)` returns a `DelegateId`,
or `DelegateId::INVALID` when registration fails. Duplicate names are logged and
rejected without replacing the original definition. `getDelegateId(name)` returns
`DelegateId::INVALID` when absent; `getDelegateDefinition(id)` borrows a
`const DelegateDefinition*`, or returns `nullptr` for an invalid or unregistered ID
without logging.

The source spelling is `delegate` at root/hub scope, or `message` inside a class
when the signature requires an invocation-supplied receiver.
Omitting `returnType` declares a void signature. `DelegateDefinition::callbackType`
borrows the named `FunctionType` signature; `getReturnType()` exposes its result.
`Runtime::getTypeByName(name)` resolves that callback signature for parameter
annotations. Signature compatibility compares parameter types/order and return
type, plus any required receiver type. The declaration retains its own
DelegateId even when two signatures are compatible.

`TypeManager::createDelegate(name, parameters, returnType, receiverType)` creates a catalog-only
delegate declaration, named callback signature, and DelegateType without publishing hub
members. Names are opaque strings;
duplicate names return `DelegateId::INVALID` without logging. Use
`Runtime::registerDelegate` for public declarations: catalog-only delegates are not
adopted when hubs are registered later, and public registration still rejects
names already present in the catalog.

Runtime and TypeManager delegate lookup/enumeration APIs read the same catalog
and return the same IDs and definition pointers, including catalog-only
declarations. TypeManager owns the definitions and allocates their DelegateIds.
DelegateType borrows its declaration metadata from the catalog.

Source compilation predeclares callable names with `Runtime::declareDelegate(name, receiverType)`
before completing their signatures through `resolveDelegateSignature`. TypeManager
provides corresponding catalog-only operations. `FunctionType::isSignatureResolved`
distinguishes an incomplete declaration; do not invoke callbacks or retain
parameter-slot addresses before resolution completes. `FunctionType::resolveSignature`
completes a signature once; a repeated or null-result-type resolution throws.

`receiverType` is optional and defaults to `nullptr` for delegate closures.
For a class message, supply the owning Runtime's ordinary `ClassType`.
`FunctionType::getReceiverType()` exposes that required receiver type; the
ordinary parameter count excludes it. `resolveDelegateSignature` and
`FunctionType::resolveSignature` accept the same optional receiver argument.

`FunctionType::getInvocationParameterCount()` and
`getInvocationParameterType(index)` describe the complete call arguments,
including the leading receiver for messages. Delegate closures retain their
namespace `invoke` API with the target value last. Messages provide a value
`invoke` method whose first argument is the selected instance, followed by
ordinary arguments. Generated wrappers use the same contract with an explicit
caller VM.

Nonempty message callbacks must have the matching invocation receiver and
complete parameter/result signature; they do not capture `this` from
registration. Host adapters reject ordinary closures masquerading as message
handlers even when a first parameter happens to have the owner type. Message
handlers may retain other typed captures through the usual lifetime contract.
Keep the existing Runtime and type metadata alive while using these values.

After signature resolution, borrowed definitions and their metadata remain read-only and address-stable
through subsequent event registrations, including reentrant registration from
host callbacks. They remain valid until the owning Runtime is destroyed; do not
retain them beyond that lifetime. This does not make concurrent registration
thread-safe. Check the pointer before reading a name or parameters, or use its
presence directly when only testing whether an ID is registered.

Allocation and construction exceptions propagate; event registration is not a
whole-registration transaction. A definition retained after DelegateType
construction fails remains queryable but is not published by later hub
rebuilding. A completed public declaration retains its publication intent if
hub insertion subsequently throws, so later rebuilding can still adopt it.

For independently mutable or longer-lived metadata, explicitly copy the
definition after checking the pointer: `DelegateDefinition snapshot = *definition;`.
The snapshot owns its name/parameter metadata, but its IDs, callbackType,
signatureType, and signature descriptor still belong to the issuing runtime.
Do not retain those views or use the descriptor past that Runtime.

`getFirstDelegateId` and `getNextDelegateId` enumerate declarations in registration
order, ending at `DelegateId::INVALID`. IDs belong to the runtime that issued them
and remain stable as more delegates are registered. Delegate definitions and hub
delegate members use `DelegateId`. IDs do not implicitly convert to integers or
other ID categories.

### Delegate signature descriptors

Source `delegate` values are immutable signature descriptors, not Closure
objects. `delegate<T>` selects a concrete declared signature while ordinary
`T` parameters continue to accept executable callbacks. Source names such as
`Measure` can be passed or returned as signature values.

`Runtime::getGenericDelegateType()` borrows the metadata-only descriptor type.
Its canonical runtime name is `$GenericDelegate`; its source spelling is
`delegate`. `Type::getSourceTypeName()` reports the public annotation spelling,
which equals `getTypeName()` for ordinary types. Type lookup recognizes both
canonical and public spellings.

`Runtime::getDelegateSignatureType(id)` borrows the concrete selector type.
`Runtime::getDelegateSignature(id)` returns a strong
`DelegateSignatureObjectRef` to the canonical signature value. Signature values
are separate from Runtime constants. Invalid or incomplete declarations throw
NomadException without a success-shaped result.
Both kinds use ordinary object-value copying and release; descriptor objects
have the `DelegateSignatureObjectRef` strong-reference alias.

Each declaration owns one descriptor referencing its stable catalog metadata.
`DelegateType::initValue` selects that descriptor for a typed selector and
initializes bare delegate storage as unbound. Load the system module's source
declarations and bind its foreign members to expose the read-only name,
parameterCount, and returnTypeName properties. Class/member lookup on descriptor
types uses the source `system.DelegateSignature` declaration; property getters
receive the original descriptor object. Descriptors do not contain
captures or provide invoke/empty members. Unbound property access raises the
existing missing-instance error. Descriptor references must not outlive Runtime.

Callback parameters use their declared delegate type and supply an ordinary
closure value. Retain it with `ClosureRef(machine->getParameter(offset).asObject<Closure>())`
when storing a callback. Bare source `delegate` supplies signature metadata,
not an executable closure. The former expanded delegate-callback and `dispatch`
pseudo-parameters are removed.

### Keyword IDs

`registerKeyword(name, documentation)` returns a runtime-local `KeywordId`.
Registering the same name again returns the original ID without replacing its
documentation. `getKeywordId(name)` returns `KeywordId::INVALID` when absent.
`getKeywords(definitions)` replaces the supplied vector with registered
`KeywordDefinition` entries, including their documentation in `doc`.
Keyword documentation is retained without enabling a preprocessor switch.

### String and format-string IDs

`Runtime::registerString(text)` returns a `StringId`, reusing the existing ID
for identical text. `getStringId(text)` returns `StringId::INVALID` when absent.
Pass a registered ID to `getString(id)` to borrow its string object.
`getStringByName(text)` borrows an already-registered object by its text.
An invalid or unregistered ID, or missing text, returns `nullptr` without
logging. The caller decides whether to log a failed lookup. Failed lookups do
not register text or substitute an empty string.
Registered empty text still returns its non-null empty string object.
Successful lookup preserves object identity and does not change reference counts;
the returned object remains owned by the runtime.
Register static strings before executing functions; the static string table
must not grow while functions execute.

`registerFormatString(text, functionId)` returns a `FormatStringId`, reusing an
entry only when both its text and owning `CallableId` match.
`getFormatStringId(text, functionId)` returns `FormatStringId::INVALID` when
absent. `getFormatString(id)` returns a borrowed format string, or `nullptr`
for an invalid or unregistered ID. A mutable runtime returns `FormatString*`
for compilation; a const runtime returns `const FormatString*` for inspection
and execution without exposing metadata mutation.

Both ID types are declared in `<nomad/script/Runtime.hpp>`, belong to the runtime
that issued them, and remain stable as registrations are added. They do not
implicitly convert to integers or other ID categories.

### Dynamic-variable IDs

Include `<nomad/script/DynamicVariable.hpp>` for `DynamicVariableId`.
`registerDynamicVariable(name, setter, getter, type, doc)` returns a
`DynamicVariableId`, or `DynamicVariableId::INVALID` when registration fails.
`getDynamicVariableId(name)` returns `DynamicVariableId::INVALID` when absent.
For invalid or unregistered IDs, `getDynamicVariableName` throws `NomadException`,
`getDynamicVariableType` returns `nullptr`, and `canGetDynamicVariable` and
`canSetDynamicVariable` return `false`. These metadata and capability queries do
not log. Registered empty names remain valid results.

Registration takes callback wrappers by value and retains them in the runtime.
Pass lvalue wrappers to keep caller copies, or move them to transfer ownership.
The registered callbacks remain usable after the caller's wrappers are destroyed.
Referenced capture state remains caller-owned and must outlive callback use.

Compiled scripts and interpreter expressions reject reads without a getter and
assignments without a setter. Format-placeholder identifier resolution also
requires a getter.

`getDynamicVariableValue` and `setDynamicVariable` are checked host entry points.
Invalid or unregistered IDs and absent callbacks throw `NomadException` without
logging. Rejected reads leave their output unchanged before callback invocation.
Exceptions thrown by an actual callback propagate unchanged; its output writes
and other side effects are not rolled back.

`getUncheckedDynamicVariableValue` and `setUncheckedDynamicVariable` require a
compiler-resolved ID and the corresponding getter or setter. They perform no
validation and serve trusted VM dispatch. On both paths, getters provide owned
results and setters borrow their inputs, copying values they retain.

`setStringDynamicVariable` releases its temporary string on both return and
throw. A value retained by the setter remains setter-owned, even if it then throws.

`getFirstDynamicVariableId` and `getNextDynamicVariableId` enumerate registrations
in registration order, ending at `DynamicVariableId::INVALID`. IDs belong to the
runtime that issued them and remain stable as registrations are added. Hub
dynamic-variable members also contain a `DynamicVariableId`. These IDs do not
implicitly convert to integers or other ID categories.

### Variable-context IDs

Include `<nomad/script/VariableContext.hpp>` for `VariableContextId` and
`ContextVariableId`. Both types belong to the runtime that issued them, remain
stable as registrations are added, and do not implicitly convert to integers
or other ID categories.

`registerVariableContext(name, prefix, context)` returns a `VariableContextId`.
`getContextId(name)` and `getVariableContextIdByPrefix(variableName)` return
`VariableContextId::INVALID` when no context matches. `getContextName` returns
the registered name, including an empty name, or throws `NomadException` for an
invalid or unregistered ID without logging. `getVariableContext` returns a
borrowed pointer, or `nullptr` for an invalid or unregistered ID.
`getFirstVariableContextId` and `getNextVariableContextId` enumerate contexts
in registration order, ending at `VariableContextId::INVALID`.

`getVariableContextIdByPrefix(variableName)` first checks for an actual variable
member in the nearest containing hub, including dotted local member names.
Otherwise it returns the first registered matching context prefix, not the
longest prefix. This fallback does not require the variable itself to exist.
`isHubVariable(name)` is false for missing or non-variable hub members, even
when the name matches a host-context prefix. These queries do not create
variables or change context storage.

Runtime's context APIs use shallow constness. `getVariableContext` intentionally
returns a borrowed mutable `VariableContext*` even through a const Runtime.
Context value and read/write-tracking APIs remain const-callable and may update
the referenced context or live host state. The returned context also permits
metadata changes through its own APIs; const Runtime does not freeze context
contents or provide a read-only snapshot. This differs from the const format
and script-function metadata views.

`registerContextVariable(contextId, variableName, type)`,
`registerOrUpdateContextVariable(variableName, type)`, and
`getContextVariableId(variableName)` return a `ContextVariableId`, or
`ContextVariableId::INVALID` when the context or variable cannot be resolved.
Repeated resolution of the same context and local variable returns the same
handle. Variables in different contexts have distinct handles even when their
context-local IDs are equal. `registerHubVariable` also returns a
`ContextVariableId`.

Pass a registered context-variable handle to the runtime's context-variable
metadata, read/write tracking, and value APIs.

On invalid handles, `getContextVariableName` returns an empty name and
`getContextVariableType` returns `nullptr`. The read/write tracking setters and
`setContextVariableValue` leave the context unchanged; `getContextVariableValue`
leaves its output unchanged. Each of these six calls logs
`Invalid context variable id: <id>` once, from the same diagnostic source location.

Values read through
`getContextVariableValue` are borrowed; the context retains ownership.
`setStringContextVariableValue` releases its temporary string on both return and
throw. The context setter borrows the input and must copy any value it retains.
Setter exceptions propagate unchanged; a value retained before an exception
remains context-owned and is not rolled back.

The `VariableContext` interface uses context-local `VariableId` values.
Do not construct a local ID from a runtime-global handle's numeric value; use
the runtime's context-variable APIs to resolve it. Hub variable members contain
context-local `VariableId` values.

### Local variable IDs

Include `<nomad/script/Variable.hpp>` for `VariableId`. Variable maps, variable
lists, context-local APIs, script-callable locals, interpreter variable-by-ID
lookups, and VM local-variable access use this type. Scene and entity variable
access also takes `VariableId`.

`VariableId` belongs to its owning map or function's local layout, not to a
runtime-wide registry. Different owners can issue IDs with equal numeric
values. IDs remain stable as variables are added to their owner. Missing name
lookups and the end of context-local iteration return `VariableId::INVALID`.
The type does not implicitly convert to integers, `ContextVariableId`, or
other ID categories. Numeric validity does not verify ownership.

`VariableMap::getVariableOffset(id)` returns the variable's physical slot offset,
the sum of the preceding variables' `Type::getSize()` values.
`getStorageSize()` returns the total slot count, or zero for an empty map.
Logical IDs and `getVariableCount()` remain independent of physical slot counts.
Queries reflect the current metadata after variable registration or type changes;
they do not allocate storage or change existing VM access.

`ScriptCallableBase::getVariableOffset(id)` and `getVariableStorageSize()`
expose the same physical layout queries for script function, method, and
constructor locals, excluding locals and temporaries whose storage has been
eliminated. `isVariableStoredLocally(id)` identifies variables with physical local
offsets. `getNamedReturnVariable()` identifies a local backed by the function's
return destination, or returns `VariableId::INVALID`. Requesting a physical
offset for a return-backed local or eliminated temporary throws `NomadBug`.
Logical IDs, names, types, and `getVariableCount()` remain available independently
of these physical storage choices.
Local bytecode uses compiler-computed physical offsets for load, store, and
cleanup, and frames reserve/pop physical slot totals. Logical IDs remain stable
when sizes change. VM host-facing local APIs and frame-backed interpreter access
resolve those IDs through callable metadata; instruction execution does not.
`VirtualMachine::getFunctionVariableStorage(id)` borrows the complete local value
from the active script frame. The mutable overload returns
`std::span<RuntimeValue>`; the const overload returns
`std::span<const RuntimeValue>`. Both use the local's logical `VariableId` and
return exactly its type's slot count. Empty structs return an empty view with a
null data pointer. Native callbacks access their enclosing active script
frame's locals, not their native argument slots.

For an optimized named struct return, the local view borrows the actual return
destination. During initialization, inspection sees the contents written so far,
not an independent default-initialized local or an atomic whole-value assignment.
Frame writes change the same result and can affect the value returned.
Ineligible locals retain separate local storage. Interpreter-owned evaluation
and snapshots still copy; an interpreter context attached to a compiled frame
borrows that frame's live storage.

The caller supplies a valid local ID belonging to the active compiled callable
with physical local or named-return storage, and keeps its frame alive while
using the view. Eliminated compiler temporaries have no borrowable local storage.
Lookup does not copy values,
retain references, or transfer ownership. Mutating borrowed slots changes the
live local; use the type's assignment operations when replacing owned values.
The existing scalar value accessors remain for scalar/reference locals.
`getLocalStorage(offset, count)` remains the physical-range API.

Local instruction operands use full-width `Index` values, and instruction dumps
show numeric offsets. Parameter load/store/cleanup bytecode also uses full-width
physical offsets computed with `getParameterOffset(parameterId)`. Scalar accesses
address one slot below the argument anchor at that offset. Parameter IDs remain
logical metadata; native callback parameter APIs and argument shapes are unchanged.

Struct-local cleanup releases owned stored fields, including fields in nested
structs. Empty structs and fields that need no cleanup emit no cleanup
instructions. Local storage initialization supplies empty strings for stored
string fields, including fields in nested structs; other fields retain their
cleared defaults. It does not run script field initializers or constructors.
`Type::emitInitFunctionVariable(emitter, offset)` targets reserved, cleared local
storage, not an existing owned value. Aggregate local loads and stores are not
single-register operations; complete struct values use typed copies or stack
storage.

`Type::emitCopyFunctionVariable(emitter, sourceOffset, destinationOffset)`
copies between same-type local ranges, replacing owned destination fields.
Ranges must be disjoint or identical; identical ranges and empty types emit
nothing. Nested structs copy their scalar fields independently and retain
their reference fields without copying the referenced objects.

`Type::emitAssignFunctionVariable(emitter, sourceOffset, destinationOffset,
scratchOffset)` supports overlapping source and destination ranges by staging
the complete source in a same-type scratch local before replacement. Scratch
must be disjoint from both ranges and contain cleared or valid owned storage.
Its owned fields are released afterward; it can be reused and cleaned up at
function return. Identical source/destination ranges and empty types emit
nothing and leave scratch unchanged. Both emission APIs require valid reserved local ranges and
resolved sizes. They clobber the scalar result register using the existing
local load/store ownership conventions; callers must not retain an owned
result there across these operations or treat the register afterward as an
additional owned copy. They do not allocate scratch locals or evaluate source
expressions; use resolved expression/storage APIs for those operations.

`Expression::compileIntoLocal(compiler, callable, destinationId)` compiles a
resolved expression into a same-type local. Scalar expressions replace the
local using their existing result-register path. Struct-local identifiers copy
into disjoint local storage; identical source/destination locals are a no-op.
Struct parameter identifiers also copy into local storage, preserving the
parameter's value. Registered aggregate-returning calls, stored property reads,
and `new` expressions also support local destinations. The destination ID is
resolved to a physical offset during emission, and its storage must be reserved
before execution. This API does not allocate temporary locals or stage assignment
targets. It follows the same result-register ownership preconditions as local
copy emission.

Compiled struct-local assignments allocate a same-type staging local during
resolution. The RHS completes there before destination replacement; owned
staging fields are released after each assignment. Staging locals participate
in physical frame reservation and return cleanup, but their internal names
are hidden by `getVisibleVariableName`. Repeated resolution reuses the same
staging local. Scalar assignments retain their existing path. Struct parameter
targets use the same staging contract and replace the parameter copy, not the
caller's original value. Stored-field and call-result assignments also stage
complete struct values before replacement. Interpreter assignments use their
own typed-storage path rather than these emission APIs.

`Type::emitCopyParameterToFunctionVariable(emitter, parameterOffset,
destinationOffset)` replaces a same-type local from a disjoint parameter block.
Nested fields use physical parameter offsets in reverse anchor-relative order
while destination fields retain increasing local offsets. It follows the local
copy result-register ownership contract and does not allocate storage.
`StructType::emitFreeParameter` releases owned nested fields and clears their
slots. It is explicit: function return does not release caller-owned arguments.
Empty types emit nothing; nonempty ranges require valid storage and finalized
layouts. Struct parameter sources can be assigned to locals using existing
assignment staging.
`Type::emitCopyFunctionVariableToParameter(emitter, sourceOffset, parameterOffset)`
copies disjoint same-type local storage into a parameter block, replacing its
owned fields. Nested parameter field offsets use the same reversed order as
parameter-to-local copying. It follows the same result-register ownership
preconditions and does not allocate storage. Compiled struct parameter assignment
stages the entire RHS first, including for self-assignment and parameter sources.
Argument ownership and cleanup responsibility remain with the caller.

Struct local and parameter identifier arguments push field copies directly
onto the argument stack without allocating `$argument` staging locals.
Other struct expression forms retain hidden `$argument`-prefixed same-type
staging locals allocated during resolution. Each such RHS completes in staging, then
`Type::emitPushFunctionVariable` pushes an owned copy in increasing field-slot
order and staging ownership is released. The caller releases nested argument
fields after the call using `StructType::emitFreeStackValue`, then pops physical
argument slots. Arguments still evaluate right-to-left. Empty structs consume
zero argument slots; scalar and specialized event argument shapes are unchanged.
Local and parameter struct sources and struct-returning calls are supported.
Legacy scalar host argument containers do not accept structs; interpreter calls
use complete typed storage.
Struct local/parameter load emission supports `ExpressionTarget::Stack`, returning
the first emitted operand position, or `NOMAD_INVALID_INDEX` for empty structs.
Result and intermediate register loads remain unsupported.

An offset query requires resolved sizes for the preceding variables; a total-size
query requires resolved sizes for every variable. Missing types, deferred-size
queries, and slot-count overflow throw `NomadException`. An invalid or out-of-range
ID passed to `getVariableOffset()` also throws `NomadException`; an in-range ID
does not prove ownership by this map.

Parameter positions, capture-list positions, and stack offsets remain numeric.
Compiler identifier metadata separates `variableId` from `parameterId`.
Capture metadata retains `CaptureSource`; read `variableId` only for
`CaptureSource::Variable`, and `parameterId` only for `CaptureSource::Parameter`.
Script-callable `createCapture` overloads take either a `VariableId` for a
variable source or a numeric `NomadId` for a parameter source, followed by the
name and type. `flagVariableAsCaptured` and `flagParameterAsCaptured` provide
the corresponding source-specific registration APIs.

### Borrowed struct call storage

Low-level integrations using `InterpreterCallFrame` (include
`<nomad/interpreter/InterpreterCallFrame.hpp>`) can borrow writable result slots
with `RuntimeValue* getResult() const`. `getResultSize()` reports the complete
result width; empty structs and void return zero and use a null pointer.
The view is valid only within the call frame's lifetime and does not transfer
ownership. After execution, use `getResultValue()` to copy the complete result
into an independently owned `InterpreterValue`. Ordinary host calls should
prefer the typed `Interpreter` invocation APIs.

The VM supports internal borrowed storage pointers on its existing value stack.
`RuntimeValue::setStorageAddress()` and `getStorageAddress()` store/read a
`RuntimeValue*` without ownership changes. An address slot must never be treated
as an object value or passed to object cleanup.

For a low-level call fixture, push a required destination pointer, then a required
receiver pointer, then explicit arguments in their existing right-to-left order.
If explicit arguments occupy `N` slots, the receiver pointer is at parameter
offset `N`; the destination pointer is at `N + 1` with a receiver, or `N` without
one. Empty structs require no pointers. Hidden pointers are excluded from logical
parameter metadata and do not change explicit parameter offsets.

`VirtualMachine::getLocalAddress(offset)` addresses the first local slot at a
physical offset. `getParameterAddress(distance)` uses the distance from the active
argument anchor to the first slot of a block, not its logical parameter ID.
For a block at parameter offset `offset` with width `size`, that distance is
`offset + size - 1`, folded by the compiler for nonempty blocks.
`pushStorageAddress(address)` pushes one borrowed pointer slot.
`getStorageParameter(pointerOffset, fieldOffset)` accesses a field through the
pointer parameter; const VM access exposes a read-only field reference.

These are trusted internal APIs. Callers must supply valid nonempty ranges,
storage-pointer slots, and physical offsets; access does not perform span,
presence, width, or type checks. Storage and enclosing owners must remain alive
and stable throughout the operation. No address is required for empty structs.

Address and indirect-access opcodes use full-width `Index` operands. Scalar
loads/pushes copy slots; reference loads/pushes retain objects. Indirect stores
follow existing result-to-storage ownership transfer: release any previous owned
field first, store the result, and do not treat the result register afterward as
an additional owned copy. Explicit indirect cleanup releases and clears fields.
These operations do not allocate destination storage or select initialization
versus replacement behavior.

Existing script/native calls and returns use their ordinary parameter anchors.
Nested calls and synchronous host reentry restore those anchors; no additional
aggregate-state register or per-call allocation is required. Callers clean owned
argument fields and pop hidden pointers without object cleanup. The earlier
`StructCallState`, binding accessors, and separate snapshot vector are removed.

`Callable::getCallStorageLayout()` and the script-callable view expose
compiler-side `CallStorageLayout` metadata: `argumentSlotCount`, optional
`receiverOffset` and `returnOffset`, and `stackSlotCount` for arguments plus
required hidden pointers. Existing logical parameter counts and physical
parameter offsets exclude these descriptors. Nonempty struct method receivers
use one pointer; nonempty struct results use one pointer. Empty structs and
scalar/void results need no return pointer. Ordinary object receivers and saved
call-frame slots are not included.

The overload `getCallStorageLayout(argumentSlotCount)` accepts a compiler-resolved
physical call-site width. Without it, the query uses the signature layout.
Signature queries require resolved parameter
sizes; both overloads require resolved return/receiver sizes and reject total
slot overflow with `NomadException`. These queries do not change VM call paths
or save metadata values on the stack.

`Compiler::addFunctionCallIntoLocal(targetId, caller, arguments, destinationId)`
emits a resolved script/native free-function call into a same-type reserved struct
local. It pushes a destination address only for a nonempty result, evaluates
arguments in their existing right-to-left order, emits the ordinary call,
cleans argument ownership, and pops the unowned destination pointer. Empty
results emit no pointer or pointer cleanup. The destination must contain cleared
or valid owned fields for the callee's destination emission; use a separate
staging local before replacing an existing live target when required.
This API does not resolve arguments, initialize storage, run constructors, or
choose copy-elision eligibility.

`Compiler::addFunctionCallIntoReturn(targetId, caller, arguments)` calls a
resolved script/native free function using the enclosing callable's struct
return destination. Both return types must match, arguments must contain only
explicit free-function arguments, and destination fields must be cleared or
valid owned values. Empty results require no destination pointer. The API does
not reserve local storage or stage an existing assignment target.

`Compiler::addStructCreationIntoReturn(constructorId, caller, arguments)`
constructs a struct in the enclosing callable's return destination. The
constructed type must match the caller's result, and arguments must contain
only explicit constructor arguments. Destination fields must be cleared or
valid owned values and disjoint from borrowed sources; their previous ownership
is released before construction. Empty structs omit the destination pointer
but still evaluate arguments and execute initialization and constructor bodies.
Use separate staging storage when replacing an existing live assignment target.

Custom struct expressions can opt into this return path by overriding
`Expression::supportsReturnDestination()` and `onCompileIntoReturn`.
`compileIntoReturn(compiler, caller)` requires a resolved expression with the
same struct type as the enclosing callable's result. Expressions default to
the existing local-and-copy return path unless they opt in.

Compiled free-function expressions returning a struct support local destinations,
including staged assignments and struct arguments. Script `return` statements
support struct locals, parameters, and nested function calls. Returned fields are
copied into the caller's destination before local cleanup, except that
`return makePoint ...` forwards a struct-returning free-function call directly
to that destination, and `return new Point ...` constructs there directly,
without an intermediate return local or copy. `return point.copy ...` also
forwards a struct result from a method on a struct or class receiver. This also
works inside methods, without confusing the result destination with the receiver.
Parameter/property returns and ineligible locals retain their copy paths.
Compiled free functions also support a conservative named-return case: a fresh,
uncaptured, nonempty struct local initialized by a return-forwardable expression
and immediately returned at the end of a straight-line body. It must have the
exact result type, no other reads or assignments, and no competing return or
control-flow paths. Parameters, receivers, empty structs, intervening statements,
and broader mutable-local cases keep their existing paths. Optimized locals
expose the actual in-progress return destination to frame inspection, as
described under [local variable IDs](#local-variable-ids).
Existing assignment
targets are replaced only after their source expression finishes. Discarded
struct results are released, and empty results still execute their side effects.
Interpreter-owned evaluation retains ordinary copies, without NRVO.

`Compiler::addStructMethodCall(methodId, caller, arguments, receiver,
destinationId)` emits resolved script/native method calls borrowing a struct
local, ordinary parameter, or enclosing struct-method receiver. `receiver` is
an `IdentifierDefinition` with the corresponding storage category and ID.
Arguments contain only explicit arguments; do not set their object receiver
type. Struct results require a same-type reserved destination local, even when
empty. Scalar/reference/void results require no destination; scalar/reference
results use the ordinary result register.

Nonempty result and receiver pointers are pushed in that order before explicit
arguments. Empty storage contributes no pointer. Parameter addresses use
precomputed anchor distances; nested methods forward the enclosing receiver
pointer. Explicit arguments remain owned copies and retain their existing
evaluation order and cleanup. The borrowed receiver is not copied, retained, or
freed by the call emitter. Destination fields must be cleared or valid owned
values, with storage disjoint from the receiver and arguments.

The callee accesses its struct receiver through the hidden storage parameter,
not `VirtualMachine::getThis()`. Existing call frames preserve the enclosing
object receiver without an additional `push_this`/`pop_this` pair. This emission
API does not register methods, resolve source expressions, or compile method
bodies.

`Compiler::addStructMethodCallIntoReturn(methodId, caller, arguments, receiver)`
forwards a native/script method's struct result into the enclosing callable's
return destination. The method must have a struct receiver and the same result
type as the caller. `receiver` is a resolved `StorageLocation`; explicit arguments
must not include an object receiver. Destination fields must be cleared or valid
owned values, disjoint from borrowed receiver and argument storage. Enclosing
class owners are retained across argument evaluation and the call, then released.
Empty receivers and results omit only their respective hidden pointers. This API
does not allocate receiver temporaries or stage assignment targets.

`Compiler::addObjectMethodCallIntoLocal(methodId, caller, arguments, receiver,
destinationId)` emits a native/script class-method call returning a struct into
a same-type reserved local. `receiver` is a resolved class-valued `Expression`;
arguments contain only explicit arguments, without an object receiver type.
The receiver is evaluated once before right-to-left argument evaluation and
retained until the call finishes. Replacing its original variable during argument
evaluation does not redirect the call. Destination fields must be cleared or
valid owned values; use disjoint staging storage when replacing an existing
assignment target.

`Compiler::addObjectMethodCallIntoReturn(methodId, caller, arguments, receiver)`
instead forwards the enclosing callable's same-type struct return destination.
It does not register an intermediate return local or copy. Neither emitter
changes the caller's enclosing object receiver. Empty results execute the call
without a destination pointer; one-slot structs still use struct return storage.

Compiled native/script class methods can return structs for local values,
arguments, field initializers, staged assignments, discarded calls, and
temporary-rooted field access. Returned structs own independent field storage;
contained class references retain ordinary shared reference semantics.

Compiled member expressions can call registered struct methods on locals,
ordinary parameters, a struct method's `this`, and nested struct properties
rooted in that storage. They can also borrow stored struct variables from
class objects, including nested structs and temporary class-object results.
The object expression is evaluated once before explicit arguments, and its
owned reference remains on the stack until argument and descriptor cleanup
complete. Replacing the original variable during argument evaluation does not
change the object receiving the call. Calls mutate the borrowed
receiver, while explicit struct arguments remain independent copies. Struct
results support assignment, arguments, returns, and discarded call statements.
A script method can copy or return `this`, or pass it as an ordinary struct
argument; those uses copy its fields rather than expose the borrowed address.
Empty receivers and results still execute their calls.

Compiled struct method calls also accept temporary receivers, such as
`(new Point 3).move 2` or `(makePoint).read`. The receiver is evaluated once
before explicit arguments, and its owned fields are released when the call
finishes. Returned strings, class references, and struct copies remain valid
after that release. Chained method returns and empty temporary receivers follow
the same rules. Interpreter struct construction and member calls remain separate.

Stored struct properties rooted in locals, ordinary struct parameters,
borrowed struct `this`, class objects, or temporary struct values can be read
and assigned in compiled scripts.
Nested scalar/reference fields load and store directly. Struct field
values can be copied into locals, passed as ordinary arguments, or returned.
Aggregate field assignments evaluate the complete right-hand side in reserved
local storage before replacing the field, including self-assignment and
method calls that mutate the target. Reference fields retain ordinary
reference semantics. Empty property calls and assignment expressions still
execute their side effects.

Temporary-rooted access, such as `(makePoint).x`, `(new Outer).point.x`, or
`(makeOuter).point.move 2`, evaluates the complete root once before the
assignment's right-hand side or the method's explicit arguments. The complete
root remains alive until the read, assignment, or call finishes, then its owned
fields are released. Extracted strings, class references, and struct copies
remain independently owned. Assigning to or calling a mutating method on a
temporary field changes only that temporary, except for shared class references
stored in its fields. Empty fields still evaluate and release their root.
The interpreter can read stored struct variables through these roots and owns
the extracted value. It can invoke methods on stored and temporary struct
receivers and assign their stored fields. Method-backed native struct-valued
properties support interpreter access; their getters return owned temporaries,
not stored-field aliases.

Object-owned reads evaluate the owner once and keep it alive until copied values
are independently owned. Writes retain the original owner and capture the
destination before evaluating the RHS. Replacing the owner's former variable
during the RHS therefore does not redirect the assignment. Aggregate writes
stage the complete value before replacement, including self-assignment and
RHS method calls that mutate the destination. Reference properties keep their
ordinary reference semantics.

Class variables can have struct-valued explicit initializers, and constructor
assignments can infer struct-valued variables. Their default initialization
uses existing type defaults recursively; copying or initializing storage does
not run a struct constructor. Existing initializer restrictions on user-written
`this` expressions remain unchanged.

Struct closure captures copy complete values, including nested and empty
structs; contained class references remain shared. See
[closure capture storage](#closure-capture-storage) and
[typed callback invocation](#typed-callback-invocation).

`Expression::getStorageLocation()` returns an optional compiler-only
`StorageLocation` for an addressable local, parameter, borrowed receiver, or
stored struct property. Its logical root remains stable until physical offsets
are computed during emission. Types and nested property layouts must be
finalized before deriving properties or emitting storage operations.
`getVariable(variable)` derives same-owner stored struct field storage.
`emitLoad` loads scalar/reference registers or pushes owned aggregate copies;
`emitStoreResult` replaces a scalar/reference leaf and transfers ownership of
the result register. `emitCopyToLocal` and `emitCopyFromLocal` require same-type
locals and disjoint or identical ranges; overlapping replacements require prior
staging. `emitAddress` pushes a non-owning pointer for nonempty storage and
nothing for empty storage. `Compiler::addStructMethodCall` also accepts this
storage description for nested receivers. These operations do not allocate
runtime call state or perform runtime alias checks.
`emitAssignment(compiler, caller, expression, stagingVariable)` performs the
complete assignment lowering. The expression must be resolved and same-type;
struct assignments require a same-type reserved staging local disjoint from
the destination and source. Scalar/reference assignments need no staging local.

`StorageLocation(ownerExpression, variable)` describes a stored struct field
of a resolved class expression. The expression must have the variable's owner
type and remain alive through emission; accessor properties are not supported.
`getVariable` can further select nested stored struct variables.
`StorageLocation(variable)` instead selects the enclosing class receiver; the
caller must have the matching resolved receiver type.
Both forms support receiver addresses, value loads, local copies, and assignments.
`emitRetainOwner` evaluates the class expression into one owned stack slot;
`emitFreeOwner` releases and pops that slot when it is back at the stack top.
For object-owned locations, `emitAddress` takes the owner's current stack
distance, including any result descriptor already pushed. The struct-method
call emitter sequences these operations automatically. Ordinary local,
parameter, and borrowed receiver roots emit no owner retention or cleanup.
Empty receivers still evaluate and retain
their class owner, but emit no receiver address.
Object-owned `emitLoad` and `emitCopyToLocal` evaluate and release their owner
automatically. Low-level `emitStoreResult` and `emitCopyFromLocal` instead
require a captured destination address in intermediate and a retained owner;
use `emitAssignment` to prepare and clean up that scope.

`StorageLocation(valueExpression, variableId)` describes a resolved temporary
struct in a same-type reserved local. The expression must remain alive through
emission, and the local must be disjoint from destinations and argument storage.
`getVariable` preserves this root's lifetime across nested field selection.
`emitRetainOwner(compiler, caller)` evaluates the root into the local;
`emitFreeOwner(compiler, caller)` releases the complete root's owned fields.
Value loads, local copies, assignments, and struct method calls sequence these
operations automatically, including zero-slot fields. Low-level address and
store/copy-from-local operations require the caller to establish and clean up
this lifetime scope; they do not reevaluate the root.

`op_stored_property_address_push(ownerOffset, firstOffset, lastOffset)` provides
the address primitive for object-owned struct access. `ownerOffset` is
the distance from the current stack top to an already-retained object, measured
before the address is pushed. The other operands are inclusive physical slot
offsets within that object, computed by the compiler. All three are full-width
index operands. The opcode requires a nonempty, ordered range
(`firstOffset <= lastOffset`) and pushes exactly one borrowed storage pointer.
It preserves the owner and both value registers without retaining or releasing
the object.

`VirtualMachine::getStoredPropertyAddress(receiver, firstOffset, lastOffset)`
exposes the same borrowed pointer contract. Both entry points check that the
receiver has script-object storage and that its actual allocation contains the
last slot before forming an address. This rejects missing storage on older
instances after class extension. Ordered bounds and a live owner remain caller
requirements. Empty structs do not request an address; their owner evaluation
and method side effects execute without a pointer.

This primitive itself does not manage owner lifetimes. Compiled method calls
retain the evaluated owner through argument evaluation and the borrowed call,
then release it without clobbering scalar/reference results. The existing
fatal-fault contract still applies; this lowering adds no exception unwinding.

Indirect value operations use the trusted borrowed address in intermediate:
`op_storage_load_r`, `op_storage_push`, `op_object_storage_load_r`,
`op_object_storage_push`, `op_storage_set`, and `op_object_free_storage`.
Each takes one full-width physical slot offset and performs no further type,
capacity, or alias check. Reference loads/pushes retain their copied value;
stores transfer result ownership after any required destination release.
`VirtualMachine::getStorage(offset)` exposes the same unchecked, borrowed slot.
The address must remain valid and its owner alive for the entire operation.

The corresponding type-owned APIs are `emitLoadStorage`, `emitFreeStorage`,
`emitInitStorage`, `emitCopyFunctionVariableToStorage`, and
`emitCopyStorageToFunctionVariable`. Nested structs emit recursive field
operations. Copies require same-type disjoint storage and replace
owned destination fields. They preserve the address and clobber result.
Stack loads preserve result and the address while pushing owned field copies
in increasing physical order; an intermediate-target load overwrites the
borrowed address after reading. Struct result/intermediate loads remain
unsupported. Empty types emit no field access or address dereference.
Initialization supplies existing defaults without running constructors.

The type-owned emission APIs also support borrowed storage:

- `emitCopyFunctionVariableToStorageParameter(emitter, sourceOffset,
  pointerOffset, fieldOffset)` replaces a borrowed destination from a local.
- `emitCopyParameterToStorageParameter(emitter, sourceOffset, pointerOffset,
  fieldOffset)` replaces it from an ordinary parameter block.
- `emitCopyStorageParameterToFunctionVariable(emitter, pointerOffset,
  fieldOffset, destinationOffset)` replaces a local from borrowed storage.
- `emitFreeStorageParameter(emitter, pointerOffset, fieldOffset)` releases and
  clears owned fields without releasing the pointer or enclosing owner.
- `emitLoadStorageParameter(emitter, pointerOffset, fieldOffset, target)` loads a
  scalar/reference field or pushes a struct's field copies in increasing order.
  Struct result/intermediate register loads remain unsupported. The return value
  is the first pointer operand position, or `NOMAD_INVALID_INDEX` for empty types.

All offsets are physical and resolved at emission. Nested parameter source
offsets remain reverse anchor-relative; borrowed fields and locals use increasing
offsets. The caller must provide finalized types, same-type disjoint source and
destination ranges, and cleared or valid owned destination fields. For possible
overlap, stage the source in disjoint local storage first; these APIs do not
allocate scratch, perform alias checks, or provide scratch-backed aggregate
replacement themselves. Copies retain reference fields and clobber the result
register under the existing local-copy ownership contract. Empty types emit
nothing. Initialization supplies existing type defaults separately and does not
run constructors.

Compiled source and the interpreter support struct construction and free-function
arguments/results. All execution is synchronous; suspension and resumption are
not supported. `VirtualMachine::run` is the raw scalar script invocation entry point;
it rejects struct arguments and returns instead of treating them as single slots.
Use the typed Interpreter invocation APIs for host function and method calls.
The former VM `runScript`, `runNative`, `runNativeFunction`, `runNativeMethod`,
and `runScriptMethod` wrappers have been removed.

`run(function, args, captures)` keeps explicit arguments in
`std::vector<RuntimeValue>` and accepts optional captures through
`std::span<const RuntimeValue>`, defaulting to an empty view. Both inputs remain
caller-owned and must outlive the synchronous call; the VM copies and retains
its stack values as before. Supply prepared arrays or vectors instead of a
capture initializer list. Rebuild C++ consumers of the changed capture signature.
Larger calls remain supported without an inline-storage argument limit.

The raw `executeFunction` overloads discard results without copying when no
`returnValue` is supplied. With `returnValue`, the caller receives an owned copy;
the VM releases its completed result even if that copy throws. Copy failures
propagate to the host. An invalid function ID or null closure logs an error and
returns without executing or replacing the caller's result. Argument validation
keeps the raw runner's exception policy: script argument errors use
`VirtualMachineException`, while closure signature errors use
`std::invalid_argument`.

Low-level VM execution uses `captureExecutionState()` and
`restoreExecutionState(state)` for instruction, stack, parameter, local,
receiver, and running state. Snapshots borrow receiver/storage references;
they do not retain values or preserve result/intermediate registers.
Restoration does not release values in discarded stack slots.
It restores active-callable identity through the saved local-frame index;
the borrowed frame storage must remain valid.

For scoped restoration, include `<nomad/script/ExecutionStateGuard.hpp>` and
create `const ExecutionStateGuard state(machine)` before changing the VM state.
The guard restores the complete execution snapshot on normal scope exit and
exception unwinding. It cannot be copied or moved. The VM and borrowed receiver
and storage must outlive the guard. `release()` leaves the current execution
state active without restoring the snapshot.

The guard does not preserve result/intermediate registers or release stack
values. When using `InterpreterCallFrame`, construct the guard after preparing
the frame so execution state is restored before the frame releases its arguments.
Keep a narrower scope when restoration must happen before consuming the result.

`InterpreterCallFrame` preserves result/intermediate registers while owning
call arguments and results. Its destructor releases those values before
restoring the borrowed registers. Low-level callers outside a call frame must
preserve any register contents they need across execution and release owned
temporary values before restoring them.

Argument cleanup metadata has one inline entry, with heap fallback for larger
lists. This counts logical arguments plus captures, including empty values,
not their storage slots; a multi-slot struct uses one entry. It does not limit
supported argument or capture counts.

`getResult()` borrows writable storage until frame destruction. Scalar/reference
results use the VM result register; nonempty struct results have independent,
cleared storage whose address remains stable through nested calls. Void and
empty struct results return `nullptr`. Use `getResultValue()` for an owned
snapshot that can outlive the frame. Rebuild consumers when updating the frame's
C++ object layout.

`enterScriptFrame(callable, receiver)` takes a registered, compiled
`ScriptCallableBase` from the VM's runtime and requires arguments/hidden pointers
already on the stack. It starts script execution
and enters a frame. `executeScript()` executes bytecode until stopping.
`enterNativeFrame(receiver)` binds the current stack arguments and receiver
without executing a callback or changing the running flag.
The optional receiver defaults to an empty value for free functions and
struct methods; struct receiver pointers follow `Callable::getCallStorageLayout()`.

`callScriptFunction(callable, reservedStackSlots)` and
`callScriptMethod(callable, reservedStackSlots)` likewise take an already-resolved
script-callable reference and a compiler-verified local/temporary-slot budget.
Each script frame requires five additional `RuntimeValue` slots beyond its
arguments and reserved body storage. Receiver references in the frame remain borrowed.

For hosts emitting bytecode, `op_call_script_function` and
`op_call_script_method` keep two operands: a `CallableId` encoded with `addId`,
then the reserved slot count encoded with `addIndex`. The target operand is no
longer a start address. Existing bytecode emitters must be updated; rebuild C++
consumers of the changed low-level call signatures.

The caller owns argument, receiver, and result storage, invokes native callbacks,
and restores the enclosing execution state before releasing and popping arguments.
The typed Interpreter APIs perform these steps synchronously. VM faults
remain fatal; these primitives are not fault-recovery or value-unwinding APIs.
Execution exceptions do not unwind bytecode-owned arguments, including arguments
to a failed constructor. Do not resume a failed execution or assume all abandoned
stack values have been released.

`pushStorage(storage)` copies contiguous raw slots onto the VM stack without
retaining references. The caller supplies ownership for those slots and must
eventually release and pop them. The complete range must fit; an overflow fails
before changing the stack. An empty view pushes no slots.

### Class type property metadata

`ClassType` describes both native and script-defined class types. `isOpen()` reports
whether external script declarations may extend it. Closed types are not immutable.
`Type::asClassType()` returns the same descriptor as a borrowed `const ClassType*`
for class types and their subclasses, including strings, or `nullptr` for other types.

`ClassType` inherits member metadata from the abstract `CompositeType` base
(include `<nomad/script/CompositeType.hpp>`). `Type::asCompositeType()` returns that
descriptor as a borrowed `const CompositeType*` for classes, their subclasses,
and structs,
or `nullptr` for types without composite metadata. The composite view exposes the type
name, openness, initializer name, variables, properties, constructors, methods,
and field layout queries. Its descriptors and IDs are the same as the class view.
Existing `ClassType` member APIs remain available through
`<nomad/script/ClassType.hpp>`. Class values retain their one-slot reference and
ownership behavior.

Variables own stored field values. Properties have accessor code and no field
storage. These categories have separate metadata and ID types.

Register the owner type with the runtime before declaring its members.
`TypeManager::registerScriptClassVariable(ownerTypeId, name, valueType)` declares
a stored class variable and returns a `MemberVariableId`, or
`MemberVariableId::INVALID` on failure. The owner ID must identify a class type
in the manager's runtime. The value type must be registered with that runtime,
non-internal, and non-void. Repeating a declaration with the same name and type
returns its existing ID. Conflicting definitions are logged and rejected without
changing the type. Host declarations are permitted on open and closed types;
openness controls whether scripts may add external fields.

`registerScriptStructVariable(ownerTypeId, name, valueType)` provides the same
stored-field contract for struct owners. Each operation rejects the other
owner category, invalid or unused IDs, and invalid value types with a logged
error. Field names are stored as supplied; identifier syntax is validated by
the compiler, not by these registration operations. These declarations create
`Variable` metadata, not accessor callbacks. Names already used by properties or
native/script methods are rejected by the declaring type's member catalog,
including methods not indexed for Runtime native-member lookup. Method-name
collisions are logged as conflicting variable declarations. Register stored fields
through TypeManager's explicit
class or struct operation; the owner category is selected by the host.

`Runtime::getVariable(id)` accepts `MemberVariableId` and returns stored-variable
metadata. `Runtime::getProperty(id)` accepts `PropertyId` and returns native or
script accessor metadata; `getNativeProperty(id)` returns only native properties.
Invalid or unregistered IDs return `nullptr`. Include
`<nomad/script/Variable.hpp>` for `Variable`/`MemberVariableId`,
`<nomad/script/Property.hpp>` for `Property`/`PropertyId`, and
`<nomad/script/NativeProperty.hpp>` for native accessors.

Both descriptors provide `getId()`, `getClassType()`, `getOwnerType()`,
`getName()`, `getValueType()`, and `getDoc()`. `getOwnerType()` returns a borrowed
`const CompositeType*`; `getClassType()` is `nullptr` for struct owners.
Only `Variable` provides `hasExplicitInitializer()`: constructor assignments do
not set this flag. `Runtime::setVariableHasExplicitInitializer(variableId, value)`
updates it for a valid stored variable.

`CompositeType::getVariable(name)`, `getVariable(id)`, and `getVariables()` expose
stored members. `getProperty(name)`, `getProperty(id)`, and `getProperties()`
expose accessors only. The corresponding counts are `getVariableCount()` and
`getPropertyCount()`. Returned pointers are borrowed and remain stable until
runtime destruction, including when more members are declared. IDs are
runtime-wide within their separate catalogs, not field indices; do not convert
between `MemberVariableId` and `PropertyId`. Member-variable IDs are also distinct
from the `VariableId` used for callable locals.

`Runtime::getMemberId(type, name)` returns an optional `MemberReference` for a
stored variable, property, or method, including script and unindexed methods.
`getMemberType(member)` distinguishes the category. `getMemberValueType(member)`
returns the variable/property value type, or `nullptr` for methods or invalid
members. Use `resolveMethod` to select a method overload.

Stored variables, properties, and method callables expose `getVisibility()` and
`setVisibility(MemberVisibility)`. Include `<nomad/script/Member.hpp>`
for `MemberVisibility::Public` and `MemberVisibility::Private`; members are public
by default. Stored variables and properties also provide
`getSetterVisibility()` and `setSetterVisibility()`. A private member's effective
setter visibility is always private. Source `present` fields have public read
visibility and private assignment visibility; they remain stored variables,
without getter/setter callables.

Include `<nomad/compiler/AccessPolicy.hpp>` for
`nomad::canAccessMember(runtime, member, declaringType, assignment, sourceName)`.
It queries language visibility without reading or writing a value and takes a
`const Runtime&`. `declaringType` defaults to
`nullptr`, meaning an external caller; `assignment` defaults to `false` and
selects setter visibility when `true`. Private access requires the lexical
declaring type, not merely the type of an available receiver. Invalid members
return `false`. The optional `sourceName` grants access to file-private owner
types only in their declaring source. Presence of a getter/setter is a separate
contract.

`nomad::canAccessConstructor(runtime, id, declaringType, sourceName)` applies
the same lexical/source access rules to a selected constructor. Invalid
constructor IDs return `false`; overload selection is a separate operation.
The former Runtime query methods are removed.

Metadata lookup and overload resolution still return private members.
Trusted host member/callable APIs do not enforce language privacy; use the query
when presenting script-visible members. Interpreter source expressions enforce
privacy, with lexical access retained when evaluating an active compiled
member or nested callback frame. See
[private instance members](language.md#private-instance-members) for source rules.

File-private declarations retain normal type, callable, constant, and context
variable IDs. Their registered names are path-qualified and distinct from the
names used in source code. `Runtime::resolveDeclarationName(name, sourceName)`
returns the private registered name visible in that source, or the supplied
name when no private declaration shadows it. Use the returned name with the
ordinary catalog lookups. `getDeclarationName(registeredName)` returns the
original source spelling.

`canAccessDeclaration(registeredName, sourceName)` checks file visibility;
an omitted source name denotes an external caller.
`getInaccessibleType(type, sourceName)` returns the first private type unavailable
to that source, including one nested in a parameterized or callback type, or
`nullptr` when none is inaccessible. The queried types must belong to the runtime.
`TypeManager::getTypeArguments(type)` returns the registered type arguments,
including callback parameters and return types, without traversing stored fields.

`registerPrivateDeclarationName(name, sourceName, sourceIdentity)` reserves a
source-scoped name alias, not a type or execution ID. The identity should be the
full backing path when available, or a unique virtual-source identity otherwise.
The operation returns the registered name, reuses an existing alias for the same
source/name, and logs and returns an empty string for missing names or identities.
It does not register the declaration itself.

Source `prop` declarations expose `ScriptProperty` metadata after compilation.
Their type comes from the getter's return value; it may be unresolved before
type inference completes. `getGetterMethodId()` and `getSetterMethodId()` expose the accessor
callables, with `CallableId::INVALID` for an absent setter.
`hasGetterMethod()`/`hasSetterMethod()` report method presence without executing
the accessor. Accessors borrow the existing class or struct receiver and
return ordinary owned values. A returned struct is a snapshot; nested edits
do not call a setter automatically.

`Runtime::registerAccessorProperty(ownerId, name, getterId, setterId)`
also declares a property from registered Nomad or native methods. The getter
must belong to the exact class/struct owner, take no explicit
arguments, and return a non-void value. An optional setter belongs to the same
owner, takes one argument matching the getter's type, and returns `void`.
Finish compilation and type inference before invoking the accessors.
Invalid owners, signatures, and member-name collisions are logged and return
`PropertyId::INVALID`. Source-defined write-only properties are not supported.
See [computed properties](language.md#computed-properties) for source syntax.

Hub properties use the same `PropertyId` catalog. Their
`getDeclaringHub()` identifies the borrowed hub owner; `getOwnerType()` and
`getClassType()` return `nullptr`. Instance properties instead return
`nullptr` from `getDeclaringHub()`.

`Runtime::getHubProperty(qualifiedName)` returns hub-property metadata, including
private declarations when their registered name is supplied. A hub's
`getMember(name)` exposes its `PropertyId` in `HubMember`. Properties do not
have context-variable IDs or add stored hub values.

`getGetterCallableId()`/`getSetterCallableId()` and
`hasGetterCallable()`/`hasSetterCallable()` cover method-backed instance
properties and function-backed hub properties. Absent accessors return invalid
IDs. Callback-only native accessors still use their native getter/setter
callbacks rather than callable IDs.

`Runtime::registerScriptHubProperty(qualifiedName, path, source, hasSetter)`
declares a property in an existing hub and its receiverless script accessor
functions. The getter's inferred result supplies the property's type; the
optional setter's `value` parameter uses that type and its result is `void`.
Missing hubs and conflicting names are logged and return `PropertyId::INVALID`.
Compile the accessor bodies before invocation. The host can use
`Interpreter::runFunction` with the accessor IDs; returned structs retain
ordinary owned-value semantics.

`canAccessHubProperty(propertyId, sourceName, assignment)` queries file-scoped
read or setter visibility. Supply an empty source name for an external caller.
As with other host APIs, direct callable invocation remains trusted.

Callables expose `getReceiverType()` separately from their declaring owner,
available through `getClassType()` or `getDeclaringHub()`. Hub-owned functions
and accessors have no receiver and use the ordinary function-call APIs.
Receiver-independent source class/struct methods are automatically static:
`getClassType()` still identifies their declaring type, while
`getReceiverType()` returns `nullptr`. Constructors, property accessors, native
methods, and object-script file bodies retain their receivers.

Static method IDs remain method IDs; `Runtime::getFunction(id)` does not
reclassify them as free functions. `Interpreter::runFunction(callableId,
arguments)` invokes native functions, compiled free functions, and compiled
receiverless script methods using typed arguments
and returns an owned `InterpreterValue`, including complete struct results.
It rejects unknown, receiver-bound, or uncompiled callables and invalid arguments
with `std::invalid_argument` before execution. Existing object/struct method
APIs may still invoke static methods through an instance, without providing
that instance as the callee's receiver.

Language visibility applies to interpreter source calls, not trusted direct
host invocation. Active static frames retain declaring-type and source-file
access rights without a `this` binding.
`VirtualMachine::getScriptReceiver()` returns `nullptr` for static methods and
free functions, rather than the caller's saved receiver. Host callbacks that
need an instance receiver must be called from a method that explicitly uses
`this` in its Nomad source.

The name overload on `CompositeType` (including class and struct descriptors)
accepts a borrowed `NomadStringView`; names need not be null-terminated and are
not retained. Existing string arguments remain valid. Rebuild C++ hosts and
native modules against the updated name-lookup signature.

`ClassType::getFieldIndex(id)` accepts a `MemberVariableId` and returns its
zero-based owner-local logical field index. Indices remain stable as variables
are appended. Properties have no member-variable ID or field index.
Invalid and other owners' variable IDs return `NOMAD_INVALID_INDEX`.
Index order follows successful
registration order, not necessarily source declaration order.

`ClassType::getFieldOffset(id)` returns the stored field's zero-based physical
offset in `RuntimeValue` slots. It sums the current `Type::getSize()` values of
preceding stored fields. `getFieldStorageSize()` sums all stored field sizes.
Properties contribute no slots, even when their value types are unresolved;
these queries do not invoke property callbacks. Empty and native-only field
layouts have storage size zero, while the class's reference size remains one.

Without explicit finalization, offsets and storage size are calculated on demand.
A zero-width field retains
its logical index and member-variable ID and can share an offset with another field.
Offsets require resolved sizes only for preceding stored fields; total storage
size requires all stored field sizes. Required unresolved-size errors propagate,
and arithmetic overflow raises `NomadException`. Unlike `getFieldIndex()`, the
offset query raises `NomadException` for missing or other owners'
variable IDs. `PropertyId` is not accepted by either field query.
Representable offsets, including the maximum `NomadIndex`, are
valid results rather than invalid-ID sentinels. These metadata queries do not
allocate or resize object storage; use physical offsets or complete field views
rather than assuming one slot per stored field.

`TypeManager::finalizeCompositeFieldLayout(typeId)` explicitly finalizes the stored-field
layout using an ID from the owning runtime. Invalid IDs and non-composite types
raise `NomadException`. Type descriptors remain available through const pointers;
`isFieldLayoutFinalized()` reports whether finalization succeeded. It recursively
finalizes stored inline-struct dependencies, but does not traverse class-reference
fields or accessor properties. Direct and indirect inline cycles, required
unresolved sizes, and arithmetic overflow raise `NomadException`. A failed owner
remains unfinalized and can be retried after its metadata is corrected;
successfully finalized dependencies remain finalized.

After finalization, `getFieldStorageSize()` returns the cached total. Empty
layouts finalize successfully with size zero. Field offsets remain available
through the existing queries, and a class's reference size remains one.
`getLayoutSize()` and `getFieldLayouts()` provide `noexcept` runtime views of
the total slot count and each stored field's type, offset, and width. They
require a finalized layout; calling either before successful finalization
terminates the process. Empty stored fields are included with width zero;
properties are excluded. The views remain valid for the descriptor's
lifetime, including repeated finalization and later native-member registration.
Repeated finalization is a no-op. New stored-field registrations are logged and
rejected after finalization; redeclaring an existing field with the same name and
type retains its ID. Properties, methods, constructors, initializer flags,
and stored field values may still change without altering the layout.
Finalization is explicit: ordinary compilation does not automatically finalize
existing class layouts.

Compiled code and the interpreter can read and assign stored variables on
host-provided, initialized `ScriptObject` instances, as well as instances created
with `new`. Script construction runs field initialization before the selected
source `init` body. Classes without a source `init` have a parameterless constructor.

### Host-owned struct storage

`StructType` is declared in `<nomad/script/StructType.hpp>` and derives from
`CompositeType`, not `ClassType`. Register a closed descriptor with
`Runtime::registerStruct(name, documentation = {})`, add stored fields with
`runtime.getTypeManager().registerScriptStructVariable(ownerId, name, valueType)`,
then call `runtime.getTypeManager().finalizeCompositeFieldLayout(ownerId)`.
Invalid or reserved names are logged and registration returns `TypeId::INVALID`.
Use `Type::asStructType()` to inspect its category.

`getSize()` and `needsFree()` require a finalized layout; otherwise they throw
`NomadException`. Nested inline dependencies finalize recursively. Empty structs
occupy zero slots and remain distinct from void. Types match by descriptor
identity, not by name across runtimes.

Supply contiguous, cleared `RuntimeValue` storage for initialization or copying
into fresh storage. Initialization applies field defaults without running script
constructors. Copying preserves inline scalar values and retains references held
by string and class fields. `freeValue` releases stored fields, including nested
structs; native properties are not storage. Failed initialization or copying
releases destination resources and clears every destination slot; no caller
cleanup is needed for the failed operation. Failed copying does not preserve
the previous destination value.
Cleanup is `noexcept` and requires finalized metadata, even for an empty struct;
unfinalized struct cleanup terminates rather than throwing.
Direct copying requires disjoint source and destination, except self-copy;
use `assignValue` with disjoint scratch for overlapping replacement.

Zero-slot lifecycle operations accept null pointers and access no slots.
Formatting currently returns the type name without inspecting its fields.

`Type::toString(const RuntimeValue* value, NomadString& text)` and the
string-returning overload borrow the actual complete value storage:
`getSize()` contiguous slots, with `nullptr` permitted only for a zero-sized
value. For scalars/references, pass the address of their slot; for structs,
pass the beginning of their complete storage. Do not pass a default value or
copy just the first slot of a struct. The caller must keep storage and referenced
objects alive throughout conversion. Conversion does not consume ownership.

Format evaluation releases owned dynamic-getter results even if the getter or
conversion throws. Borrowed context variables and frame storage remain owned
by their source.

Custom type overrides must use the pointer signature rather than the previous
`const RuntimeValue&` signature. Existing class/struct defaults still print
the type name, but value-dependent overrides can inspect every slot. Rebuild
custom native types/modules against the updated headers.

Compiled source and the interpreter support construction, field access,
assignment, arguments/results, methods, and captures for registered structs.
Struct values use complete slot storage, not `NomadObject` boxes. Use
`Interpreter::construct`, `runFunction`, and typed method APIs for host calls;
they return owned `InterpreterValue` results and accept arguments in logical
parameter order. See [struct construction and calls](#struct-construction-calls-and-frame-inspection).

Single-register struct emission remains invalid, including for one-slot and
empty structs. Do not pass complete struct values through single-slot object,
constant, or raw argument APIs. Struct-valued native properties require
[method-backed accessors](#method-backed-native-properties), not scalar property
callbacks. Compiler type arguments containing structs and built-in struct
equality remain unsupported; compare fields explicitly. Calls execute synchronously.

### Borrowed VM storage

`VirtualMachine::getLocalStorage(offset, count)`, `getParameterStorage(offset, count)`,
and `getEnclosingParameterStorage(offset, count)` return contiguous borrowed slot
views. Each has mutable and const overloads. Offsets and counts are physical,
not logical variable or parameter IDs. Views must not outlive their owning frame;
the VM stack does not relocate during calls.

Local offsets start at the active script frame's variable base. Parameter offsets
count slots from the parameter anchor toward lower addresses; a block of width
`count` starts at `anchor - offset - (count - 1)` and its fields run in increasing
address order. Enclosing-parameter views use the script frame's anchor even during
a native call. Empty requests return empty views without address arithmetic.
These are trusted accessors: nonempty requests require a valid active frame and
offsets/counts belonging to the intended value within reserved live storage.
The compiler supplies valid physical ranges for compiled code; hosts must obey
the same contract. Invalid nonempty ranges violate the API contract and are not
reported as VM faults. Stack allocation, reservation, and frame-entry operations
retain their capacity checks.

These low-level APIs do not initialize, copy, or release values. Direct writes
must obey the type's ownership contracts. Existing scalar accessors, argument
APIs remain scalar/reference-only; these views alone do not initialize or invoke
aggregate calls. Use typed invocation APIs for complete struct values.

### Script object storage

`ScriptObject` (include `<nomad/script/ScriptObject.hpp>`) provides fixed
instance storage for stored variables. Construct it with a `const ClassType*`
whose field layout has been resolved. The runtime and its type descriptors must
outlive the object. Properties do not occupy storage slots.

For ready-to-use instances, use `Interpreter::construct` or a generated factory;
they run normal Nomad field initialization and the selected constructor.
Nomad fields can hold native objects through their registered types and ordinary
reference ownership. Native objects use the existing foreign-constructor bindings.

### Stored field access and initialization

Direct allocation snapshots each stored field's type, physical offset, and size.
Inline struct layouts must be finalized before allocation; allocation does not
freeze an enclosing open class. Each instance's storage remains fixed if fields
are later added to that class. Properties have no stored-field index.
`getFieldCount()` counts logical stored fields, not physical slots.
`getField(index)` and `setField(index, value)` use logical stored-field indices
and support only single-slot, non-struct fields. Their physical offsets may
differ from their indices when an earlier field is a struct.

Compiled single-slot scalar/reference stored-variable access uses specialized
opcodes with full-width physical offsets. The compiler selects stored versus
native access and the field's ownership behavior; execution does not resolve
member-variable IDs, field indices, declared types, or stored-field widths.
Reference writes copy/retain the result before releasing the previous field;
the result remains owned by the caller. Self-assignment preserves ownership.
Explicit initializers, inferred defaults, constructor writes, and ordinary
field reads/assignments use the same compiler selection path.

`NomadObject::asScriptObject()` returns a borrowed `ScriptObject` pointer, or
`nullptr` for objects without script field storage. Mutable and const overloads
preserve the object's identity and do not retain references.
Native objects supplying this storage support scalar and struct fields in both
compiled code and the interpreter, including nested struct mutation.

The VM checks that the receiver supplies script storage through this query and
that the offset fits its allocated storage. Missing receivers and objects
without script storage still fault. These facts are not established by the
compiler for all host/native receivers or instances allocated before an open
class gained fields. `getStorageSize()` reports actual allocated slots;
`getStorageValue(offset)` is a trusted unchecked physical-slot API.
Native accessors and checked host/interpreter property APIs retain their existing
behavior. Stored struct fields use complete typed storage, with nested
scalar/reference access and staged whole-field replacement.

The specialized opcode names use stored-property terminology:
`op_stored_property_load_r`, `op_object_stored_property_load_r`,
`op_stored_property_set`, and `op_object_stored_property_set`.
`VirtualMachine::getStoredProperty(offset)` accesses the physical slot on the
intermediate-register receiver with the receiver/capacity guards described above.

Use `getFieldStorage(index)` for a borrowed contiguous view of a stored field,
including an inline struct. The const overload returns read-only slots; the
mutable overload permits direct mutation. The object must remain alive throughout
the borrow. Empty structs return empty views and still have distinct logical
field indices. Native accessor results are not field-storage views.
`setFieldStorage(index, source, scratch)` copies exactly one field's slots using
its type's assignment operation. Source width must match the field size. Supply
at least `Type::getAssignmentScratchSize()` cleared scratch slots, disjoint from
source and destination, when required. Source and destination may alias or
overlap; assignment stages the copy before releasing the destination. Invalid
indices, scalar access to structs, incorrect source widths, and insufficient
scratch storage throw `NomadException`. Direct view writes must follow the type's
ownership and lifecycle contracts; use the assignment API to replace owned values.

Direct allocation zeroes storage without running
type defaults or field initializer expressions. To create a ready-to-use script
instance from the host, use `VirtualMachine::createScriptObject()` with a compiled
constructor. Every generated constructor calls the class's `$init` before its
source body. `$init` evaluates explicit field initializers in source order, then
initializes the remaining fields with their declared type's default value.
Explicitly initialized fields do not receive an additional default
initialization. Field initializer expressions cannot use or capture `this`;
bare names resolve normally outside the class fields. Object-valued initializer
expressions run separately for each instance.
The type stores its fully qualified initializer name, available through
`ClassType::getInitializerName()` (for example, `game.Point$init`).

Compile the class and complete field discovery before allocating the object.
Initialize script-level hub variables with `initializeScripts()` first when
required. Creation APIs trust the compiler to provide a valid constructor ID,
the correct native/script and object/struct entry point, a fully compiled body,
and the selected signature's stack arguments. Direct host callers must satisfy
the same preconditions. If a field initializer fails, later initializers
and the source constructor body do not run, and no instance is returned.
Destruction releases owned field values, including values stored in a partially
populated object.

`VirtualMachine::getThis()` exposes the active script or native member receiver
as a borrowed pointer. Nested calls restore the enclosing receiver. Free script
functions and native function/constructor callbacks do not inherit a caller's
receiver; `getThis()` raises an error in those calls. Closures and format
expressions retain their explicitly captured `this`.

Object-method receiver binding rejects null values, including null results from
native functions. The low-level receiver-copy APIs `copyThisToResult()` and
`copyThisToIntermediate()` require an already-bound object receiver and retain
one reference in the destination register. They do not validate the receiver.
Host-facing `getThis()`, receiver lookup, and native property access retain their
missing-receiver checks.

Native and script calls pass arguments by copy. Reassigning a parameter does not
reassign the caller's variable; object values retain normal reference semantics.
Host arguments remain borrowed, and invocation copies are released on ordinary
completion.

Constructor arguments are evaluated using the enclosing receiver before the
new instance becomes active. Script construction produces an instance of the
declared class. A native factory may produce a different registered type.
A native factory returning null raises `VirtualMachineException`.

`VirtualMachine::createNativeObject(constructorId)` invokes a native factory.
`createScriptObject(constructorId)` allocates a script object and executes its
compiled initializer and constructor body. Both consume prepared stack arguments,
not an argument container. The returned object owns one reference, which the
caller must release.

Push owned argument copies right-to-left. Within each struct argument, push its
physical slots in increasing order. After the call, the caller releases the
current argument values and pops their slots; a script constructor can reassign
its copied parameters. These APIs do not release or pop the caller's arguments.
They preserve existing result and intermediate values and restore the active
receiver and call frame, including on exceptions and native-callback reentry.
The compiler emits dedicated native/script object creation opcodes; each selects
its entry point without native/script dispatch.

`createNativeStruct(destination, constructorId)` and
`createScriptStruct(destination, constructorId)` initialize fresh, correctly sized
`RuntimeValue*` storage. They do not allocate a struct or release a previous value.
For nonempty structs, push the borrowed destination pointer before the explicit
arguments; pop it after argument cleanup. Empty structs omit the pointer and can
pass `nullptr`, but still execute initialization and constructor side effects.
Destinations may be on the fixed VM stack or in caller-owned heap storage.
The caller owns their field values and eventually calls the struct type's
`freeValue`. Assignment must stage creation before replacing a live destination.

Registered field initializers run before native or script struct
constructor bodies. They evaluate explicit variable initializers in order and
default-initialize remaining variables. Without a registered field initializer,
creation supplies ordinary type defaults before the constructor body.
Copying a nested struct does not execute its constructor.

The low-level VM creation entry points allocate no argument or bookkeeping storage.
Native factories and script objects allocate their actual object storage;
initializer and constructor code can itself allocate values. Struct lifecycle
operations traverse stored variables without allocating temporary catalogs.
Interpreter construction evaluates arguments right-to-left, copies complete
argument values, and keeps destination storage alive through initialization and
the constructor body.

Script and struct constructor callables have a `void` return type;
`Constructor::getConstructedType()` reports the produced value type, including
native object factories whose produced class differs from their owner.
Failed script object creation releases its instance. Failed struct creation can
leave partially initialized fields; direct callers must release them.
VM faults are fatal to execution: stop execution and do not resume or reuse the
faulted VM. Fault recovery and complete release of nested frames, temporary
arguments, or instances are not supported yet. Class
initialization and constructor bodies execute synchronously. Compile and initialize
required script-level hub variables before using this lower-level VM API.

Native factories that allocate `ScriptObject` storage must explicitly supply
any required field values. Direct allocation does not run a defaults-only pass.
The low-level `allocateScriptObject(typeId)` operation only allocates raw storage
and binds it as `this`; it does not invoke a constructor.

`getClassType()` and `getFieldCount()` describe the instance. `getField(index)`
returns a borrowed const value; `setField(index, value)` copies a value of the
field's declared type, retaining object references and releasing the previous
value. Callers must supply the correct value type. Both use owner-local
`NomadIndex` slots, not `MemberVariableId` or `PropertyId` values. Out-of-range slots throw
`NomadException`. Raw storage is accessible immediately; the compiler ensures
that script construction populates every field before the source constructor
body runs. A raw null string slot is not an initialized empty string.

Each instance owns its values; aliases to the same object share those values.
Instances never resize when type metadata changes. Finish field discovery
before creating instances. This API does not attach fields to native objects.
Reference cycles are not collected.

`VirtualMachine::getVariable(id, receiver, result)` and
`setVariable(id, receiver, value)` access a stored class variable using its
`MemberVariableId`. The receiver must supply initialized `ScriptObject` storage
for that variable's owner. Null receivers, missing storage, mismatched owners,
and invalid IDs raise errors. Reads copy an owned result; release object-valued
results through the variable's value type. Writes retain a copy without consuming
the caller's value. Pass empty result storage, or a live value of the same return
type, to a raw getter.

`getNativeProperty`/`setNativeProperty` instead take `PropertyId` and invoke raw
native accessor callbacks. They do not accept script or method-backed properties.
Use typed receiver `getMemberValue`/`setMemberValue` operations for those accessors
and for complete struct-valued fields/results. Raw native getter callbacks
require cleared result storage.

### Native property creation

`Runtime::registerNativeClassProperty(TypeId id, NativePropertyDefinition definition)` registers
a native property and returns its `PropertyId`. The owner ID must identify a
class type in that runtime. `definition.valueType` takes a `const Type*` from the
same runtime, or a placeholder obtained from its configured compiler's
`deferType(reference)`. The resolved value type must be public and non-void.
Host registration is permitted on both open and closed types.
Include `<nomad/script/NativeMember.hpp>` for `NativePropertyDefinition`.
Properties require class owners; struct owner IDs are rejected. Struct-valued
properties can use registered native accessor methods, described below.

Provide a getter, a setter, or both. A getter-only property is read-only; a
setter-only property is write-only. The runtime owns the registered name,
documentation, and callbacks. Captured references must remain valid whenever
the callbacks are invoked.

For an already registered class type identified by `typeId`:

```cpp
const auto propertyId = runtime.registerNativeClassProperty(typeId, {
    .valueType = runtime.getIntegerType(),
    .name = "answer",
    .getter = [](nomad::VirtualMachine*, nomad::RuntimeValue& value) {
        value.setIntegerValue(42);
    },
    .setter = {},
    .documentation = "The answer."
});
if (propertyId.isInvalid()) {
    throw nomad::NomadException("Failed to register answer property");
}
```

Invalid IDs, non-class owners, invalid value types, missing callbacks,
and conflicting members are logged and return `PropertyId::INVALID` without
registering a property. Duplicate native properties are rejected even if their
definitions match. Use the existing property and native member lookup APIs to
retrieve the registered metadata.

Registration adds the property to Runtime's shared native-member indexes without
running callbacks or adding stored-field slots. It remains permitted after
class field layout finalization. Runtime retains property lookup and deferred
type-resolution APIs.

#### Method-backed native properties

Instead of callbacks, supply `getterMethodId`, `setterMethodId`, or both in
`NativePropertyDefinition`. Register those methods first using ordinary native
method APIs. The getter must belong to the property's exact owner, take no
arguments, and return the property's value type. The setter must belong to the
same owner, take one argument of that type, and return `void`. The value type
must already be resolved and registered; deferred types retain the callback-only
registration path. Do not mix callbacks and method IDs on one property.
Invalid methods, owners, or signatures are logged and rejected without
publishing the property or executing a callback.

```cpp
const auto propertyId = runtime.registerNativeClassProperty(ownerTypeId, {
    .valueType = pointType,
    .name = "point",
    .documentation = "A point snapshot.",
    .getterMethodId = getPointMethodId,
    .setterMethodId = setPointMethodId
});
```

Method-backed properties add no stored-field slots. Metadata snapshots expose
their method IDs; `getFn` and `setFn` remain empty for this form. A getter-only
property is read-only, and a setter-only property is write-only. Scalar,
reference, struct, and empty-struct values use the existing typed method-call
contracts, including independent struct arguments/results and synchronous
aggregate calls.

`Property::hasGetterMethod()` and `hasSetterMethod()` report whether the
corresponding accessor is a method, for both script and native properties.
Use `getGetterMethodId()` or `getSetterMethodId()` to retrieve its callable ID.
Callback-only native accessors report `false` for these queries; use
`NativeProperty::hasGetterCallback()` and `hasSetterCallback()` to inspect
their callbacks.

Use `InterpreterObjectReceiver::getMemberValue`/`setMemberValue`, context receiver
setters, or interpreted source after registering the methods. Getters produce
owned snapshots. Whole-property assignment invokes the setter after evaluating
the RHS. Setting a field or calling a mutating method through a getter result
changes only the temporary snapshot; it does not invoke the setter automatically.
This remains allowed for getter-only properties. Contained class references
retain their ordinary shared reference semantics. To persist a field update,
read the snapshot, produce a replacement, and assign the complete property.

Failures propagate as exceptions to typed host callers and as diagnostics from
interpreter source execution. Argument/result cleanup still occurs, but accessor side effects,
including setter changes before an exception, are not rolled back.
Compiled source supports method-backed reads and whole-property writes using
ordinary native method calls. Getter results can initialize locals/fields, serve
as copied arguments, be discarded, or provide temporary-rooted field access.
A direct `return owner.point` can forward a struct getter into the caller's
return storage without an intermediate return local/copy. Whole-struct writes
stage the RHS before invoking the setter with an independent argument copy.
The receiver is evaluated and retained before the RHS; replacing its original
variable during the RHS does not redirect the setter. Empty getters/setters
still execute without value slots. Getter-only temporary mutation remains
allowed without automatic writeback.

`Compiler::addObjectSetterCall(methodId, caller, receiver, value, stagingId)`
emits a resolved one-value, void class-method call. `receiver` and `value` are
resolved expressions matching the method signature and physical parameter
storage. Struct values require a same-type reserved staging local disjoint from
the source; scalar/reference values need no staging ID. The emitter retains the
receiver across RHS evaluation, releases copied argument storage after the call,
and restores the enclosing object receiver.

The VM's raw property APIs still reject method-backed properties; use typed
receiver APIs or compiled source instead. Existing scalar callback properties
are unchanged. Compiled fatal-fault recovery and failure-path cleanup remain
unsupported.

For low-level integration, `Runtime::canRegisterNativeMember` checks registered
class ownership, collisions, and shared native-member parameter signatures,
returning an error description on failure. `Runtime::catalogNativeProperty(id)`
indexes an already registered native property; invalid IDs, stored variables,
duplicate indexing, and incompatible signatures throw `NomadException`.
Ordinary host code should use the manager registration API instead.

Deferred properties receive their permanent `PropertyId` immediately. Compilation
resolves their value types before parsing script bodies, in both analysis and
executable modes. Missing or invalid types fail compilation. Native property
callbacks cannot run until type resolution completes; registration and analysis
do not invoke them. Metadata remains available while the type is unresolved.
Callbacks obtained from unresolved metadata require the owning runtime to
remain alive, including after the type has resolved.
The runtime must outlive the compiler, and unresolved placeholders must not be
used after their owning compiler is destroyed.

### Native method creation

`Runtime::registerNativeClassMethod(TypeId id, NativeMethodDefinition definition)` registers a
native method and returns its `CallableId`. The owner ID must identify an object
type. Parameter and return-type IDs are resolved in the same runtime; IDs are
runtime-local and must not be transferred between runtimes.

`registerNativeStructMethod(id, definition)` provides the corresponding
registration for struct owners. The class and struct entry points reject the
other owner category. Both publish methods in the same callable and native-member catalogs.
Struct callbacks use the borrowed storage ABI above, not `getThis()`.

Each `ParameterDefinition` supplies its type ID, name, and documentation.
Parameters must have nonempty names and non-void types. Compiler-supplied
parameter types retain their existing calling conventions. The return type may
be `void`, but otherwise must be public. The callback must be nonempty.

```cpp
const auto methodId = runtime.registerNativeClassMethod(typeId, {
    .name = "move",
    .parameters = {{runtime.getTypeId("float"), "distance", "Distance to move."}},
    .returnTypeId = runtime.getTypeId("void"),
    .function = [](nomad::VirtualMachine* vm) {
        vm->getThisAs<MyObject>()->move(vm->getFloatParameter(0));
    },
    .documentation = "Moves this instance."
});
if (methodId.isInvalid()) {
    throw nomad::NomadException("Failed to register move method");
}
```

The runtime owns the registered names, documentation, parameter list, and callback.
Captured references must remain valid whenever the callback is invoked.
Host registration is permitted on both open and closed types.
Invalid definitions and conflicting members are logged and return
`CallableId::INVALID` without registering a method.
Existing member-name and overload rules apply.
Use `getNativeMethod(id)`, `getMethod(id)`, or the member lookup APIs to retrieve
the registered method.

### Callable access

Use `getCallable(id)` to retrieve a callable, or `getFunction(id)`,
`getMethod(id)`, and `getConstructor(id)` to retrieve a callable of a specific
category. Category getters return `nullptr` for invalid IDs or a different
category. Function, method, and constructor IDs are accepted by the callable
accessors.

Each category offers conversions to its implementation: `asNativeFunction()` /
`asScriptFunction()`, `asNativeMethod()` / `asScriptMethod()`, and
`asNativeConstructor()` / `asScriptConstructor()`. They return the same object
with its specialized type, or `nullptr` when the implementation does not match.
Script methods and script constructors are available on compiled classes.

`Callable::getDoc()` returns the callable description, `getReturnDoc()` returns
its return description, and `getParameters()[index].doc` contains parameter
help. Source `##` documentation populates these fields for ordinary and foreign
callables and is preserved when a foreign function template is specialized.
The API reference, editor hover, and signature help retain Markdown formatting.

Hosts can replace this metadata with
`Runtime::setCallableDocumentation(id, description, parameterDescriptions, returnDescription)`.
Parameter descriptions must be in declaration order and match the parameter
count. Invalid IDs or mismatched counts throw `NomadException` without changing
the documentation. `Callable::setDocumentation` provides the same operation on
a mutable callable.

All callable categories expose consistent naming metadata:

| Getter | Example |
| --- | --- |
| `getShortName()` | `clamp` |
| `getQualifiedName()` | `math.clamp` |
| `getFullName()` | `math$math.clamp` |

Methods include their declaring type, such as `Entity.move`. Constructors
use `init`, such as `Entity.init`. Compiler-generated accessors and
initializers retain their reserved `$` names within the declaring scope.
`CompositeType::getInitializerName()` returns the owner-local `$init` name.

Source-declared foreign callables use their Nomad declaration's filename, not
the C++ implementation location. Binding or replacing a foreign implementation
does not change these names. C++-only callables use
`cpp:<filename>$<registration-function>$<QualifiedName>`, for example
`cpp:SystemFunctions$registerConversions$toFloat`. Native registration captures
its caller's existing `Location`; free-function, method, constructor, and iterable
registration APIs accept an optional explicit `Location`. Template arguments
and generated lambda names are not part of the registration-function component.
`Location` is available from `<nomad/Location.hpp>` without logging headers.
Its `function` field retains the compiler signature for logging;
`getFunctionName()` returns the logical function name for MSVC and GCC signatures.
Anonymous programmatic sources use `<anonymous>`; C++ global initializers use
`<global>` for the registration-function component.

The filename component omits the extension. When a source snapshot has a backing
file, that file supplies its filename and normalized identity rather than the
snapshot's diagnostic label. `getSourceIdentity()` retains that complete identity.
Basenames and full names need not be unique: overloads share names, and unrelated
files can have the same basename. Use the callable ID and signature to identify
an overload; file-private visibility still follows the complete source identity.

These queries also exist on `ScriptCallableBase`. Names are prepared during
registration/compilation; they add no name lookup or allocation to VM dispatch.
The former callable `getName()` is removed. Use `getShortName()` for owner-local
method lookup and `getQualifiedName()` for free-function names and display.
`Runtime::getFunctionLookupKey(id)` returns the registration index key when
inspecting file-private functions or generated hub accessors. It accepts only
registered free-function IDs and throws `NomadException` otherwise. These keys
are not additional callable names and need not equal a qualified name.

`Callable::getParameterOffset(parameterId)` returns the physical stack-slot
offset of a logical parameter, measured from the first parameter.
`getParameterStorageSize()` returns the total parameter slot count, or zero for
an empty parameter list. Both queries are also available through
`ScriptCallableBase`. They use current metadata, include captures already
appended to the parameter list, and exclude receivers, saved call frames, and
return destinations. They do not change logical positions, parameter counts,
VM parameter access, or the calling convention.

`Type::getParameterStackValueCount()` returns a `NomadIndex` for the fixed
contribution of one parameter value. Its default uses the live `getSize()`;
zero means no slots. Callback references occupy one slot.
Rebuild C++ descriptors and consumers after updating this virtual interface.

`Parameter::getStackValueCount()` is a signature-only width query.
Compiler-supplied source parameters occupy their usual single slot.

Use `Callable::getCallStorageLayout(argumentSlotCount)` with the actual
argument-slot total to place hidden receiver/result pointers. Compiler argument
lists count concrete argument nodes; InterpreterCallFrame counts supplied
argument storage and capture spans. Call-site totals are checked for overflow.
Raw VM host calls still require complete scalar/reference arguments.

Missing/deferred parameter sizes, slot-count overflow, and invalid or out-of-range
parameter positions also produce `NomadException`. Offset queries require only
the preceding widths; total-size queries require every width.

`getScriptCallables(callables)` lists all script functions, methods, and
constructors, including nested callbacks and generated class initializers.
`getScriptCallableAtLine(sourceName, line)` finds the innermost matching script
callable using one-based, inclusive source ranges. It works after parsing even
when compilation reports an error. Unknown source ranges do not match.
`getScriptCallableAtInstructionIndex(index)` finds the compiled callable containing
an instruction or operand; its end address is excluded.
`getScriptCallableByStartAddress(address)` requires an exact compiled start
address. These lookups return `nullptr` when no callable matches.
Function-only ID lookups and enumeration still exclude methods and constructors.
`getScriptFunctionCount()` counts registered script functions, excluding native
functions, methods, and constructors. `getScriptFunctionName(id)` returns their
qualified name, or an empty optional for an invalid ID or a different callable category.
`getScriptFunctions` clears the supplied vector and lists registered script functions
in catalog order. Mutable runtimes accept `std::vector<ScriptFunction*>`;
const runtimes accept `std::vector<const ScriptFunction*>`. Both views borrow
the same descriptors and exclude native functions, methods, and constructors.
The former `getFunctionAtInstructionIndex` and `VirtualMachine::getCurrentScript`
APIs are removed. Use general script-callable navigation and
`VirtualMachine::getCurrentCallable` for current frame metadata. It returns the
borrowed callable of the active script frame, or `nullptr` without a script frame.
Native calls retain the enclosing script identity, and nested script calls and
state restoration select their respective frames. Changing the instruction
pointer alone does not change this identity; use Runtime's instruction-range
queries for address-based navigation. If a function-only view is needed, pass
the resolved callable's ID to `getScriptFunction`.

Include `<nomad/script/InstructionDump.hpp>` and use
`dumpInstructions(runtime, output)` to include every compiled script callable.
`dumpInstructions(runtime, callable, output)` takes a script-callable reference
and dumps just that callable. These free functions inspect existing compiled code;
they do not compile or execute scripts. The runtime exposes the data but does
not own instruction formatting.
Methods are qualified by their declaring type, and constructor and method call
targets are identified by name and callable ID.

Use `resolveFunction(name, argumentTypes)`, `resolveMethod(receiverType, name,
argumentTypes)`, or `resolveConstructor(ownerType, argumentTypes)` to select an
overload. Inspect the `ResolveResult` before retrieving the selected callable.
Method and constructor resolution accept class or struct owners.
The `resolveMethod(const CompositeType&, name, argumentTypes)` overload resolves
the descriptor's own members directly. The `const Type*` overload uses its
source-facing composite view, which may be shared metadata for callable values.
Only declarations published in that Runtime's callable table are candidates;
owner-local unpublished declarations and descriptors from other runtimes are
excluded, even when their numeric IDs collide.
The selected ID or pointer can be retained without repeating name resolution.
For an explicit candidate list, `resolveCallables(candidateIds, arguments)`
accepts `OverloadArgument` descriptors containing known types, a `pending` flag,
and an optional known callback parameter count. Set `pending` for an argument
whose type is still unresolved. A null type without that flag does not
distinguish overloads; a known callback count still constrains callback arity.
Exact matches outrank compatible matches, and candidate order does not break
ties.

On success, `ResolveResult::id` identifies the selected callable. A compatible
candidate with pending argument types returns `UnresolvedArguments` without
selecting an ID. `argumentTypes` contains the known input types, with null
entries where a type was not supplied. The former layout resolver and
callable/layout result metadata are removed.

Include `<nomad/compiler/CompilerDiagnostic.hpp>` and call the free function
`nomad::describeResolveFailure(name, result)` to format a resolution failure.
It returns an empty string for a resolved result. The former
`Runtime::describeResolveFailure` method is removed; resolution still returns
the same structured `ResolveResult`.

Direct Nomad calls select function overloads by the count and types of written
arguments, independently of their implementation. Compiler-supplied source
parameters are omitted during selection and supplied for the selected signature.
Their number and placement may differ between overloads. Return types and
compiler-supplied parameters do not distinguish otherwise identical visible
signatures.
Host resolution and direct C++ invocations still use the full physical parameter
list, including source parameters.
Native and script-defined free functions, including hub members, can share
overload sets. Selection does not depend on the implementation kind.
Native and script functions use the same call syntax in expressions and
statements. Overloads may mix void and value returns. A statement discards any
returned value; a value context rejects a selected void overload without falling
back to another signature.

Source declarations and Runtime native function, hub-function, class/struct
method, and constructor registrations require callback parameters to form a
contiguous final block. Source method overloads and all constructor overloads on
the same owner must also have identical callback tails: presence, count, and
types in the same order. Ordinary value prefixes may differ. Native method
overload restrictions are unchanged; these checks do not compare unrelated
owners' methods.

Known invalid native registrations are logged and return `CallableId::INVALID`
before publishing the callable. Functions using compiler-owned deferred types
are checked after resolution; a callback-order failure leaves the signature
uncallable and produces a compilation diagnostic or explicit completion error.
Include `<nomad/compiler/CallableValidation.hpp>` and use
`nomad::validateCallbackParameterOrder(parameters, error)` or
`nomad::validateCallbackOverload(existing, parameters, error)` to check
declared signatures before registration. These free functions replace the
former Runtime methods and do not require an active Compiler. They return false
and describe the rejection in `error`; exclude hidden captures from the declared
parameter view.
`nomad::haveSameParameterTypes(first, second)` compares parameter counts and
exact type identities, ignoring parameter names and documentation.

Functions, methods, and constructors share the `CallableId` type. Callable IDs
do not implicitly convert to integers or other ID categories.
`getCallableCount()` counts all registered functions, methods, and constructors,
both native and script.
`functionExists(name)` tests for a registered free function, native or script.
`getFunctionId(name)` returns the first free-function overload as a `CallableId`,
or `CallableId::INVALID` when absent. It does not select an overload.
`getScriptFunctionId(name)` and `getNativeFunctionId(name)` return the first
overload in the corresponding source category, or `CallableId::INVALID` when
that category is absent. Neither selects an overload by signature.
`getFunctionIds(name, ids)` replaces the supplied vector with all free-function
overload IDs in registration order. `getFunctionOverloadCount(name)` returns
their count. These name queries do not log and exclude methods and constructors,
including members with the same name as a free function.
Use `getCallable(id)` for any-category lookup by an existing ID; it returns a
borrowed descriptor or `nullptr` for an invalid ID.

`registerScriptFunction(name, path, source)` retains unique-name registration for
hosts that populate a script's parameters later. The overload taking an explicit
`std::vector<Parameter>` registers a source declaration's header and permits
same-name signatures. Parameter-signature conflicts are checked during compilation.
`Compiler::createFunction` accepts an ordinary parameter vector; an omitted or
empty vector supplies no initial parameters. Source-file entry registration still
reports name collisions immediately.
Include `<nomad/compiler/CallableValidation.hpp>` and use
`nomad::validateFunctionOverload(runtime, id, error)` to check a registered free
function's parameter signature against its scope's other signatures. An invalid
or non-function ID throws `NomadException`.
`nomad::canOverloadCallable(runtime, name, parameters, error, excludedId)` checks
whether a proposed signature can join a free-function overload set. Pass the
Runtime lookup key; the optional `excludedId` omits an already registered
signature. Both functions borrow a const Runtime, return false with a rejection
description in `error`, and neither log nor register or complete callables.
They replace the former Runtime methods and do not require an active Compiler.

`Runtime::registerNativeClassProperty` returns a `PropertyId`;
`Runtime::registerNativeClassMethod` and `registerNativeStructMethod` return
the method's `CallableId`. Their failure results are `PropertyId::INVALID` and
`CallableId::INVALID`, respectively.
`getNativeMemberId(ownerType, name)` returns `std::optional<MemberReference>`.
It returns the first native member matching that owner and name without selecting
an overload. If the name is absent or no native member belongs to that owner,
the result is empty without logging. Unwrap a successful result to inspect the member's
`std::variant<MemberVariableId, PropertyId, CallableId>` ID category.
Member enumeration and overload APIs use `std::vector<MemberReference>`.
`getMemberType(member)` returns `MemberType::Property`, `MemberType::Method`,
or `MemberType::Unknown` for an invalid reference.
Use `std::get_if` to inspect a reference's ID category.
Lookup and enumeration include foreign class properties backed by native
accessors. Use `getProperty(propertyId)` to inspect their metadata and getter
and setter callable IDs.
`getNativePropertyInfo(member)` returns `std::optional<NativePropertyInfo>`,
empty when the reference is invalid or is not a property registered through
the native-property API. Foreign accessor-backed properties do not expose
this native-property registration metadata.
`getNativeMemberMethod(member)` returns a native method or `nullptr`.
`getNativeMethod(callableId)` accepts the same ID returned by method registration.
Include `<nomad/script/Member.hpp>` for member references and `MemberType`; native property callbacks
and indexer definitions are available in `<nomad/script/NativeMember.hpp>`.

Use `getNativeFunction(id)` or `getScriptFunction(id)` for implementation-specific
access. These return `nullptr` for the wrong implementation kind. A const runtime
returns a `const ScriptFunction*`; a mutable runtime also permits script
parameter and inferred return-type updates. Registering additional APIs does not
change the selected targets of already resolved function, method, or constructor
calls.

Signatures expose `Parameter` entries through `getParameters()`. Script
parameters added with `addParameter(name, type, doc)` require a documentation
string; pass an empty string when no description is available. Descriptions are
available through each parameter's `doc` field.
Script source text is available through `getSourceCode()`; `getSource()` identifies whether
the callable is native or script-backed. Function-only enumeration and
source/bytecode lookups continue to exclude methods and constructors.

`getScriptCallable(id)` returns the shared script compilation interface for a
script function, method, or constructor, and `nullptr` for native or invalid IDs.
Const runtimes return a const interface. `Callable::asScriptCallable()` provides
the same view from a descriptor. Method and constructor descriptors remain owned
by their declaring composite type; they are not returned by `getFunction(id)` or
`getScriptFunction(id)`.

`ScriptCallableBase::hasCompiledBody()` reports whether both instruction-range
endpoints are set and the range is nonempty. It does not report overall
compilation success or script initialization readiness. Typed host calls and
raw closure invocation reject an unset endpoint or empty/reversed body range
before execution.

Include `<nomad/script/Callable.hpp>` for common callable metadata,
`<nomad/script/NativeCallable.hpp>` for native implementations, and
`<nomad/script/ScriptCallable.hpp>` for script functions, methods, constructors, and
the shared implementation template. The common compilation interface is in
`<nomad/script/ScriptCallableBase.hpp>`. No receiver parameter is synthesized by
the callable constructors.

`Runtime::registerScriptClassMethod(typeId, name, parameters, path, source)` and
`registerScriptClassConstructor(typeId, parameters, path, source)` publish script
signatures on a runtime-owned class type. They return an invalid ID and log an
error for an invalid owner, unsupported parameter types, or duplicate signatures.
These registration APIs associate members with their receiver type without adding
an implicit local or a receiver to the explicit parameter list. A parameter named
`this` is invalid. The supplied
source is retained for compiler diagnostics; registration alone does not parse,
compile, or enable invocation of the member.

Register constructors through the runtime's explicit class/struct APIs.
Callable IDs and category lookup APIs remain runtime-wide. Class descriptors
own their methods and constructors; returned pointers are borrowed for the
runtime's lifetime. Registration does not run native callbacks or alter stored
field layouts, and remains available after field layout finalization.
Struct owner IDs are rejected by these class APIs.

`Runtime::registerScriptStructMethod(typeId, name, parameters, path, source)`
registers the corresponding struct-method signature. Class owner IDs are rejected.
`registerScriptStructConstructor(typeId, parameters, path, source)` provides the
corresponding struct-constructor registration.
Register script methods through the runtime's explicit owner-category API. Struct descriptors
own their methods under the same runtime-lifetime contract. Registration alone
still does not parse or compile the retained source; embedding code must supply
the method body through the existing compiler integration APIs.

Include `<nomad/script/NativeMember.hpp>` for `ParameterDefinition`,
`NativeMethodDefinition`, and `NativeConstructorDefinition`.
For low-level integration, `Runtime::catalogNativeMethod(id)` indexes an
already registered native method for member lookup. Invalid IDs, other callable
categories, duplicate indexing, and incompatible shared signatures throw
`NomadException`. Ordinary host code should use manager registration instead.

## API reference generation

Include `<nomad/script/Documentation.hpp>` to generate Markdown from a runtime's
registered APIs. `generateDocumentation(runtime, output)` writes the complete
reference, including script classes, fields, constructor overloads, and ordinary
method overloads. Nested callbacks and generated initializers are omitted.

`generateTypeDocumentation(runtime, output)` writes type descriptions and
constructors. Script classes are included even without a description. A
constructor is listed under the type it creates, which may differ from its
declaring type for native factories.

`generateMemberDocumentation(runtime, output)` writes native properties and
methods together with script fields and methods, grouped by receiver type.
Fields are read/write, and each method overload shows its parameter and return
types. `generateNativeMemberDocumentation(runtime, output)` remains native-only.

These generators do not invoke scripts or native callbacks. Native functions
with unresolved signatures can be documented using their declared type names;
generation does not resolve or enable those functions. The compiler tooling
compiles source inputs before generating their reference.

## Module configuration

Read module settings through `NomadConfiguration` rather than parsing its serialized
representation. Typed getters return an empty optional for missing fields and
throw `NomadConfigurationException` for incorrect types. Required getters also
reject missing fields. Integer and string arrays are checked element by element.
`validateSection(path)` permits an absent section but rejects an existing scalar
or array at that path.
`getKeys(path)` lists a section's immediate keys; an omitted path lists root keys,
and a missing section returns an empty list. `getSectionArray(path)` returns
independently owned configuration documents for table-array entries, distinguishes
missing arrays from empty ones, and rejects non-table elements.

Modules supply their own defaults and validate constraints such as positive
dimensions and valid resource paths. The configuration API keeps the storage
format out of module code.

Project loading, discovery, compatibility checks, and module configuration type
validation report failures through `NomadConfigurationException`. Native sink
constraints checked by logging configuration propagate their original
`NomadException` errors.

The compiler source loader reads `scripts.directories` independently of game
settings. `readScriptDirectories(configuration)` returns normalized project-relative
roots, defaulting to `scripts`; an explicit empty array disables disk discovery.
`resolveScriptPaths(configuration, projectDirectory)` resolves those roots for
`loadSourcePaths`. Script directory lists reject escaping, duplicate, and
overlapping roots. Project loading preserves script settings; the compiler source
loader validates them when requested.

The game module reads `resources.directory` (default `res`) relative to the
project root. Audio and sprite directories are relative to that resource root,
not the script roots. Selecting a different resource root does not change script
discovery. Packaging preserves script discovery when a module relocates a
directory containing scripts.

## Hubs

Call `Runtime::registerHub(name, HubMode::Opened)` or
`Runtime::registerHub(name, HubMode::Closed)` before compilation. The mode is
required. Registration returns the new `HubId`; repeated registrations return
the existing ID only when both are open. Repeated closed registrations and
mixed modes fail. Dotted names such as `"game.audio"` identify independent
namespaces and do not create or require `"game"`.
Native hub names need not follow script identifier syntax and may
use keyword names. Empty names, empty dotted segments, and conflicts with existing
values, callables, or types are logged and return `HubId::INVALID` without partially
registering the name. Script hub declarations require a tokenizer-recognized
identifier; each dotted segment must start with a letter or underscore.
Native registration does not make otherwise invalid names usable in script
declarations.

Other exceptions during member rebuilding, including allocation failures, remove
the attempted new hub and propagate unchanged. Existing hub identities and
member tables remain intact, and the same name can be retried without consuming
a hub ID. Earlier declarations and caller-owned side effects are not rolled
back; this is not a whole-runtime transaction.

Use `Runtime::isHub(name)` to test whether a hub is registered.
Include `<nomad/script/Runtime.hpp>` for `HubId` and `HubMember`, and
`<nomad/script/Hub.hpp>` to inspect hubs.
`getHubId(name)` returns a `HubId` or `HubId::INVALID`; `getHub(id)` accepts
a `HubId` and returns a borrowed `const Hub*`, or `nullptr` for an invalid or
unregistered ID. IDs belong to the runtime that issued them and are not
interchangeable with callable or other ID categories. A hub exposes its
qualified name, `getMode()`, and locally named members. Hubs have no parent or
child namespace members. Function members refer
to registered callables; types and events refer to their registered definitions.
Hub pointers remain valid when more hubs are registered.

`Hub::getDocumentation()` returns the Markdown from the hub's documented source
declaration. Undocumented open-hub extensions preserve it. A `##` block on a
second declaration is a compile-time error even if the text is identical;
ordinary `#` comments remain unrestricted. Classes remain single-declaration,
including open classes, so duplicate documented class declarations are errors
as well. The API reference and namespace hover/completion display hub descriptions.

### Native hub singletons

`Runtime::registerHub(std::unique_ptr<Hub>)` transfers ownership of a concrete
hub instance to the Runtime. Each Runtime has its own instance and member
storage. Register before compiling source that reopens the hub. The instance
overload rejects replacement of an existing hub; rejected instances are
destroyed. `getMutableHub(id)` returns a borrowed `Hub*`, or `nullptr` for an
invalid ID. Hub destruction is virtual.

Generated bindings provide a concrete `<Name>HubInstance<Native>` adapter.
The native implementation supplies ordinary methods with the caller VM first;
getters are const, setters are mutable, and functions may be const or mutable. Generated concepts check
the exact argument/result signatures, and existing marshalling handles the
values. There is no generated virtual member interface to implement.

`registerInstance(runtime, factory)` registers the Hub and then calls `factory`
to obtain its owned `std::unique_ptr<Native>`. Registering first allows native
setup to reopen that same hub. Repeated registration returns the existing
active adapter without invoking the new factory. Null results and calls after
shutdown are errors. If native construction fails, discard that Runtime rather
than treating the registered metadata as an initialized implementation.

`getInstance(runtime).getNative()` returns a borrowed native reference while the
adapter is active. `bind<Name>HubMembers<Native>(runtime)` binds direct calls
after source declarations exist. Neither adapter nor generated calls retain a
VM. No manifest configuration or process-wide singleton is needed.

Generated singleton instances are open hubs. Source declarations must therefore
use `open hub` to add members to the same instance. Native C++ members initialize
in their constructor; Nomad variables retain their existing compiler defaults
and once-only script initialization. No VM is retained, and hubs do not become
Nomad object values.

The game module owns its native Game through this adapter:

```cpp
using GameHub = nomad::generated::game::GameHubInstance<nomad::Game>;
auto& hub = GameHub::registerInstance(runtime, [&] {
    return nomad::Game::createForRuntime(&runtime, options, headless);
});
auto& game = hub.getNative();
```

`game.loadAudio`, `game.loadFont`, and `game.loadImage` delegate to their native
Game methods with the caller VM. Audio loading returns an owning handle to a
new instance of the named preloaded sound effect. Image loading appends `.png`
to the supplied name and returns an `Image` handle to the native Texture;
repeated loads create separate resources. Font
loading keeps its existing arguments and ownership. A separately C++-owned Game
remains available through its native creation APIs, but is not automatically
adopted by the source hub.

The adapter destroys its owned Game during `shutdown()`. Repeated shutdown is
harmless; later delegated hub calls fail explicitly while registered Hub metadata and
Nomad variables remain intact. Module shutdown performs this before the host VM
is destroyed. Runtime destruction also shuts hubs down before releasing
constants and metadata, covering hosts that do not explicitly shut them down.
No friendship, reciprocal back-pointers, or shared lifetime records are needed.

The game module consumes the generated header and binding source and supplies
a `ModuleBindings` implementation in C++. It binds its existing native resource
members and uses the generated contract registration and release operations.
Registration, Parse-phase binding, and once-only Nomad initialization still use
the existing lifecycle.

Hub-member registration reports an invalid or unregistered owner ID as
`Cannot register hub member '<name>': invalid hub` before validating the member
definition, and returns the corresponding invalid ID.

`HubMember` stores variables, constants, events, and dynamic
variables directly as `VariableId`, `ConstantId`, `EventId`, and
`DynamicVariableId`. Type members store a borrowed `const Type*`.
Use `std::get_if<ConstantId>(member)` or the corresponding alternative to
inspect a member, then pass the ID directly to its typed API. Function overloads
use `HubFunctions::ids`; generic families use `HubTypeFamily::argumentCount`.

Use `registerHubNativeFunction(hubId, name, function, parameters, returnType, documentation)`
to register a native function with a local member name, such as `"info"` in hub
`"log"`. The supplied name is appended to the hub name without identifier validation.
Membership stays with the supplied hub, including when the local name contains
dots or a nested hub is registered later.
The function is available under its qualified name and shares overload resolution,
documentation, and compiler-supplied source parameters with `registerNativeFunction`.
Both open and closed hubs accept host registrations. Invalid hub IDs,
callbacks, type references, and conflicting declarations are logged and return
`CallableId::INVALID` without adding a function. Referenced types must belong to
the receiving runtime; hidden source parameter types are supported.

Source `filename` and `linenumber` are registered caller-information types.
`Parameter::type` retains the declared descriptor; `Callable::getParameterTypeName()`
reports its source name. Existing type-based parameter-shape lookup supplies
basename/1-based line arguments without consuming tokens.

`Type::getActualType() const` returns the type used for value expressions. Its
default is `this`; `filename` maps to the Runtime's string type and `linenumber`
to its integer type. These mappings preserve storage and ownership. Script
parameter values, inferred locals/returns, primitive operations, and host
argument compatibility use those actual types without per-parameter flags.
Direct host invocations still supply every physical parameter value.
`Runtime::getFileNameType()` and `getLineNumberType()` return those same public
descriptors. There are no separate `$file` or `$line` type registrations.
Native and Nomad calls both receive basenames for `filename`; `$function`
remains an internal type supplying the calling function name.
See [Caller information](language.md#caller-information).

`registerNativeFunction`, including its typed overload, registers an ordinary
module/free function. A qualified name such as `"log.info"` does not make it a
hub member, and registering a hub later does not adopt it. To expose an existing
native API as a hub member, replace registration under the full name with
`registerHubNativeFunction(logHubId, "info", ...)`, using the owning hub's ID.

Use `registerHubScriptFunction(hubId, name, path, source)` to register a script
function descriptor with a host-supplied member name. It returns a `CallableId` and
preserves the path and source in the shared callable catalog, just as
`registerScriptFunction` does. Registration alone does not compile the body or
make it executable. Both hub modes accept host registration. Invalid owners,
conflicting members and existing callable names are logged and
return `CallableId::INVALID`; this API does not introduce script overloads.
If the callable catalog is full, registration returns `CallableId::INVALID`
without adding a callable or hub member.
Use compiler source registration for normal source compilation.

Use `registerHubVariable(hubId, name)` to declare a variable using a host-supplied
name. It returns a `ContextVariableId` for the same storage used by
`registerHubVariable(qualifiedName)`. Variables start without a resolved type;
script assignments resolve their types through the existing compilation path.
For host-declared variables, supply a compiled parameterless `void` initialization
function through `setScriptInitializer` when no generated script initializer exists.
They remain writable in both open and closed hubs. Invalid owners,
duplicates, conflicts, and registration after script initialization are
logged and return `ContextVariableId::INVALID`.

Use `registerHubClass(hubId, name, mode, documentation = {})` to register a class
with a local name, such as `"ConsoleSink"` in hub `"log"`. It returns a `TypeId` and
exposes the class as `log.ConsoleSink`. Member names are not checked for identifier syntax.
The hub may be open or closed; `ClassMode` independently controls whether scripts
may extend the class. Invalid hub IDs, class modes, and conflicting
declarations are logged and return `TypeId::INVALID`.

`registerHubClass<Descriptor>(hubId, name, mode, arguments...)` also supports
specialized `ClassType` descriptors. It forwards the qualified name, mode, and
additional arguments through the same registration path as
`registerClass<Descriptor>`. Properties, constructors, and methods are then
registered using the returned class ID and the existing member APIs.

Use `registerHubEnum(hubId, name, values, documentation = {})` to register an enum
with a local name, such as `"Platform"` in hub `"os"`. Enum value names are not
checked for identifier syntax, but must be non-empty. It returns a `TypeId`; the enum and its typed constants
are available as `os.Platform` and `os.Platform.ValueName`. Empty value lists,
duplicate names or numeric values, and conflicting declarations fail without
publishing the enum or any of its values.

Use `registerHubConstant(hubId, name, value, type, documentation = {})` to register a locally named
constant, such as `"platform"` in hub `"os"`. It returns a `ConstantId` and
copies the value using the supplied runtime-owned, public, non-void type.
Object values are retained; the caller remains responsible for releasing its
original reference. The value must match the supplied type, just as with
`registerConstant`.

Both APIs accept open and closed hubs. Invalid hub IDs, invalid
types, and conflicts are logged and return the corresponding invalid ID.
Existing qualified-name registration APIs remain available.

Host member names are stored as supplied, including names that are not valid
script identifiers. The compiler validates names in source declarations;
host registration does not make an otherwise invalid identifier usable in
script syntax. Existing namespace qualification and internal-name handling
still apply.

Other native APIs still use qualified names with their existing runtime
registration functions. Scripts may add distinct members only to native
hubs registered as open, using matching `open hub` blocks. Existing writable
members remain assignable regardless of hub mode. Hub references must be fully
qualified, including in initializers and signatures; nesting only prefixes
declaration names. Qualified assignments cannot introduce new members.

Successful executable compilation installs safely resolved hub initial values
and typed defaults for runtime-dependent members. It does not execute application
code. Runtime-dependent initializers run in script-name order and then declaration
order. Developers are responsible for dependencies between initializers; reads
observe typed defaults or the value assigned so far.

After compilation and resource preparation, call `ModuleHost::run()` to
initialize scripts and invoke the runnable module. The module receives fully
initialized scripting state and owns its entry-point convention. The game
module executes `game.entry` through its retained caller-owned VM.

Standard exceptions from initialization or module execution are reported as
`ModuleException`, preserving their diagnostic message. Callers should catch the
host exception rather than depend on a module-specific exception type.

Use `ModuleHost::compileProject()` to load configured script roots and compile them.
It returns a `CompilationResult` containing diagnostics and error/warning counts;
the caller chooses how to display them. Application and test sessions produce executable
scripts, analysis sessions perform analysis, and packaging sessions cannot
compile. For supplied text or editor overrides, use `compileSources(sourceBatch, target)`.
Neither form executes initializers or an entry function. Failed compilation prevents
`run()` from initializing scripts or invoking the runnable module.

The host does not impose an entry convention or validate a configured entry
during compilation. Each runnable module executes its own entry; game entry
errors are reported during startup rather than by `nomad check`.

Create a host with `ModuleHost::create(...)`, which returns a
`std::unique_ptr<ModuleHost>`. `ModuleHost` is a pure virtual interface; callers
do not construct or depend on its concrete implementation.

Only one application, test, or analysis module-host session may be active per process.
All its modules share one Runtime, and that Runtime can serve multiple VMs.
Attempting to create an overlapping module-runtime session raises
`ModuleException` before loading modules; destroy the previous host before
starting another. Runtime-free packaging sessions and independent bare language
Runtimes do not reserve this module-session slot. Failed host startup releases
the slot.

`ModuleContext::tools.getCompiler()` returns the host-owned compiler, available
during native module configuration in application, test, and analysis sessions. `ModuleHost::getCompiler()`
returns that same compiler. Use it for deferred types and compilation targets;
host compilation and phase callbacks use this instance. Packaging supplies neither
a runtime nor a compiler; accessing either through the tools raises
`ModuleException`. `getRuntime()` and `getLogger()` provide borrowed access to
the host's runtime and logger in supported sessions. Shutdown callbacks run
before the compiler and runtime
are destroyed, and both are destroyed before module libraries are unloaded.
Binding-release methods run after host execution state and module
callback objects are destroyed but before DLL unload. They only clear borrowed
module state; they must not access the already-destroyed Runtime.

Each native module exports only
`configureModule(ModuleContext*, ModuleCallbacks*)`. It configures the host and
supplies three optional callbacks for the remaining lifecycle stages.
The four stages are:

- `configureModule` (the export): configure runtime APIs, compiler extensions,
  bindings, and optional services.
- `preRun(VirtualMachine&)`: prepare execution resources.
- `run(VirtualMachine&)`: execute the main module; only one module may provide it.
- `shutdown()`: release module resources.

The former `registerModule` and `getModuleBindings` exports are unsupported.
`ModuleContext` contains configuration data, paths, arguments, project metadata,
and a borrowed `ModuleHostTools& tools`. The host owns these tools and keeps
them available through shutdown; modules must not retain them beyond the host
session. Generated binding helpers use `context->tools.setBindings(...)` to
provide a borrowed `ModuleBindings` interface, kept alive by the module through
binding release before library unload.
Compiler extensions use `context->tools.getCompiler().registerPhaseHook(...)`
directly rather than a second table of module compiler-phase callbacks.
Optional exit notification, resource checks, and packaging services are
configured through `tools.setExitNotification(...)`, `setResourceCheck(...)`,
and `setPackageHandler(...)`;
they are not extra lifecycle entry points.

`ModulePackageContext` contains the source/release configurations, paths, dry-run
state, and a borrowed `ModulePackageTools& tools`. Its caller keeps those tools
alive for every package operation. Modules use `tools.copyFile(...)`,
`copyDirectory(...)`, and `writeFile(...)` for package output.
`recordFile(...)` reserves a generated output path; it does not write content.
`excludeResource(...)` removes an original resource from the current package
plan, while `isResourceExcluded(...)` checks configured package exclusions.
Packaging does not create or require a runtime or VM.

These context changes alter the native module ABI. Rebuild native modules
against the matching SDK.

`ModuleCallbacks::preRun` is invoked by `ModuleHost::run()` once
in dependency order after successful compilation/native-binding validation,
before script initializers and the main module's run callback. It is not a
compiler callback, and analysis or documentation compilation does not invoke it.
Pre-run may construct objects using compiled module declarations.

If pre-run throws, no script initializers or run callback execute, and later
run attempts report that pre-run cannot be restarted. End that host session
before trying startup again. A shutdown request during pre-run skips subsequent
pre-run callbacks and script execution. Existing shutdown callbacks still run
in reverse module order.

Compilation coordination through `ModuleContext::compileScripts` and
`ModuleCallbacks::prepareCompilation` has been removed. Hosts compile normally;
generated/native binding and compiler-extension hooks retain their existing
compilation roles.

`<nomad/compiler/Compilation.hpp>` provides `CompilationResult` and
`compileSources(batch, compiler, target)`. Compilation uses the supplied compiler
and does not create a runtime, replace the compiler, or execute scripts.
Results own diagnostics and error/warning counts; `succeeded()` means there are
no errors, so warnings alone do not fail compilation.
`<nomad/compiler/CompilerDiagnostic.hpp>` provides `CompilerDiagnosticSeverity`,
`CompilerDiagnostic`, `CompilerDiagnosticCode`, and `formatDiagnostic`,
independently of compiler contexts.
`formatDiagnostic(diagnostic, stream)` writes to an existing `std::ostream`
without adding a newline. The string-returning overload produces the same text.

Exports use explicit steps: load sources, compile with the configured compiler,
check the result, then format the compiled runtime API. Neither instruction
dumping nor documentation generation loads sources, creates a compiler, or
compiles scripts.

```cpp
const auto result = session->compileSources(session->loadSources(scriptRoots));
if (result.succeeded()) {
    nomad::dumpInstructions(*session->getRuntime(), instructionOutput);
    nomad::generateDocumentation(session->getRuntime(), documentationOutput);
}
```

Include `<nomad/script/InstructionDump.hpp>` and
`<nomad/script/Documentation.hpp>` for these output functions. Callers handle
compilation diagnostics and decide whether to create or replace output files.
The compiler CLI does not emit instructions or overwrite documentation when
compilation fails; an unknown requested dump function is an error.

`ModuleContext::projectMetadata` always points to immutable, host-owned
`ProjectMetadata` and remains valid throughout the module lifetime.
Omitted metadata defaults to blank fields, including for standalone tooling.
Metadata does not control compilation.

`ModuleHost` creates and owns the Runtime, Compiler, and execution VirtualMachine.
`getVirtualMachine()` returns a borrowed VM or `nullptr` in analysis and
packaging modes. Configuration does not expose a VM: the host passes its VM
explicitly to the pre-run and run callbacks. Modules must release borrowed
execution views during shutdown, before the host destroys the VM and Runtime.

`ModuleMode::Test` is an execution session on that same host-owned VM.
`isExecutionMode(mode)` is true for `Application` and `Test`. Modules are
responsible for their test initialization and should not install an ordinary
application entry or loop in test mode; the test module supplies the run
callback. The game module handles headless testing and borrows the VM supplied
to its pre-run callback. No game-specific startup is implemented by the module
host.

`createTestSession(target, arguments)` in `<nomad/system/ProjectSession.hpp>`
accepts an application or built/staged module directory, or its manifest.
It resolves the test framework dependencies and returns an uncompiled host
in test mode. Call `compileProject()`, inspect its diagnostics, then `run()`.
Selected test roots are registered before source loading; ordinary declarations
compile without executing their file-entry bodies. The source-owned runner
filters registration entries by their actual owner and reserved test prefix.

`resolveModules(directory, requested, overrides)` accepts an optional span of
explicit module manifests. Overrides replace matching SDK identities through
transitive dependency resolution, so a selected module under test is loaded
once even when the framework also depends on it. Override names must be valid
and distinct. The supplied target must contain its matching built native
library; no SDK native implementation is substituted for missing target code.

There is no standalone `Game::create()` startup path. Use a game-module host
for applications; `Game::createForRuntime` registers the game API against a
borrowed runtime without compiling or executing scripts. `Game::createHeadless`
also requires a caller-owned Runtime; it initializes dummy-driver game resources
but does not create a Runtime or an application VM.

The game module attaches the host VM after successful compilation, before script
initialization and entry execution. SDL/window/splash setup, resource preparation,
and parallel sprite loading/compilation retain their existing timing. Analysis
exposes the game API without attaching an application VM.

Direct C++ callers retain their Runtime and VM until Game is destroyed. Call
`Game::setVirtualMachine(machine)` before executing scripts through Game or
constructing game objects that use generated wrappers. The VM must belong to the
same Runtime. Reattaching the same VM is harmless; replacing an attached VM with a
different one is rejected. `getVirtualMachine()` and `getInterpreter()` throw
`GameException` when no application VM is attached.

Game owns its game-specific ScriptBindings cache and Interpreter facade, not the
borrowed Runtime or VM. `releaseScriptState()` releases game script state and
detaches the execution facade; it does not destroy host services. The debug
console's isolated evaluation/inspection VMs are separate from the application VM
and retain their existing ownership.

`Game::createScene(sceneName, initClosure, postCreateClosure)` and
`Game::addEntityToScene(sceneId, initClosure, ...)` receive initializer
`ClosureRef` handles instead of callable IDs. Copy a handle to retain a separate
reference, or move it to transfer that reference. Create closures with
`VirtualMachine::createClosure(runtime, callableId)` while the defining frame is
active if captures are needed. Named functions without captures use the same
API. Closures must belong to the game's Runtime. Scene creation retains its
parameterless initializer/post-create contract.

Entity creation passes one `Entity` reference to both initializer and
post-create handlers. Source callback-taking Scene factories use the
`Entity.CreationMessage` message, whose first invocation argument is its
selected `this`. Named and tile-map initializers are ordinary void script
functions taking that explicit Entity argument, not message values.
`Game::getEntityInitializerId(name)` resolves a compatible compiled, capture-free
script-function overload or returns `CallableId::INVALID` without logging.
The factory or tile-map caller reports an invalid name/signature before queuing.

The source `Entity` and `Scene` classes are root types supplied by the game
module. Their generated C++ handles are `nomad::generated::game::Entity` and
`nomad::generated::game::Scene`; qualify them when native `nomad::Entity` or
`nomad::Scene` is also in scope. The creation message wrapper is
`Entity_CreationMessage`. The `game.entity` and `game.scene` source accessors
retain their names and return these root types.

For a callback already received from Nomad, retain its existing closure instead
of recapturing it with `createClosure`.

The creation queue retains its initializer references until execution or cancellation.
Construction precedes the initializer, followed by the optional post-create
handler. The game context targets the created scene/entity; Entity message
receivers are supplied explicitly while other captures remain intact.
Initializer failures propagate without invoking the post-create handler.
Release queued game state before destroying the Runtime.

Custom game events use ordinary source delegate fields and invocation.
There is no typed game dispatch packet or native typed-event registration API.
Source broadcasts run on their calling VM without implicit game-context changes.
The legacy string-named event registration, triggering, and scheduling APIs
are removed. Callback timers retain their existing contract.

`EventRegistrationManager` manages system and mask callbacks through `ClosureRef`
handles. `getClosureForSystemEvent` and
`getClosureForMaskEvent` return a retained reference, or an empty reference when
no handler is registered. Scene/entity updates, input actions, systems, and
timers likewise retain closures rather than callable IDs.

Embedders invoking callbacks or using their own VM without a module host must
call `Runtime::initializeScripts()` first. It executes script initializers once;
repeated successful calls do nothing. `VirtualMachine::run` never performs
initialization automatically. Analysis resolves initializers but installs neither
initial values nor executable initialization. `initializeScripts` rejects
analysis-only hub variables.
Initialization failure propagates to the caller and is not retried. The host
must stop script execution after such a failure; VM execution does not enforce
that precondition. Use a fresh runtime for a new application execution.

## Source input and compilation

The compiler registers source snapshots. `SourceText` owns a
`sourceName` (used in diagnostics), `text`, and an optional `filePath`. The name
does not need to exist on disk and is never interpreted as a path. `filePath`
identifies a backing file, not a request to read it: the supplied text is always
authoritative, including unsaved editor changes and files not yet created.
Untitled documents and interpreter input can leave it unset.
`ScriptSource` pairs that text with an explicit `scriptName`. This is the
source-level identity used to register an ordinary script's free function or
an object script's initializer method.
It also retains an `owner` (empty for application sources) and `relativePath`
when loaded from a root. Module sources use `$owner.relative.file` script names;
their diagnostic source names remain paths or editor document names.
`SourceBatch` holds script sources and any diagnostics from loading them.

Runtime-owned script callables retain their source provenance after compilation.
`ScriptCallableBase::getSourceModule()` returns the supplied owner, and
`getRelativeSourcePath()` returns its script-root-relative path with `/`
separators. Direct snapshots without `relativePath` retain `sourceName` as their
source path. `getPath()` remains the original diagnostic source name.
`isScriptEntry()` distinguishes a file's entry body from its helpers and nested
callbacks. Application sources have an empty source module; a hub does not set
module ownership.

Host-created script callables default to an empty module, their supplied source
label, and non-entry status. Hosts can supply explicit provenance with
`setSourceProvenance(module, relativePath)` and `setScriptEntry(bool)`.
The system module exposes these values through typed closure target
[metadata](nomad-system.md#closure-target-metadata); closures retain their
existing Runtime lifetime requirement.

```cpp
#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/SourceLoader.hpp>
#include <nomad/script/Runtime.hpp>

void compileSources() {
    auto runtime = nomad::Runtime::create();
    auto compiler = runtime->createCompiler();
    nomad::SourceBatch batch{{
        {"init", {"untitled:init", "return helpers.answer"}},
        {"helpers.answer", {"untitled:answer", "return 42"}}
    }, {}};
    nomad::CompilerContext context(compiler.get());
    compiler->registerSources(&context, batch);
    const auto compiled = compiler->compileFunctions(&context);
    // Inspect context.getDiagnostics() if compilation fails.
    (void)compiled;
}
```

`registerSources` accepts a batch of script inputs; a single script is a batch
with one entry. It copies the input, so the batch may be changed or destroyed
after registration. It appends sources; it does not replace already registered
functions. Ordinary script-name conflicts are reported immediately to the supplied
`CompilerContext`; object-script member conflicts are reported during compilation.
That same context collects loading and compilation diagnostics;
compilation refuses to proceed if it already contains errors. Use a fresh runtime
for independent analysis snapshots, or provide a runtime containing the host APIs
needed by the scripts. Compilation does not execute scripts.

Pass `CompilerOptions` as the second `CompilerContext` constructor argument to
configure a compilation:

```cpp
nomad::CompilerOptions options;
options.setAssertionsEnabled(false);
nomad::CompilerContext context(compiler.get(), options);
```

The context owns a copy of the options, available through `getOptions()`.
Assertions are enabled by default. When disabled, assertion conditions are still
parsed and type-checked, but are not executed and produce no assertion
instructions or failure messages. The setting applies to application and module
sources compiled with that context.

The convenience `compileSources(batch, compiler, target, options)` function
accepts the same options. Module hosts resolve `compiler.assertions` and
command-line overrides for the project: development defaults to enabled and
packaged configurations default to disabled. Hosts without a project section
retain enabled assertions by default. This is independent of debug mode.

`serializeReleaseProject` and `packageProject` accept an optional final
`CompilerOptions` argument to override packaged compilation settings. Without
it, packaging uses explicit TOML settings or disabled assertions by default.
The packaged configuration records the effective setting; sources are not
rewritten.

`registerSourceRoots(roots)` configures additional `SourceRoot` entries before
the first `registerSources` call. Each entry supplies a path, optional owner
name, and a `required` flag. The compiler discovers these roots with the first
batch (or when compilation starts without a batch); supplied snapshots override
matching backing files. Module hosts configure their resolved module roots
automatically, including for compiler tools using the host's runtime.

`SourceRoot::excludedPaths` skips filesystem subtrees during disk discovery and
editor overlay loading. Paths use normal filesystem resolution, independently
of the root's path. An explicitly included root can opt those files back in.
`namePrefix` prefixes file-entry identities without changing diagnostic paths,
root-relative provenance, or module ownership.

Use `getTestSourceRoots(configuration, projectDirectory)` for an application's
configured test roots, or `getTestSourceRoots(moduleManifest)` for one module.
Load the result with `loadSourceRoots`; no dependency tests are added. Default
missing test directories are optional, while explicit roots are required.
`getTestPaths(configuration)` returns the validated relative directory settings.
Test file entries receive reserved `$tests.<root-number>` identity prefixes, so
same-named production files and different test roots remain distinct.

Register selected test roots with the compiler before its first source batch
when combining tests with automatically discovered module sources. This keeps
selected test snapshots included while ordinary roots continue to exclude them.
These APIs load or compile sources; they do not execute registration entries,
run cases, or select an application runner.

### Object scripts

Call `Compiler::registerObjectScriptRoots(roots)` before registering source
snapshots to associate directories with public class receiver types. Each
`ObjectScriptRoot` contains a `path` and `receiverTypeName`. These mappings classify
sources; they do not discover additional files. Include their directories in
ordinary source roots or a batch loaded with `loadSourcePaths`.

```cpp
const std::vector<nomad::SourceRoot> sources{{projectDirectory / "scripts"}};
const std::vector<nomad::ObjectScriptRoot> objects{
    {projectDirectory / "scripts" / "entities", "Entity"}
};
compiler->registerSourceRoots(sources);
compiler->registerObjectScriptRoots(objects);
```

In this example, `scripts/entities/player.nomad` retains the identity
`entities.player`, but its file body becomes a method of `Entity`, not a free
function. The receiver class may be registered by the host or declared in another
source file. Missing, internal, or non-class receiver types are compilation
errors. Mappings assigning different receiver types to the same file are errors.
Path matching follows source-loader rules, including case-insensitive matching
on Windows, and preserves editor snapshots.

For in-memory sources, set `ScriptSource::receiverTypeName` directly. Leaving it
empty uses ordinary source rules unless a directory mapping matches the backing
`filePath`. A direct receiver choice must agree with matching mappings.

Object-script file bodies can declare typed parameters with `params`, infer
stored fields through `this.field` assignments, and return values using ordinary
method return rules. They operate on an existing receiver; they do not allocate
or automatically initialize objects. Native receivers need the existing
[stored-field storage contract](#script-object-storage) when their scripts add
fields.

`Scene` is an ordinary open class declared in the game module sources.
Its private constructor prevents direct scene creation from scripts. The
existing native Scene reference still represents the engine-owned scene and
becomes unavailable when that scene is removed; it does not keep the scene alive.
Its method signatures and documentation come from source, with
`game.EntityCallback` used for the existing zero-argument, void entity callbacks.
Native method behavior and queued creation/removal are unchanged.

Compile the game declarations and attach the host VM before creating Game-backed
scenes. Native hosts can bind the existing methods with
`bindGameSceneMembers(runtime)`; the shared Game/module binding paths include
this step. The source `game.scene` function
returns the current reference through the generated Game adapter and raises
`There is no current scene` outside a scene context. Generated C++ callers use
`gameHub::invokeScene(machine)` and the `Scene` handle. Calls through the
source game hub require its active native Game and fail after hub shutdown.

Scene's `present id:int` field is assigned by its source constructor from
the host-supplied ID. `Scene::getId()` and the generated
`Scene::getId(machine)` read that same state. Native allocation, signed
32-bit IDs, lookup, queued ID snapshots, event targeting, and callback context
selection are unchanged. Retained references cannot read it after removal.

The native `Scene(sceneId, variableMap)` overload is removed. Native hosts must
use `Scene(game, sceneId)` with a non-null Game, compiled game declarations, and
an attached host VM. Passing a null Game raises `NomadException`.

The source Scene interface stores writable `name:string`, `z:int`, and
`tint:Color` fields. Native accessors, name lookup, scene ordering, and rendering
use those same values. `bindGameSceneMembers(runtime)` binds the remaining
foreign methods, not these fields.

`Color` is an ordinary Nomad struct with a packed integer `value` and writable
integer/normalized-float RGBA properties. Its `value` retains the low 32 bits.
Assign `new Color packed` to Scene tint, or mutate its stored components such as
`game.scene.tint.red = 128`. Tint copies are independent values; changing a copy
requires assigning it back to the Scene. Existing palette constants and color
builders still produce packed integers, and other integer color APIs accept
the Color's `.value`. See [Color values](nomad-game.md#color-values).

Native `Scene::getTint()` now returns a `Color` snapshot by value rather than a
borrowed `const Color&`. Generated `Scene::getTint(machine)` returns the
source `generated::game::Color` value; generated callers use its component
properties or `getValue(machine)` and assign the complete tint to write it back.

Use `game.scene.name`, `game.scene.z`, and `game.scene.tint` for the current scene,
or access them through an explicit Scene reference. A reference always targets
its own scene, including outside the ambient scene context; removed references
raise a runtime error. The former built-in dynamic `scene.name`, `scene.z`, and
`scene.tint` registrations are removed without aliases. Generic custom
`scene.*` context variables remain supported, but the old names no longer update
engine state.

Camera access also uses the Scene receiver: writable `cameraX:float` and
`cameraY:float` properties, `setCameraPosition(x:float, y:float)`, and
`cameraFollow(entityId:int)`. For example, use
`game.scene.setCameraPosition 400.0 240.0` or call the same method on an explicit
reference. Writing either coordinate preserves the other coordinate and stops
following; setting both coordinates also stops following. Following updates the
camera position during scene updates. A missing or removed entity stops
following without resetting the last position.

The former `scene.camera.x/y` dynamic variables and
`scene.camera.setPosition/follow` functions are removed without aliases. Camera
operations target the receiver's Scene. Outside a scene context, `game.scene`
still faults; removed references raise the ordinary unavailable-field-storage
error for source-owned Scene fields and camera members. Camera rendering and
view-entry/view-exit behavior are unchanged.

Tile-map dimensions use `present tileMapWidth:int` and `tileMapHeight:int`
fields for counts in tiles, with read-only `tileMapWidthInPixels:int` and
`tileMapHeightInPixels:int` properties for pixel dimensions. They start at zero
and target their own Scene independently of ambient context. The former
`scene.tilemap.width/height` and `scene.tilemap.width.pixel/height.pixel` dynamic
registrations are removed without aliases; generic custom Scene context remains
separate.

Native dimension getters and map loading use the same source state. Native
hosts resize layer storage through `Scene::setTileMapSize(width, height)` and
initialize cell sizes through `Scene::initTileSet(...)`; generated field setters
alone do not resize tile arrays. Cell sizes remain private source fields.
Map loading, tile IDs/masks, animations, texture ownership, and physics retain
their existing native contracts.

Scene lifecycle callbacks use source `onUpdate(callback:game.SceneCallback)` and
`onPostUpdate(callback:game.SceneCallback)` methods. They replace ordinary
private source callback fields; the canonical SceneCallback declaration is
shared with scene creation. Selective hosts loading Scene declarations must
include that signature source.

Native hosts can keep using `Scene::setOnUpdate`, `clearUpdate`,
`getOnUpdateCallback`, `setOnPostUpdateCallback`, `clearPostUpdateCallback`, and
`getOnPostUpdateCallback`. They use the same source state; empty callbacks are
disabled and native getters return an empty `ClosureRef`. Generated callers use
`Scene::invokeOnUpdate(machine, callback)` and
`invokeOnPostUpdate(machine, callback)`.

Registration does not select a Scene or retain its caller VM. Scene updates
execute callbacks on Game's host VM through the existing context-selection
path. Pre-update precedes entity updates; post-update follows entities,
physics, camera, and layer ordering, before the
frame increment. The former native pre-update getter incorrectly read the
post-update slot; this is corrected. Active callback references survive
replacement, and native Scene removal clears stored callbacks/captures.
See [Scene lifecycle callbacks](nomad-game.md#scene-lifecycle-callbacks).

Entity update registration uses the source
`onUpdate(callback:Entity.UpdateCallback)` method. Native hosts can keep using
`Entity::setOnUpdate` and `getOnUpdate`; they share the callback selected by
source registration. Empty callbacks disable the notification, and the native
getter returns an empty `ClosureRef`. Generated callers use
`Entity::invokeOnUpdate(machine, callback)` with the
`Entity_UpdateCallback` message wrapper. Nonempty update closures must be
compatible message values, not ordinary parameterless delegates or free functions
whose first parameter happens to be an Entity. Invalid replacement leaves the
currently stored handler unchanged.

The source `game.entity` function returns the current Entity reference and raises
`There is no current entity` when no entity is selected. Native hosts can use
`Game::entity(machine)`, and generated callers use
`gameHub::invokeEntity(machine)`. Like `game.scene`, the accessor does not select
or change execution context and requires the source declarations and an active
native Game hub.

Registration does not retain its caller VM. Entity updates invoke the active
message on the host VM with the updated Entity as its explicit invocation
receiver, between before-update and after-update systems, in the
receiving Entity's scene/entity context. Paused entities are skipped by Scene
updates. Callback replacement affects later updates; replacement by a
before-update system affects that same update. Active callbacks remain retained
through self-replacement, and Entity removal releases stored captures. If the
native Entity is removed during its message, the existing reference-validity
check prevents later update phases from using the removed native receiver.
See [Entity update callbacks](nomad-game.md#entity-update-callbacks).

`game.select` and `Scene.select` accept the source
`game.SelectPredicate(entity:Entity) -> bool` signature and return the
ordinary `Entity[]` array type. The former searches all Game-owned scenes;
the latter searches its own receiver. Both include all layers and the current
entity if it matches. Native iteration supplies candidate references before
predicates run. Predicates execute synchronously on the caller's VM without
implicitly resetting Game's scene/entity/other context or retaining that VM.

Generated hosts use `gameHub::invokeSelect(machine, predicate)` and
`Scene::invokeSelect(machine, predicate)`, returning `Array1dObjectRef`.
Native Game hosts can use `Game::select(machine, predicate)`. Compile the
game module sources before binding; selective hosts must include the canonical
Entity and SelectPredicate declarations required by the query signatures.
Scene query binding is included in `bindGameSceneMembers(runtime)`.
Unbound predicates and unavailable Game/Scene references raise runtime errors.
Errors propagate and release partial query storage; predicate side effects
are not rolled back.

Results retain Entity references, not native Entity or Scene ownership.
Candidate and result membership are snapshots; replacing array entries does not
change scene membership. Removing a native entity invalidates its reference
even while an array retains it. See [Selecting entities](nomad-game.md#selecting-entities).
The former ambient selection functions and both count aliases are removed;
other context/broadcast host APIs retain their existing contracts.

The game module's scene and entity references support stored fields declared by
host-configured object scripts targeting `Scene` or `Entity`. Each
object-script extension field starts at its type default. Scene's and Entity's
source-declared fields use the normal class field initializers and private
constructor before the queued initializer/post-create callbacks. References to
the same instance share those fields; different instances have independent values. Compile field
declarations before creating instances: adding fields later does not resize them.

For native entities, `Entity::getEntityObject()` returns a borrowed `EntityObject`.
Use `Interpreter::createObjectReceiver` or `InterpreterValue` to retain a reference
for host invocation. The scene still owns the native entity; retaining its reference
does not prevent removal. `EntityObject::getEntity()` raises `NomadException` after
the entity has been removed. Entities cannot be constructed with `new Entity`.

Native C++ entity construction takes a `Scene&` belonging to an initialized
`Game`. The Game and scene must outlive the entity; sceneless entities and scenes
without a Game are not supported. The Game's runtime must provide compiled
`PointF`, `RectangleF`, `body`, `BodyShape`, and `Entity` declarations matching the generated
interfaces. The game module compiles these scripts automatically. Standalone C++
Game hosts compile them before script initialization or entity construction;
Entity geometry needs no native implementation binding. Creating a Game still
neither compiles declarations nor executes an entry script.

Entity's `present id:int` field is assigned by its source constructor from
the host-supplied ID. `Entity::getId()` and the generated
`Entity::getId(machine)` read that same state. Native allocation, signed
32-bit IDs, lookup, event targeting, queued ID snapshots, and callback context
selection are unchanged. Both ID fields use ordinary `present` assignment
visibility, without separate backing fields, forwarding getters, or native
properties.
Retained references cannot read it after entity removal.

Entity steering also requires the system math APIs. ModuleHost loads the game's
system dependency automatically through ordinary module source roots and compiler
hooks. Hosts managing their own Runtime and compiler use the same source-loading
APIs and native binding entry points:

```cpp
auto compiler = runtime.createCompiler();
const auto modules = nomad::resolveModules(sdkDirectory / "modules", {"system"});
compiler->registerSourceRoots(nomad::getModuleScriptRoots(modules));
nomad::registerSystemPrimitives(&runtime);
compiler->registerPhaseHook([&runtime, bound = false](
    nomad::CompilerContext*,
    const nomad::CompilationPhase phase
) mutable {
    if (phase == nomad::CompilationPhase::Parse && !bound) {
        nomad::registerSystemHubFunctions(&runtime);
        bound = true;
    }
});
nomad::CompilerContext context(compiler.get());
compiler->registerSources(&context, applicationSources);
if (!compiler->compileFunctions(&context)) {
    for (const auto& diagnostic : context.getDiagnostics()) {
        nomad::log::error(nomad::formatDiagnostic(diagnostic));
    }

    throw nomad::NomadException("System and application source compilation failed");
}
```

Configure all source and object-script roots before registering source snapshots.
The compiler reads the module files and honors ordinary source overrides; no
Nomad scripts are embedded in the native system library. The parse hook binds the
foreign declarations after their signatures are available. Compile before
invoking math from C++ or the interpreter.

The former `registerSystemFunctions` convenience API is removed.
`registerSystemPrimitives(&runtime)` registers breakpoint/conversion functions;
`registerSystemHubFunctions(&runtime)` binds existing math foreign declarations
without loading sources. ModuleHost performs these steps through the system
module's hooks, including its application-shutdown callback.

Game initialization registers the native Texture, PhysicsWorld, PhysicsBody,
Font, and Audio type factories
before source compilation. Standalone hosts without a Game register
`generated::game::registerImageType<nomad::Texture>(runtime)`,
`generated::game::registerPhysicsWorldType<nomad::PhysicsWorld>(runtime)`,
`generated::game::registerPhysicsBodyType<nomad::PhysicsBody>(runtime)`,
`generated::game::registerFontType<nomad::FontObject>(runtime)`, and
`generated::game::registerAudioType<nomad::AudioObject>(runtime)` first,
then call `bindGameTypes(runtime)` after compiling the game declarations.
This binds the resource implementations without initializing scripts, creating
resource instances, or owning an execution VM. ModuleHost performs the
registration and binding through the game module's existing compilation hooks.

`Font` is an opaque foreign class with no generated constructor or members.
`game.loadAudio`, `game.loadFont`, and `game.loadImage` are declared in the source
`game` hub. Bind their implementations with
`generated::game::bindGameHubMembers<Game>(runtime)` after the sources declare
Audio and Font. The existing `this.setText`/`other.setText` and
`this.text.font`/`other.text.font` APIs bind after Font is declared. Standalone
hosts with a Game call `Game::registerFontFunctions()` from their compiler's
Parse hook to bind these text APIs and the Game hub loaders; ModuleHost performs
this automatically. Text measurement/rendering and shutdown invalidation are
unchanged.

The game module provides an open root `color` hub for packed `0xRRGGBBAA`
integers. Its uppercase constants contain the classic 16 opaque VGA colors:
`BLACK`, `BLUE`, `GREEN`, `CYAN`, `RED`, `MAGENTA`, `BROWN`, `LIGHT_GRAY`,
`DARK_GRAY`, `LIGHT_BLUE`, `LIGHT_GREEN`, `LIGHT_CYAN`, `LIGHT_RED`,
`LIGHT_MAGENTA`, `YELLOW`, and `WHITE`.

`color.rgb` and `color.rgba` accept either all-int or all-float components.
Integer components use their low 8 bits. Float components are normalized to
0.0–1.0, clamped, then rounded to the nearest byte; 0.5 becomes 128.
Infinities clamp to the endpoints. NaN components print a warning and become
zero. RGB construction supplies opaque alpha.
`color.getRed`/`getGreen`/`getBlue`/`getAlpha` return bytes from a packed integer;
the corresponding `getRedFloat`/`getGreenFloat`/`getBlueFloat`/`getAlphaFloat`
functions divide the stored byte by 255.0. Extraction ignores bits above the
low 32, including for negative integers.

These are ordinary Nomad functions and constants: compile the game module
sources before invoking them. The former native global `rgb` and `rgba`
functions are removed; use `color.rgb` and `color.rgba`.

`game.createScene` and `game.createSceneThen` are declared in the source `game`
hub and use `game.SceneCallback`, a zero-argument, void signature shared by the
initializer and post-create callback. They return the allocated scene ID
immediately; creation and callback execution remain queued. Both callbacks run
in the new scene's context on Game's host VM, with the initializer first.
An empty initializer raises `Scene initializer is unbound`; an empty post-create
callback is allowed.

The existing queue owns the callback closures without retaining the caller VM.
Native hosts can keep using `Game::createScene(name, initializer, postCreate)`;
the generated `gameHub::invokeCreateScene(machine, initializer)` invokes the
source convenience function after compilation. The former native
`Game::createScene(machine, initializer)` convenience overload is removed.
The VM-taking callback-capable methods remain available for the Game hub binding.

`game.createSceneByName` and `game.createSceneByNameThen` are also source-declared.
They retain exact native script-function lookup, existing overload selection,
and the supplied name as the scene name. The latter accepts `game.SceneCallback`
for its optional post-create action; it is queued after initialization in the
same scene context. These functions do not use signature-filtered discovery.
Missing exact names log `Function for scene '<name>' not found` and raise a
runtime error, rather than continuing with an unset result. Compile and bind
the game declarations before calling them; no additional Game or caller VM is
retained.

Generated hosts use `gameHub::invokeCreateSceneByName(machine, name)` for the
name-based convenience call. The former native
`Game::createSceneByName(machine, name)` method is removed; the callback-capable
native entry point remains available.

`game.isInScene` is a parameterless bool function declared in the source `game`
hub. It uses the existing Game scene context, including when called through
nested functions or a separate caller VM; it does not select a scene or change
execution context. Compile the declarations and bind the Game hub before using
it. Native hosts can use `Game::isInScene(machine)`, and generated callers use
`gameHub::invokeIsInScene(machine)`. Source hub calls fail after native Game
shutdown.

`game.volume` is a writable float property declared in the source `game` hub,
not a dynamic variable. It reads and changes the existing master audio volume;
values outside 0.0 to 1.0 retain the audio manager's clamping behavior.
Compile the game module sources and bind the hub before using this property.
Native hosts can use `Game::getVolume(machine)` and
`Game::setVolume(machine, volume)` with the caller's VM.
Access through the source hub fails after its native Game is shut down.

`game.name` and `game.organization` are writable string properties declared
in the same source hub. They share the Game's existing native identity used by
state/save paths and debug settings; empty strings remain valid property values.
Native hosts can keep using `Game::getName()`/`setName(name)` and
`Game::getOrganization()`/`setOrganization(organization)`. VM-taking overloads
support the generated hub binding without retaining the caller VM.
Compile the game declarations and bind the hub before accessing these properties.
Hub access fails after the native Game is shut down.

`game.clearColor` is a writable int property in the source `game` hub. Its value
is packed RGBA (`0xRRGGBBAA`); writes retain the low 32 bits, and reads return the
non-negative packed value. It shares the existing native clear color used when
rendering. Native hosts can keep using `Game::setClearColor(Color)` and
`Game::getClearColor()`, or use the VM-taking packed-integer overloads for hub
binding. Compile and bind the game declarations before hub access; access fails
after the native Game is shut down.

`game.audio.volume` and `game.audio.pauseAutomatically` are writable source
properties for the existing sound-effect manager. Volume retains its 0.0 to 1.0
clamping, and automatic pause retains the game's current pause/resume behavior.
They do not change master or music settings.
The same source hub declares `pauseAll`, `resumeAll`, and `stopAll`, which operate
on all existing sound-effect instances without controlling the music track.
Their documentation also comes from the source declarations.
Native hosts bind the hub with `bindGameAudioHub(runtime)` after the game sources
are declared; `bindGameTypes(runtime)` and the existing module binding path
include this step. Each call uses the caller VM to resolve the active game hub,
retains neither the VM nor Game, and fails after Game shutdown.
The controls are no longer declared during native Game construction; compile
the module sources before using them. The former `bindGameAudioSettings` helper
is replaced by `bindGameAudioHub`, which binds both settings and controls.

`game.music.volume` and `game.music.pauseAutomatically` are writable source
properties; `playing`, `paused`, and `looping` are read-only source properties.
They expose the existing music track's live state and preserve music-volume
clamping and automatic pause without changing sound-effect or master settings.
The same source hub declares `play`, `playOnce`, `playThen`, `pause`, `resume`,
and `stop`. `playThen` uses the existing zero-argument, void `AudioCompletion`
signature. Its callback runs on Game's host VM after natural completion with
the captured scene/entity context. Restarting or stopping music, or shutting
down Game, cancels and releases the pending callback as before.
Bind the properties and controls with `bindGameMusicHub(runtime)` after the game
declarations exist; `bindGameTypes(runtime)` and normal module binding include
this step. Music functions are no longer declared during native Game construction.
Calls resolve the existing manager through the caller VM and fail after Game
shutdown without retaining the caller VM or adding another Game owner.

The source `game.debug` hub exposes writable `draw:bool`; `game.debug.console`
exposes writable `visible` and `scale` properties. Both hubs are closed and are
declared only by the game module sources, not predeclared by native Game startup.
The former `game.debug.draw` hub and `game.debug.draw.visible` property are no
longer provided.

These properties use the existing Game debug settings, with unchanged
`debug.json` keys, lazy loading after game identity is available, and saving when
values change. In particular, the drawing flag retains its stored
`game.debug.draw.visible` key so existing preferences still load.
Console scale remains clamped to 0.8 through 2.0; non-finite writes are ignored
with a warning. Visibility only affects rendering in debug mode.

Bind these hubs with `bindGameDebugHubs(runtime)` after the game declarations
exist; shared Game/module binding paths include it. Calls resolve the active
Game through the caller VM and fail after Game shutdown. Native no-VM getters
still read cached values; the VM-taking getters preserve script-side lazy loading.
No new settings store or Game owner is created.

The Audio source interface exposes volume/state properties and
`play`/`playLoop`/`playOnceThen`/`pause`/`resume`/`stop` through direct native
bindings. Generated Audio handles wrap existing AudioObject instances and
declare no constructor.
Their operations still reject resources detached during shutdown.

`game.loadAudio` replaces `game.audio.load`, which is no longer registered.
The factory preserves preloaded resource names, independent instance tracks,
and explicit faults for unavailable playback or missing resources.

`Audio.playOnceThen` accepts the zero-argument, void `AudioCompletion` callback
and is available through the generated `Audio::invokePlayOnceThen(machine, callback)`.
Bind it with `generated::game::bindAudioMembers<AudioObject>(runtime)` after the
source declarations exist. No separate Game completion registration is needed.

The caller Runtime must have an active `GameHubInstance<Game>`. The method
captures its Game context and the callback closure without retaining the caller
VM. Completion runs on Game's host VM after playback finishes naturally; removed
scenes or entities skip dispatch with a warning. Restart, stop, last-reference
release, and shutdown retain their existing cancellation behavior.

Native hosts can use `Game::createAudioCompletionCallback(ClosureRef)` to capture
the current scene/entity context for an AudioManager completion callback. The
returned callback retains the closure and borrows Game, which must remain alive
until dispatch or cancellation. Audio and music use the same capture contract.

`nomad::PhysicsWorld::create(machine, gravityX, gravityY)` transfers one owned
native reference to its caller. The generated
`generated::game::PhysicsWorld::create(machine, gravityX, gravityY)` returns an
owning handle to that same kind of native resource. Both preserve gravity
validation. Collision enumeration uses the caller's VM without retaining it;
the native `forEachCollision(machine, handler)` and generated
`invokeForEachCollision(machine, handler)` preserve snapshot ordering and
propagate handler errors.

`nomad::PhysicsBody::create(machine, world, type)` accepts a generated PhysicsWorld
handle and the generated `body` enum, returning one owned native reference.
The world must contain a live native PhysicsWorld; the body retains that world
until destruction. Generated geometry arguments use `generated::game::PointF`
and `RectangleF` snapshots. Shape methods return the same opaque integer tokens;
native geometry overloads and existing validation remain available.
These operations do not retain the caller VM.

The private Entity constructor takes `id:int x:float y:float` and initializes
ordinary field storage, including its name, RectangleF, and three PointF values.
The ID supplies the default name, such as `<entity1>`; ID allocation and ownership
remain native. Generated `Entity::create(machine, id, x, y)` accepts the same
inputs. Name and geometry access also work on plain class-internal constructor
storage. Class-internal construction does not create scene membership or native
resources.
Scene factories replace the default name with the initializer's qualified
function name before invoking it, preserving their existing naming behavior.

`Entity::getName()` returns an owning `NomadString` value, not a borrowed
reference. A returned name remains valid after renaming or removing the entity.
`Entity::setName`, generated name accessors, typed source members, and legacy
`this.name`/`other.name` consumers share the same source field. Naming, by-name
selection, animation-name fallback, diagnostics, and debugger display use that
value; there is no parallel native name store.

Entity's `mask`, `collisionMask`, and `sensorMask` are source-owned integer
fields, initially zero. Native setters/getters, generated accessors, typed
source members, and legacy contexts share those values. Body generation uses
`mask` as the category and the other two masks for solid/sensor shapes; a zero
filter mask omits that shape. Integer bit patterns, including negative values,
are preserved.

Mask assignments alone do not invalidate or rebuild a body. Changes apply at a
later body creation/rebuild, including one requested through the unchanged
`Entity::invalidatePhysicsBody()` host API. Body shape/type/dimensions,
invalidation flags, and resource ownership remain unchanged.

Entity body configuration and its private rebuild flag are source-owned.
The source `setNoBody`, `setCircleBody`, and `setRectangleBody` methods are also
used by the existing C++ setters and legacy entry points. Read-only source
properties expose `bodyShape`, `bodyType`, `bodyWidth`, `bodyHeight`, and
`bodyRadius`; the native getters read those same values. `BodyShape` is declared
alongside `body` in `body.nomad`, preserving native shape values `1`, `2`, and `3`
for None, Rectangle, and Circle. Standalone hosts compile these declarations
with Entity; no native body bindings are needed for source-only configuration.

Selecting no body again is a no-op. Circle/rectangle methods always request a
rebuild, preserve unused dimensions, and do not validate dimensions early.
Native PhysicsBody creation, validation, replacement, and destruction still run
at the existing synchronization boundary. A failed build leaves the rebuild
request pending. Layer changes, scene/removal ownership, mask-write timing, and
native hit-testing formulas are unchanged.

`Runtime::getScriptBindings()` provides the shared binding cache; Game no longer
owns a separate cache or exposes `getScriptBindings()`. `Game::getVirtualMachine()`
and `getInterpreter()` borrow the host-provided execution VM and its facade.
Calls using either must not outlive the Game or access its VM concurrently. Entity
construction invokes the actual Nomad Entity, `PointF`, and `RectangleF`
constructors: one RectangleF and three PointF values per entity. Missing geometry types
or constructor overloads produce compilation diagnostics for the Entity source.
C++ coordinate and size access executes the ordinary Nomad property accessors on
the host's VM. Generated
geometry bindings require the exact stored-field layout; regenerate them after
adding, reordering, or changing geometry fields.

`Entity::getPosition()`, `getSize()`, `getPreviousPosition()`, `getVelocity()`,
`getDestination()`, and `getSpriteAnchor()` return independent `PointF` snapshots, not live views or
mutable aliases. Position retains its existing anchor/body-coordinate meaning;
these values are not sprite or collision bounding boxes. Existing coordinate
setter, movement-destination, and size behavior is unchanged. Rebuild native C++
consumers for these constructor and accessor changes.

Entity's source `spriteX` and `spriteY` fields are initially zero and share their
values with native anchor accessors, rendering, and legacy context APIs. Source
`setSpriteAnchor` accepts two floats or a PointF; generated calls use
`invokeSetSpriteAnchor(machine, ...)`. Anchor changes do not move the entity,
change its destination, or replace native sprite/animation resources. The C++
`getSpriteAnchor()` now returns an owning value instead of a borrowed reference.
There is no extra PointF construction per Entity.

Entity's writable source properties `animationName`, `animationVariant`, and
`animationDirection` share the values used by native and legacy context APIs.
Only changed text requests deferred lookup. An empty animation name uses the
entity's name at lookup time; changing the entity name alone does not request it.
Both native `playAnimation` overloads continue to request lookup even for an
unchanged variant.

`Entity::getAnimationName()`, `getAnimationVariant()`, and
`getAnimationDirection()` now return owning `NomadString` snapshots rather than
borrowed references. Previously returned values remain unchanged after later
property writes or entity destruction. Rebuild C++ consumers for these return
type changes.

Entity's `animationDuration`, `animationRepeat`, and `animationReverse` are
source-owned fields, initially `1`, `true`, and `false`. Native setters/getters,
generated accessors, typed source references, legacy contexts, and both native
`playAnimation` overloads share those values.

Control writes do not reset the active frame countdown, restart an animation,
or request resource lookup. Duration changes apply when the countdown next
reloads, including changes made by a completion callback before that reload.
Zero/negative durations remain allowed. Frame counters, resource lookup,
callback storage/dispatch, and native playback behavior are unchanged.

Source Entity requests use `playAnimation` and `playAnimationThen`, exposed as
`invokePlayAnimation(machine, ...)` and `invokePlayAnimationThen(machine, ...)`
by generated bindings. The latter accepts `game_EntityCallback`. The Entity
retains one completion callback; requests without a callback clear it.
Dispatch retains the active callback through its return, even if it replaces
or clears the stored value. Detachment releases the stored callback through the
existing Entity field-storage cleanup.

The native `Entity::setOnAnimationEnd` and `playAnimation` overloads continue to
accept `ClosureRef` or `CallableId`. Callable IDs are converted using the
receiving runtime's existing closure-capture rules. Both forms must have the
same parameterless, void-returning signature already required by Nomad;
incompatible signatures or runtimes are rejected before replacing the callback.
Use `CallableId::INVALID` or an empty `ClosureRef` to clear it.

The unused callable-ID-only `Entity::getOnAnimationEnd()` is removed. Trusted
hosts can inspect the complete source-held value through the generated
`Entity::getOnAnimationEnd(machine)` binding instead. Rebuild native
consumers for this API change.

The generated `Entity` handle exposes the same stored `rectangle`,
`previousPosition`, `velocity`, and `destination` values. Struct getters return
independent inline values; use their generated setters to write a changed value
back. Direct backing-field writes do not update movement destinations or mark
position/velocity for physics synchronization. Use coordinate properties and the
tracked movement methods when those side effects are required.

The source `setVelocity` and `move` overloads accept either two floats or a
PointF. Generated C++ calls use `invokeSetVelocity(machine, ...)`,
`invokeSetVelocityX`, `invokeSetVelocityY`, `invokeMove`, and `invokeStopMoving`.
The generated `setVelocity(machine, point)` remains the raw stored-field setter;
it is not the tracked `invokeSetVelocity` method. Native Entity setters/move
controls call the same source implementations without constructing replacement
Points. Cardinal/angle conversion remains a native adapter.

Tracked pair setters refresh physics only when coordinates differ; axis setters
always refresh. Move and stop cancel active move-to motion, while velocity setters
do not. The destination, speed, and retained arrival callback are not cleared by
cancellation.

Move-to setup and steering execute Nomad methods through the host VM.
`Entity::update` keeps the inactive-request gate and runs steering after the
existing update systems/callbacks. Arrival callbacks are stored as
`game.EntityCallback` delegates. Completion clears the active movement before
dispatch but retains the callback and its captures until replacement or entity
destruction. A callback can start a new movement without the previous completion
overwriting it.

Native `Entity::moveTo` overloads accept an optional `ClosureRef`; the callable-ID
overloads are removed. Create a closure with `machine.createClosure(runtime, id)`
when starting from a compiled function ID. The legacy context `moveTo` and
`moveToThen` entry points retain their coordinate forms. Frame scheduling and dispatch still use
the arriving entity's game VM, scene/entity context, and cleared `other`
selection, while preserving the callback's lexical captures. Callback failures
propagate without automatically retrying the completed request.

The generated `invokeMoveTo(machine, ...)` overloads accept coordinates or a
generated PointF and a speed, without a callback.
`invokeMoveToThen(machine, ...)` accepts the same destinations and speed followed
by a `game_EntityCallback` value. The reusable source delegate is named
`game.EntityCallback`; the former `game.EntityArrival` name is removed.
The former private `beginMoveTo` method and generated
`invokeBeginMoveTo` API are removed. Native movement forwarders use the same
source implementation. See [entity movement](nomad-game.md#entity-movement) for
typed and legacy context calls.

`invokeAdvanceMovement(machine, framesPerSecond)` exposes private steering to
trusted hosts. Steering
returns the completed delegate, or an empty delegate when no callback is due;
it does not invoke the callback. A default-unbound delegate also represents no
callback. Use the native `Entity::moveTo`/`update` APIs for scene-created entities
when game-context dispatch is required.

The same generated handle exposes stored `paused`/`speed` fields and the Nomad
`invokePause(machine)`/`invokeUnpause(machine)` methods. Native `Entity::setPause` and generated
`setPaused` update only the stored state; they do not force a physics velocity
refresh. Native and generated pause/unpause methods also schedule the body's
velocity change while preserving the stored velocity. Both move-to overloads
store their speed in the source field; subsequent native or source speed changes
affect the active movement on its next update. These source members need no
additional native implementation bindings.

Scene or entity removal releases its stored fields, including owned strings and
objects. Retained references cannot access those fields after removal. This does
not guarantee release of temporary values evaluated by a later failing compiled
method.

Object-script file bodies must still be invoked explicitly by the host; the game factories and
project directory configuration do not yet enable them automatically.
Remaining `scene.*`, `this.*`, and `other.*` context APIs stay separate.
Scene name, ordering, tint, and camera access use the explicit Scene members
described above.
The `x`, `y`, `width`, and `height` properties are ordinary Nomad members of
`Entity`. Source name, filter, body configuration, presentation, geometry/vector,
pause, speed, sprite-anchor, and animation-control state is shared with native accessors and existing legacy contexts. Other engine
state and callbacks have not yet been migrated.
Do not switch existing entity initializer files to object scripts until their
engine members and factory binding have been migrated.

Named `fun` declarations become methods shared by all scripts targeting the same
class. They use typed headers and ordinary overload/conflict rules, cannot
introduce fields, and require explicit receiver calls such as `this.moveHome`.
Inline callbacks retain the existing receiver-capture behavior. Object scripts
and their methods are not free-function callback names.

Select a file initializer with `Runtime::resolveMethod`, using its receiver type
and source identity, then invoke the result through `Interpreter::runObjectMethod`
with an initialized receiver. Filename-qualified entries are currently exposed
for host initializer selection; game factory binding and bound named-method
callbacks are not supplied by this compiler/embedding increment.

Custom statements register with
`registerParseStatementFn(name, availability, parser, preParser, blockMode, blockClassifier)`.
The required `StatementAvailability` is `Compiler`, `Interpreter`, or `Both`;
dispatch rejects a statement in an unavailable mode before calling its parser.
The optional pre-parser receives `PreParsePhase::Declarations` first, then
`PreParsePhase::Signatures`. Publish early type/namespace declarations in the
first phase and resolve signatures in the second without registering declarations
again. Interpreter-only statements do not run pre-parsers during compilation.
Object-script declaration pre-parsers can receive a null callable in the
declarations phase; their receiver-bound callable is available for signatures.
Statements default to `StatementBlockMode::None`. Use `Statement` for a block
opened at the start of a line, or `Inline` for a block that can start anywhere
on the line, such as a callback. Each opening requires a matching `end`.
The optional `StatementBlockFn` classifier receives the complete current line
through a read-only `Tokenizer` and returns whether that occurrence opens a
block. Block discovery does not advance the tokenizer; classifiers must not
consume input. Compiler declaration scans and language-server source scans use
these registrations.
The enums and callback types are declared in `<nomad/compiler/Parser.hpp>`.
Parser and AST callbacks receive a `ScriptCallableBase*`, so the same callbacks
can work with script functions, methods, and constructors. The interface exposes
parameters, local variables, captures, source locations, and compilation ranges;
it does not make a method or constructor a free function.

Custom AST nodes that use the current receiver report that through
`AstNode::usesReceiver()`. Composite nodes include receiver dependencies from
their children. This query must be syntax-only and must not require resolved
types; it is used after parsing to classify source methods.

`createFunction(context, scriptId, functionName)` creates a declared or generated
function within an existing script. Obtain the script ID with
`getScriptId(functionId)`. Function creation uses the script's source name and
text and reports name collisions to the supplied context.

For disk input, call `loadSourcePaths(paths)` with a vector or span of filesystem
paths, then register the returned batch.
Each directory is a separate compile root; relative paths become dotted script
names. Individual files use their filename stem. Discovery ignores non-`.nomad`
files, skips symbolic links within directories, and visits at most ten directory
levels, counting the root. Scripts are sorted by script name and source name.
Filesystem failures are diagnostics, including inaccessible paths and failed
reads; they prevent compilation rather than silently compiling an incomplete
project.

For editor buffers, pass a span or vector of `ScriptSource` overrides as the
second argument to `loadSourcePaths(paths, overrides)`. Matching buffers replace
disk snapshots **before their contents are read**, so a locked disk file does
not block analysis. An explicit missing `.nomad` file also uses its matching
buffer without a missing-path error. Other loading failures are still reported.

File-backed overrides match by absolute `filePath` with canonical parent
directories, not by `scriptName` or `sourceName`. Relative paths use the current
working directory. Matching is case-insensitive on Windows and case-sensitive
elsewhere. Directory aliases are resolved; hard links and filesystem
case-sensitivity settings (including case-sensitive Windows directories) do not
change this identity policy.
The caller decodes document URIs into filesystem paths.

A discovered file keeps its disk-derived script name and takes the override's
complete `SourceText`, including its diagnostic name and backing path. Unmatched
overrides, including untitled and not-yet-saved scripts, are added using their
explicit script names. The caller is responsible for project membership and
naming those scripts; overrides are not restricted to the supplied disk roots.
Duplicate file identities or duplicate untitled `sourceName` values produce
loading errors, not last-write-wins behavior. Different documents with the same
script name remain ordinary compiler collisions.

Use `loadSourceRoots(roots, overrides)` for owner-aware loading or
`ModuleHost::loadSources(paths, overrides)` to combine application paths and
configured module roots. Module ownership takes precedence over overlapping
application roots. A discovered or unsaved module file receives its
owner-qualified identity regardless of the override's supplied script name.
Repeated disk paths are deduplicated; conflicting module ownership and module
dotted-name collisions are loading errors.

Every module contributes its fixed, optional `<module-directory>/scripts` root,
including programmatic `ModuleManifest` descriptors. Module manifests cannot
configure that directory. A missing directory contributes no sources; a
non-directory path is an error. Application script roots remain configurable.

```cpp
const std::vector<nomad::ScriptSource> buffers{
    {"entities.player", {"editor:player", unsavedText, playerPath}}
};
const auto batch = nomad::loadSourcePaths(scriptRoots, buffers);
const auto result = nomad::compileSources(batch, compiler, nomad::CompilationTarget::Analysis);
```

The loader returns owned, sorted snapshots without changing the disk or buffers.
Rebuild a batch with the latest buffers for each analysis; remove an override
when its document closes to use disk text again. Document versions, project
association and stale-analysis rejection belong to the editor adapter, not the
compiler. `compileSources(batch, compiler, target)` accepts snapshots without
reading their backing files; configured source roots can contribute additional
scripts. Loading warnings permit compilation; loading errors stop it before
parsing. Create and configure the runtime and compiler explicitly, then use
`compileSources` with `CompilationTarget::Analysis` for analysis or
`CompilationTarget::Executable` for executable output. For module-aware
compilation, use the module host's compilation API so its configured compiler
and module lifecycle are preserved.

## Source Sprite descriptors and publication

The game module's ordinary `Sprite` class stores its writable `name`, `texture`,
`source`, and `frame` fields. `source` and `frame` are integer `Rectangle` values;
`width` and `height` are read-only source properties derived from the logical
source rectangle. The constructor is private to Nomad callers and available to
trusted generated bindings. There is no separate native metadata store.

Native `Sprite` construction takes `Game&`, a name, a real `TextureRef`, and the
two native integer rectangles. The Game must have an attached execution VM and
the compiled game module declarations, including `Sprite`, `Image`, and
integer geometry, matching the generated bindings. Bind native implementations
before use. Construction executes the actual Nomad Sprite constructor.

Native `getName`, `getSource`, `getFrame`, and `Entity::getSpriteName` now return
owning snapshots rather than references into metadata storage. The native
Sprite retains a generated descriptor handle and borrows its Game only for
calls; native Sprite pointers must not outlive that Game or its script-state
shutdown. Use `getDescriptor()` to copy the generated handle for Nomad arguments
or longer-lived metadata access:

```cpp
const auto descriptor = sprite->getDescriptor();
const auto value = descriptor.toValue(machine);
```

The handle and Nomad values reference the same object. Source edits are visible
to native getters, lookup, and rendering. `getTexture()` still returns a borrowed
native texture pointer. Retained descriptor handles can read metadata after Game
shutdown using a live VM of their Runtime; their texture reports invalid.
The Runtime must outlive all such script objects and handles.

Standalone hosts compile executable declarations normally, check the
`CompilationResult`, bind the Game APIs, and attach their VM with
`Game::setVirtualMachine(machine)`. They can then call `Game::loadSprites()`
before initializing application scripts or executing the entry.
`Game::prepareScripts` and its compilation callback are removed.

ModuleHost performs VM attachment and application sprite loading in the Game
module's pre-run callback. Loading and GPU upload are sequential with ordinary
host compilation. Every descriptor is constructed on the calling thread before
either catalog is committed. Publication does not initialize application hubs
or execute the entry script. Failed compilation prevents pre-run; failed sprite
loading prevents script initialization and execution. Compiler and resource
failures are no longer combined into one parallel-preparation error.

For manual batches, `ResourceManager::preparePackedSprites` and
`prepareSpriteRoots` return a `PreparedSpriteBatch` owning staged textures and
plain metadata. Neither changes the catalogs. `publishPreparedSprites` consumes
the batch after compilation and commits only when all descriptor construction
and capacity reservation succeeds. Dropping a batch releases its staged
resources. `registerPackedSprites` performs the two operations synchronously
for an already prepared host. The former immediate `loadSpriteRoots` API is
replaced by the explicit prepare/publish boundary.

Script-state shutdown releases catalog descriptors before Runtime metadata is
destroyed and clears cached animation pointers to them. It does not change the
existing texture invalidation boundary or retain the Game through a descriptor.
Rebuild native modules and embedding callers for these API changes.

## Source Animation descriptors and native frame views

The game module's ordinary `Animation` stores writable `name`, `variant`,
`direction`, and `frames:Sprite[]` fields. `frameCount` is a read-only view of
the current array length, and `nameIs` compares the current keys. Source
construction is private; trusted generated bindings can construct descriptors.
The array uses the existing `Array1dObjectRef` marshalling.

Native `Animation` construction now takes `Game&` before its key strings and
frame vector. It copies references to the supplied Sprite descriptors into an
ordinary array, not their C++ adapter addresses. Uncatalogued Sprite values are
supported, and destroying an input adapter does not invalidate its frames.
`getName`, `getVariant`, and `getDirection` return owning string snapshots.
`getDescriptor()` exposes the same object used by native readers and playback.
No native key or frame-order mirror is kept.

Native `Animation::getFrame` and `getLastFrame` return `std::optional<Sprite>`.
A present value is an owning thin view of the selected source Sprite; an
out-of-range index, empty list, or unfilled element returns `std::nullopt`.
`Sprite(Game&, const generated::game::Sprite&)` creates such a view without
copying metadata or allocating another source Sprite.

`Entity::setSprite` retains its input descriptor rather than borrowing the
input adapter. `getSprite()` still returns a borrowed `const Sprite*`, now to
the entity's selected view; use it only until selection changes or the entity
is destroyed. Compare `getDescriptor().getObject()` to test shared Sprite
identity, not the C++ adapter addresses.

Native Sprite/Animation views borrow their Game for calls. They do not retain
the Game or a VM and must not be used after Game/script-state shutdown. Copy
generated descriptor handles for metadata that must survive shutdown, and
keep their Runtime alive. Their textures report invalid after Game teardown.

The existing manager preserves successful cache identity, exact prefix lookup,
lexical frame ordering, and missing-prefix diagnostics. Cached frame arrays are
not rebuilt when the sprite catalog changes. Native playback reads the current
array on frame selection. At the next active update an empty list hides the
sprite and freezes its frame/countdown state without notifications or clearing
the selected animation. Repopulation resumes that state. Callback-driven empty
lists are checked before countdown reload. Nonempty playback ordering and
completion dispatch are unchanged.

## Native texture references

Native `Texture` uses `TextureRef` for strong ownership.
`TextureManager::createTexture` and `FontObject::generateTexture` return owned
references; keep these results directly rather than placing them in a
`std::unique_ptr`. Catalog lookup and Canvas rendering still use borrowed
`const Texture*` pointers, which do not extend the texture's lifetime.

Texture creation identifies its owning `Game&`. When adopting an existing SDL
texture, pass an owning `SdlTexturePtr` and the Game whose renderer created it.
Null textures and textures from another renderer are rejected; ownership is
cleaned up if adoption fails.

Strong references keep the texture object and its name/dimensions alive, not
the Game or renderer. `getValid()` reports whether the GPU texture is available.
Game shutdown invalidates catalog and transient textures, including generated
text textures, before the renderer is destroyed. Retained references then
return false from `getValid()`. `getName()`, `getWidth()`, and `getHeight()` remain
readable; `getSdlTexture()`, `lock()`, `unlock()`, and `setPixel()` throw
`ResourceException`. Releasing the last reference after shutdown is safe.

Temporary textures are released when their last reference is dropped; the
Game does not retain every generated text texture until shutdown. While valid,
creation, GPU use, and final release follow SDL's existing rendering-thread
requirements. Retained invalid texture objects still count in
`system.objectCount`; that count does not measure GPU allocations.

Compile the game module's `foreign class Image` declaration and bind its
generated direct-native members before exposing textures to Nomad. ModuleHost
does this automatically. `Game::createForRuntime` and `Game::createHeadless`
register the native type factory before source compilation.

Standalone hosts without a Game register
`generated::game::registerImageType<nomad::Texture>(runtime)` before compiling
the game declarations, then call `bindGameTypes(runtime)` afterward.
The four source properties are read-only: `name:string`, `width:int`,
`height:int`, and `valid:bool`. The foreign class declares no constructor;
neither source code nor generated C++ handles can construct a separate Image.

Wrap the existing native object instead of constructing a separate resource:

```cpp
const nomad::generated::game::Image view(machine, texture.get());
const auto argument = view.toValue(machine);
```

Here `texture` is a `TextureRef` and `machine` belongs to the runtime containing
the compiled game declarations. The generated handle and Nomad arguments retain
the same object. Source property reads and generated getters continue to work
with a caller VM after Game shutdown; validity becomes false but metadata is
preserved. These metadata getters do not create or retain a Game/renderer.
They reject a fabricated source object that is not backed by a native texture.

`game.loadImage` returns this same kind of Image handle rather than an integer
ID. `TextureManager::registerTexture(name)` returns a `TextureRef` retained in
the existing native catalog. C++ Texture remains the resource implementation;
Nomad `Image` replaces `Texture` as its source-facing type, including Sprite's
texture parameter. Rebuild C++ consumers for the renamed generated bindings and
object-returning loader signatures.

## Persistent interpretation

`Interpreter` is a non-owning facade over a caller-owned mutable
`VirtualMachine`. A `const Interpreter` keeps the same VM binding but does not
make that VM or supplied contexts and receivers read-only. Execution methods
remain callable through a const facade, and `getVirtualMachine() const`
intentionally returns the borrowed mutable `VirtualMachine&`.
The VM must outlive the interpreter, and the interpreter must outlive its
contexts and receiver wrappers.

```cpp
#include <nomad/interpreter/Interpreter.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/Type.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <iostream>

void interpretInput() {
    auto runtime = nomad::Runtime::create();
    auto machine = runtime->createVirtualMachine();
    const nomad::Interpreter interpreter(*machine);
    nomad::InterpreterContext context(interpreter);

    if (!interpreter.execute("score = 10", context) ||
        !interpreter.execute("score + 5", context)) {
        if (const auto error = context.getFirstError()) {
            std::cerr << error->message << '\n';
        }

        return;
    }
    const auto* result = context.getResult();
    std::cout << result->getType()->toString(result->getStorage().data()) << '\n';
}
```

`execute(source, context)` accepts assignments, supported function calls, and
multiline `if`, `while`, `until`, `do`, and `for` statements. It also accepts a
single expression, empty input, and void calls. This is the single general
source-execution API; the former public `evaluateExpression` API has been removed.
Use `context.getResult()` for the owned typed result, including a void value when
the input produces no value. A standalone single-line call preserves the selected
overload's result regardless of registration order. A selected void overload is
valid as a statement, but not where a value is required. Each call clears the
context's previous result and diagnostics. Syntax, type-resolution, and execution
failures return `false` with diagnostics and no result.

The `SourceText` overload uses its name for input diagnostics:

```cpp
const nomad::SourceText input{"console:input", "score + 5"};
const auto succeeded = interpreter.execute(input, context);
```

The string overload preserves the existing context source name. Interpretation
continues to share the compiler's tokenizer, parser, and type resolver; it does
not register input as a compiled function. Declarations, `return`, assertions,
and inline callbacks remain unsupported by the interpreter. Loops execute
synchronously on the caller's thread.

Resolved AST nodes can also be evaluated directly. `Expression::evaluate`,
`Statement::evaluate`, and `StatementList::evaluate` return owned
`InterpreterValue` values rather than publishing intermediate values through
the context. Expressions return their value, assignments return the assigned
snapshot, and statements without a value return typed `void`. Statement lists
return the last executed statement's value. `ArgumentList::evaluate` returns
owned arguments in logical parameter order after evaluating them right-to-left.

Direct AST evaluation throws on execution failure. `execute` converts those
failures to diagnostics and publishes the final successful result in the
context; explicit host callers can publish a returned value with
`context.setResult(value)`. Struct values retain independent storage, without
interpreter return-destination forwarding or RVO. Bindings, diagnostics, and loop
control remain in the context. Property/indexer assignments preserve their
receiver and right-hand-side evaluation order.

Publishing an lvalue with `setResult(value)` copies it; publishing an owned
temporary or `std::move(value)` transfers its ownership into the context.

Call and constructor arguments evaluate right-to-left, matching compiled code;
method receivers still evaluate before their arguments. This also applies to
existing scalar interpreter calls, which previously evaluated arguments
left-to-right.

Loop bindings are ordinary mutable locals or compatible parameters and remain
available after the loop. Frame-backed interpretation can reassign script
parameters without replacing the caller's arguments; their declared types remain
fixed. Callback captures retain the values present when the callback was created.

Use `hasError()` to check for errors and `hasWarning()` to check for warnings.
Warnings alone do not indicate failure. To display all diagnostics from the latest
evaluation, iterate over `getDiagnostics()`:

```cpp
const auto succeeded = interpreter.execute(input, context);
for (const auto& diagnostic : context.getDiagnostics()) {
    std::cerr << nomad::formatDiagnostic(diagnostic) << '\n';
}
if (!succeeded) {
    return;
}
```

`getFirstError()` returns an owned `std::optional<CompilerDiagnostic>` containing
the complete first error, or `std::nullopt` when there are no errors. The snapshot
remains valid after context diagnostics are changed or cleared. Save the returned
optional when inspecting several fields rather than requesting repeated copies.
Each new evaluation clears previous diagnostics; inspect or copy them before
executing more input. Call `clearDiagnostics()` to dismiss both errors and warnings
without starting another evaluation.

`resetEvaluation()` clears diagnostics, releases the current result, and resets
loop control. It preserves variables, parameters, receiver bindings, and active
evaluation lifetimes. Use the individual clear methods when only part of that
state should be discarded.

For parsing an expression in statement position without execution,
`parser::parseStatementExpression(context, callable, tokens)` parses from the
current token, requires end of line, and permits void member calls. Syntax errors
return null with context diagnostics. The caller chooses between this operation
and statement parsing; resolution and evaluation are separate operations.

`Tokenizer(context, sourceName, source, firstLine)` accepts an optional one-based
source-line origin, defaulting to 1. Diagnostics and `getLineIndex()` use mapped
source coordinates; `getLineCount()`, `getLine()`, and `getSource()` describe only
the supplied text. Before advancement and after `reset()`, the line coordinate is
`firstLine - 1`. Invalid origins or overflowing line ranges throw
`std::invalid_argument`. No leading blank lines are needed for source fragments.

`InterpreterContext::addError(message)` appends a general error using the
context callable's source path and unspecified line/column positions. It does
not replace earlier diagnostics. Use `addDiagnostic(diagnostic)` when the
severity or other diagnostic metadata needs to be supplied explicitly.
The former `setError()` and `clearError()` names have been removed; update C++
callers to `addError()` and `clearDiagnostics()`.

`reportInputError(source, message)` appends an error using `source.sourceName`
and unspecified line/column positions. It does not clear existing diagnostics,
results, or loop control.

`copyCompilerDiagnostic(diagnostics, sourceName)` appends independent copies of
compiler diagnostics in reporting order, using the supplied input source name.
Severity, message, line, column, code, and subject are preserved; the originals
are unchanged.
Existing context diagnostics are retained, and an empty input adds nothing.

Compiler diagnostics default to `CompilerDiagnosticCode::General`. Unresolved identifier
expressions report `CompilerDiagnosticCode::UnknownIdentifier`, with the identifier in
`subject`; their ordinary compiler message remains unchanged.
`CompilerContext::addDiagnostic(diagnostic)` and `addDiagnostics(diagnostics)`
copy the complete metadata and update severity counts. `addError(...)` and
`addWarning(...)` add ordinary general diagnostics without inferring a code from
their wording. The compiler context's `getFirstError()` also returns an owned
optional diagnostic snapshot. Text formatting of diagnostics is
unchanged. C++ hosts using the extended diagnostic structures must be rebuilt.

Results are owned by the context. Copy a result using `InterpreterValue` if it must
survive another evaluation; do not free the context's result manually.
`listVariables()` lists interpreter-owned variables, not borrowed frame slots.
Different contexts have independent interpreter variables even when borrowing
the same VM. Access to a shared context or VM must be serialized by the host.

### Struct construction, calls, and frame inspection

The interpreter can construct registered structs and pass or return complete
struct values through native and compiled script free functions. For example,
`point = new Point 3 4` runs the registered initializer and selected constructor;
`copy = transform point` passes an independent struct copy and owns the returned
value. Struct constructor parameters may themselves be structs. Class
constructors can also accept struct arguments.

The interpreter can also read and assign complete struct values supplied by the
host or present in an active compiled script frame. For example,
`copy = point` creates an independent field-wise copy, and
`point = point` safely preserves the value. Contained class references retain
their ordinary reference semantics. Empty structs remain typed values even
though they occupy no slots.

Empty constructors and calls still execute their side effects. Returning an
empty struct retains its type without a slot pointer. A function call used as a
statement releases its result, including owned fields in a returned struct.
All calls execute synchronously; suspension and resumption are not supported.

Include `<nomad/interpreter/InterpreterValue.hpp>` to use immutable interpreter values
independently of an interpreter context. `InterpreterValue(type, storage)` copies a
`std::span<const RuntimeValue>` containing
exactly `type->getSize()` contiguous slots. The type's layout must be finalized.
`getStorage()` borrows the complete owned value. Copies own separate slot
storage; moving a value preserves its slot addresses. The runtime and type
metadata must outlive the value. Every value owns contiguous storage sized to
its type: scalars occupy one allocated slot, structs occupy their complete field
layout, and empty structs and void values allocate no slots. `getValue()`
provides checked scalar access, while `getStorage()` exposes the complete value.
Void and moved-from values have no scalar slot; calling `getValue()` on them
throws `std::invalid_argument` rather than returning a placeholder.

An `InterpreterValue` has no field setters or writable storage views. Copy/move
assignment replaces the complete value; it does not edit its fields. Struct
copies have independent storage. Strings and class references are retained for
the value's lifetime; referenced class objects retain their normal mutable
reference semantics.

`Interpreter::getVariable(receiver, variable)` returns an owned field value
without modifying the receiver. It accepts either:

- A runtime-local `MemberVariableId` for a direct stored field of the receiver's type.
  An ID for a nested field cannot be applied directly to its outer struct.
- A `NomadStringView` containing a field name or dotted path, such as `"leaf"` or
  `"leaf.number"`, relative to the supplied receiver.

The receiver and every intermediate owner must be structs. Nested structs copy
by value; strings and class-valued fields retain reference semantics. Class
references can be read or replaced as final fields, but paths cannot traverse
class objects or native accessors yet. Empty fields return their type and an
empty storage view without a slot pointer.

For example:

```cpp
const Interpreter interpreter(*machine);
const auto leaf = interpreter.getVariable(rootValue, "leaf");
const auto number = interpreter.getVariable(leaf, numberVariableId);
```

Unknown names, invalid or wrong-owner IDs, empty paths/segments, and non-struct
owners throw `std::invalid_argument`. Failed copying releases partial results
and leaves the receiver unchanged. Reads require no interpreter context and do
not change a context's result.

`Interpreter::setVariable(structType, storage, variable, value)` updates
borrowed mutable struct storage. The span must contain exactly
`structType.getSize()` slots; empty structs use empty spans. The selector accepts
the same direct IDs and field names/dotted paths described above. The replacement
must have the final field's exact type.
Only the selected field is copied and replaced; unrelated fields are not copied.
Copying completes before the previous field value is released, including for
self-assignment. A failed field copy leaves that destination unchanged.
Invalid selectors, mismatched value types, and incorrect span widths throw
`std::invalid_argument` before replacement. Both selector overloads check the
receiver's span width before resolving the property, so an incorrect width takes
precedence over selector and replacement-type errors. The caller must keep the
borrowed storage alive throughout the operation. This overload returns no value and
does not change context results or immutable snapshots.

The functional `setProperty(InterpreterValue, property, value)` overloads have
been removed. Update callers to operate on explicitly owned mutable storage;
`InterpreterValue` remains an immutable snapshot. No replacement-value wrapper
is provided.

Use the span overloads of `InterpreterContext::setVariable(name, type, storage)`
and `setResult(type, storage)` for structs. Both copy the complete value before
releasing what they replace, so their own storage can be supplied as the source.
`setResult(const InterpreterValue&)` likewise takes an owned copy.
`getVariableStorage(name)` and `getVariableStorageById(variableId)` borrow
complete variable storage; `getResult()->getStorage()` borrows result storage.
Name-based variable access also resolves parameters in a frame-backed context.
The `ById` accessors take variable IDs from the context's callable metadata;
parameter IDs are separate and use `getParameterStorage(parameterId)`.
Use names for host/console bindings and resolved IDs when the variable is
already known. `setVariable(name, type, storage)` can create or retype
context-owned bindings; it is not just a writable ID-based slot accessor.
Variable and parameter read accessors return read-only slot views.
`getMutableVariableStorageById(variableId)` and
`getMutableParameterStorage(parameterId)` require a mutable context and expose
the same live slots for writes. Read-only views are not snapshots: they observe
changes made through writable storage, without copying or retaining values.
Assignments to an existing context-owned variable of the same type preserve its
slot addresses and update its contents. Adding other variables does not relocate
those slots. Changing a variable's type or clearing it removes its old storage
from name/ID lookup. During evaluation, that storage remains alive until the
outermost evaluation exits; outside evaluation it is released immediately.
Replacing a result invalidates result views. Copy into an `InterpreterValue` when
an independent snapshot must survive those operations.

An empty view can mean either an empty struct or a missing variable; check
`getVariableType` or `getVariableTypeById` to distinguish them. Empty struct
views contain no slot pointer. The scalar constructors, setters, `getValue()`,
and `getVariableValue` accessors reject structs with `std::invalid_argument`,
including one-slot and empty structs; use complete storage views instead.
Incorrect view sizes also throw `std::invalid_argument` without replacing the
previous value.

Frame-backed contexts borrow locals and ordinary parameters from the active
script callable. `getParameterStorage(parameterId)` and the span overload of
`setParameter(parameterId, storage)` accept logical parameter IDs and select
their complete physical ranges, including when a native callback inspects the
enclosing script frame. Writes preserve declared types and affect the borrowed
frame, not the original caller's copied arguments. New interpreter variables
remain context-owned. Borrowed frame storage is valid only while that frame is
active; it must not be used after the frame returns.

`getMutableReceiverStorage()` borrows writable storage for the complete struct
receiver of an active method or constructor frame, including from an intervening
native callback.
It returns an empty view without a pointer for an empty struct. Calling it on
a non-frame context or a class/free-function frame throws `NomadBug`.
The interpreter can read `this` and its stored fields in such struct frames;
the resulting values are owned copies, not mutable receiver aliases.

### Mutable interpreter storage

Include `<nomad/interpreter/InterpreterStorage.hpp>` for an owning, mutable slot
buffer. `InterpreterStorage(type, source)` copies exactly `type->getSize()` slots
using the type's lifecycle operations. The type and finalized layout must remain
valid until the storage is destroyed. The owner is noncopyable and has a fixed
type; destruction releases its contained values.

`getStorage()` returns a const view; `getMutableStorage()` exposes the live slots
for borrowed receiver access. Their addresses remain stable for the owner's
lifetime. `assign(source)` replaces the contents without resizing the buffer.
Source and destination may overlap, including self-assignment. Copy failures
leave the destination unchanged; null types and incorrect view sizes throw
`std::invalid_argument`. Zero-sized structs retain their type with empty views
and accept empty assignments.

Use typed assignment or receiver operations when replacing reference-valued
slots so that their ownership is maintained. Constructing an `InterpreterValue`
from the const view creates an independent snapshot; neither snapshot contents
nor ordinary struct arguments become mutable aliases.

Context-owned variables use these buffers. Frame-backed variables continue using
VM storage, and published context results remain immutable `InterpreterValue`
snapshots. A borrowed receiver does not keep its backing owner alive: destroy it
before replacing or destroying that owner. Ordinary struct parameters and
published results remain independent snapshots.

### Advanced AST receiver access

`InterpreterReceiver`, `InterpreterObjectReceiver`, and
`InterpreterStructReceiver` are public AST evaluation types. Ordinary embedding
and invocation code continues to use `InterpreterValue`; receiver wrappers are
not required Interpreter inputs or results. Their headers are under
`nomad/interpreter/`.

`InterpreterContext::getReceiver()` returns the context's receiver wrapper, or
`nullptr` when there is no receiver. Active class and struct method/constructor
frames have wrappers, including empty structs. Receiver access validates that
the originating script frame is still active. The returned wrapper must not be
used after that frame or context ends.

The common API provides `getType()`, `getValue()`, `getMemberValue(member)`,
`setMemberValue(member, value)`, and `callMethod(methodId, arguments)`.
Reads and method results return owned typed values. Member
selectors are `MemberReference` values containing `MemberVariableId` or
`PropertyId`, or names/dotted paths. Paths traverse stored struct fields and
property-result snapshots. Source and method-backed native accessors borrow
the receiver; nested edits to a struct getter result remain temporary.
Direct object properties may also use raw native callbacks. Execution and
copy failures throw; general source execution reports them through diagnostics.

For a resolved AST receiver location, include
`<nomad/compiler/StorageLocation.hpp>` and call
`location.withReceiver(context, operation, prepare)`. The operation accepts an
`InterpreterReceiver&` and returns an owned `InterpreterValue`. The optional
preparation callback runs before the operation, after evaluating and retaining
any object owner or temporary root; use it to evaluate call arguments.
Context storage is checked again after preparation. Same-type assignments remain
visible, while an unassigned or retyped context root produces an exception before
method execution. Receiver and borrowed views must not escape the operation.
Ordinary AST evaluation still uses `Expression::evaluate(context)`.

Object owners and temporary backing storage remain alive until the operation
finishes. Context-owned struct storage and VM frames are borrowed, not retained.
Clearing or retyping a context-owned variable during evaluation retires its old
storage until the outermost evaluation exits, including failure paths. An active
receiver continues using that old storage without overwriting the new binding.
Nested interpretation does not release its caller's retired storage. Same-type
updates still modify the existing buffer in place. Variable names and logical
IDs remain stable; retired storage is not exposed by variable lookup/listing.
Contexts and borrowed VM frames must themselves remain alive.

Source execution, formatting, direct AST evaluation, and scoped storage-location
operations establish these evaluation lifetimes automatically. Hosts manually
holding context-backed receivers can keep the guard returned by
`context.beginEvaluation()` in a local variable to establish the same lifetime.
Its destructor ends that evaluation on normal return or exception. Create guards
through the context; do not manually call `endEvaluation()` while a guard is
active. Guards cannot be copied or moved, and the context must outlive them.
Views must not outlive the outermost guard. No variable renaming or logical-ID
compaction occurs.

`getMutableVariableStorageById`, `getMutableParameterStorage`, and
`getMutableReceiverStorage` provide the corresponding live context/frame views.
Frame-backed access performs the same frame validation as the const accessors.
An empty variable view can still mean a missing variable or a zero-sized struct;
query its type to distinguish them. These APIs do not change assignment ordering.

`Interpreter::createObjectReceiver(classType, object)` returns a
`std::unique_ptr<InterpreterObjectReceiver>`. The receiver retains the supplied
non-null object and releases that reference when destroyed; the caller's
reference is unchanged. The interpreter and type must outlive the receiver.
Value snapshots retain that same object, and field updates remain shared.
Strings are class types and use this factory too. A frame-backed object receiver
refers to the script frame's receiver even when a native callback temporarily
uses a different VM receiver. Directly constructed object receivers also retain
their objects.

`Interpreter::createStructReceiver(structType, storage)` returns a
`std::unique_ptr<InterpreterStructReceiver>` borrowing mutable storage. The
factory does not copy, retain, or free the struct's slots. Its interpreter, type,
and backing storage must remain alive, and the storage address must remain
stable until the receiver is destroyed. Updates through the receiver reach that
storage; `getValue()` returns an independent snapshot. Zero-sized structs are
valid: their storage pointer may be null, including when they contain zero-sized
stored fields.

Directly constructed `InterpreterStructReceiver` wrappers also borrow storage
using a struct type and live storage address. For a mutable temporary or private
copy, keep an `InterpreterStorage` owner alive separately. The wrapper never
owns or frees struct slots. Empty structs retain their logical type despite
requiring no storage slots.

For already resolved calls, `Interpreter::runFunction(functionId, arguments)`
and `Interpreter::construct(constructorId, arguments)` use the interpreter's
borrowed VM and take `std::span<const InterpreterValue>` in logical parameter order.
They dispatch native and compiled script callables and return an owned
`InterpreterValue`; no `InterpreterContext` is required or modified.
`runFunction` accepts any supported callable that does not require a receiver,
including auto-static class/struct methods. Methods that need an instance use
the typed object/struct method APIs instead.
Use a registered constructor ID for construction, including struct constructors
whose callable return type is void. Native class factories return the registered
constructed type, which can differ from their declaring type.

Arguments must belong to the VM's runtime and match the resolved signature's
type-acceptance and storage rules. Invalid IDs, receiver-required function calls,
wrong callable kinds, unresolved
signatures, uncompiled script bodies, and mismatched arguments throw
`std::invalid_argument` before execution. Execution and value-copy failures
propagate to the caller. Argument structs are independent copies; contained
class references retain their shared reference semantics. Results remain valid
after the interpreter, context, arguments, or VM are destroyed, provided the
runtime/type descriptors still exist.

Interpreter struct results are returned as independent values. The interpreter
does not forward caller destinations or apply return-value optimization to
struct storage.

Function calls restore the enclosing VM registers, frame, and running state on
return and exception unwinding. Native and script calls execute synchronously
for scalar and struct signatures. A nested invocation's `stop` does not stop
the enclosing VM. Host code that needs to stop that VM must call
`VirtualMachine::stop` explicitly after the interpreter call returns.
For captured functions, use the closure overload described below rather than
passing a function ID.
Fatal VM fault recovery remains unsupported.
Call `context.setResult(result)` explicitly to publish a returned value in a
context. The context no longer exposes function-execution or construction APIs.
The legacy `Runtime::executeNativeFunction` context adapter has been removed.
Use typed interpreter arguments for both scalar and struct calls. For example:

```cpp
const InterpreterValue argument(runtime.getIntegerType(), RuntimeValue{NomadInteger{25}});
const auto result = interpreter.runFunction(functionId, {&argument, 1});
context.setResult(result);
```

Host call failures propagate as exceptions instead of being converted into
context diagnostics by an adapter. The call APIs do not publish or clear
context results. Callers decide how to store returned values and report
caught exceptions.
The VM's raw scalar invocation API retains its aggregate-storage restrictions.

`Interpreter::runObjectMethod(receiver, methodId, arguments)` invokes a registered
native or compiled script method and returns an owned `InterpreterValue`.
Supply a typed receiver and arguments in logical parameter order; no context
is required, and results are published only when the caller stores them.
The overload `runObjectMethod(classType, object, methodId, arguments)` accepts a
raw object receiver and retains it for the duration of the call.
Receiver and argument types must match the method's signature and belong to
the interpreter's runtime. Invalid IDs/kinds, receiver types, argument counts
or types, null object receivers, and uncompiled methods throw
`std::invalid_argument` before execution.

This method API supports class receivers with scalar, reference, struct, or
empty-struct arguments and scalar, reference, struct, empty-struct, or void
results. Struct receivers use the separate `runStructMethod` entry points.
Source evaluation still evaluates the receiver first and arguments right-to-left.
Struct arguments and results own independent field-wise storage, including
nested structs. Empty structs retain their logical argument/result positions
without physical slots. Arguments are copied; mutations of referenced class objects remain shared,
including changes made before a method throws. Method results retain returned
objects and strings independently of the receiver, arguments, interpreter,
and VM, provided their runtime/type descriptors remain alive.

Method calls restore the enclosing VM frame, result/intermediate registers, and
running state on return and exception unwinding. All methods execute
synchronously, regardless of native/script implementation or scalar/struct
signature, including empty structs. Scalar-only native methods no longer
propagate `stop` across this interpreter API boundary. Direct bytecode execution
still honors `stop`; constructor execution is unchanged.
Execution and value-copy failures propagate to host callers; fatal VM fault
recovery remains unsupported. Property/accessor execution is separate from
this method API.

After method bodies have been compiled, interpreted source can use these
aggregate class methods for arguments, assignments, property reads on returned
structs, or discarded calls. Receiver objects are retained across argument
evaluation and invocation: clearing or replacing their former variable during
argument evaluation does not redirect the call or destroy the receiver.
Compiled source supports these struct-returning class-method expressions too,
including forwarded returns and temporary-rooted property reads.

For struct receivers, use
`Interpreter::runStructMethod(receiver, methodId, arguments)`. It accepts
complete typed arguments, including structs and empty structs, and invokes
native or compiled script methods. It returns a `StructMethodResult`, declared
in `<nomad/interpreter/Interpreter.hpp>`, containing:

- `receiver`: an owned copy of the updated struct receiver.
- `result`: the method's owned scalar, reference, struct, empty, or void result.

The method operates on a private receiver copy. Input struct fields and argument
copies are independent; contained class objects keep their shared reference
semantics. Even when a method returns `this`, the two returned structs have
independent storage. Empty structs keep their type without a storage pointer.
Both returned values can outlive their inputs, interpreter, and VM, provided
their runtime/type descriptors remain alive.

This API does not publish results or replace context bindings. For example:

```cpp
const auto invocation = interpreter.runStructMethod(receiver, methodId, arguments);
context.setVariable("value", invocation.receiver.getType(), invocation.receiver.getStorage());
context.setResult(invocation.result);
```

Receiver/owner and argument validation follows the typed method-call rules
above; a class receiver is not accepted by this struct-specific entry point.
Execution or copying failures throw without returning a replacement/result
pair. This is not a transaction for shared objects: mutations of contained
class objects remain visible even if the call fails.

Struct-method calls are synchronous, for either native or
script methods. They preserve the enclosing execution frame, current object
receiver, and result/intermediate registers. Fatal VM fault recovery remains
unsupported. This snapshot-based host API does not automatically replace
context variables.

### Borrowed struct-method invocation

`Interpreter::runStructMethod(structType, storage, methodId, arguments)` accepts
a mutable span containing exactly the struct's physical slots. It invokes the
method against that storage and returns only the owned method result.
`InterpreterStructReceiver::callMethod(methodId, arguments)` uses this live
invocation contract. There is no receiver copy or writeback step. Zero-sized
structs use empty spans and still execute their methods.

After struct declarations and method bodies have been compiled, interpreted
source can call methods on variables, frame locals, copied ordinary parameters,
`this`, nested stored fields, object-owned fields, and temporary structs.
For a `Counter.next` method that increments and returns `this.value`:

```nomad
c = new Counter
total = c.next + c.next
```

Each invocation updates `c` before returning its result: `c.value` is `2` and
`total` is `3`. Assignments such as `copy = c`, ordinary struct parameters, and
returned struct values still have independent storage.

Receiver expressions and object/temporary owners are evaluated once before
right-to-left explicit argument evaluation. Context-backed locations are
rechecked before invocation, preserving same-type argument changes and reporting
cleared or retyped roots without using an invalidated address. Object field
receivers continue using the evaluated, retained owner even when its former
variable is replaced by an argument.

Borrowed calls are synchronous. Mutations performed before a
method throws or its result cannot be copied remain visible; argument and result
cleanup and enclosing VM state restoration still occur. Source execution
reports failures as diagnostics and clears its published result, without
committing the failed assignment's target. Hosts must keep borrowed backing
storage alive throughout the method, including native reentry.

`listVariables()` displays struct type names rather than formatting their
fields. Stored fields can be read through struct variables, ordinary parameters,
borrowed struct `this`, class-owned structs, and temporary construction/call
results. For example, `copy = holder.value.point` owns a field-wise struct copy,
and `(makeOuter).point.name` retains the extracted string after releasing the
temporary root. Nested scalar/reference fields and one-slot/empty structs are
supported. Empty reads still evaluate their receiver's side effects. Contained
class references remain shared; their existing property/method APIs remain
available.

Stored fields rooted in named struct variables, frame locals/parameters,
struct `this`, class-owned structs, and temporary construction/call results can
be assigned, including nested fields and complete struct fields.
For example, `root.leaf.number = 31`, `root.leaf = source`, and
`this.leaf.text = "updated"` are supported. The RHS completes before replacement.
Copies remain independent, contained class references remain shared, and empty
field assignments still evaluate the RHS. Object and temporary owners are
evaluated once before the RHS and retained until the write finishes. Replacing
an owner variable during the RHS does not redirect the write to a new object.
Context-owned struct locations are rechecked after the RHS: same-type replacement
uses the current storage, while clearing or retyping the root reports a diagnostic
without committing the selected field. A temporary-rooted write changes only that
temporary, apart from contained shared class objects, and returns an owned
assignment value.

`InterpreterContext::setVariableProperty(name, property, value)` updates a
stored field in a named variable or frame parameter/local.
`setReceiverProperty(member, value)` updates a stored variable or accessor
through the active class or struct receiver wrapper. The named-variable setter
accepts a `MemberVariableId` or a stored-field path. The receiver setter accepts
a `MemberReference` containing `MemberVariableId` or `PropertyId`, or a
member name/dotted path.
Struct updates assign only the selected field in current storage, so unrelated
fields are not copied and field changes made during the RHS are preserved.
Failed field copying before replacement leaves that destination unchanged;
RHS side effects remain visible. Object updates affect the shared instance; native
accessor side effects are not rolled back. These setters do not change the
context's result; source assignment
statements separately publish their owned assignment snapshots.

Source and method-backed native struct-valued properties support typed interpreter/host
receiver access and compiled getter/setter calls. Struct captures, typed callback
invocation, and struct-aware format expressions are supported.

### Closure capture storage

Nomad callback parameters contain borrowed `Closure*` object values, not callable
IDs. For a normal callback parameter, use
`machine->getParameter(index).asObject<Closure>()`; construct a `ClosureRef` from
that pointer when retaining it beyond the native call. Do not pass callback
parameters to `getCallableIdParameter` or recreate their closures. Named and
inline callback arguments capture before the native consumer runs; forwarding
and copying retain the same closure and its original captures.

`Closure` derives from `NomadObject` and uses its reference-counting contract.
`VirtualMachine::createClosure` returns a `ClosureRef`, an alias for
`Reference<Closure>`. Copies retain the same closure; moves transfer the
reference. Copying a handle does not recapture or clone captured values.
Separately retained references keep the closure and its captures alive after
another handle is reset. Raw closure-pointer invocation APIs borrow the closure
for the call; keep a reference alive until the call finishes.

`Closure` owns one flat buffer containing complete captures in logical capture
order. Scalars/references occupy their normal slots, structs occupy all their
field slots, and empty structs remain logical captures without physical slots.
Struct snapshots have independent storage; contained class references retain
their ordinary shared semantics. A copied struct receiver is a value snapshot,
whereas a captured class receiver retains the same object.

`Closure(function, std::move(storage))` adopts a
`std::vector<RuntimeValue>` containing exactly the declared capture slots, with
valid owned values for those types. Ownership transfer is explicit: the
constructor now accepts an rvalue vector rather than copying an lvalue vector.
On successful construction, it takes the buffer without copying its slot values.
Null functions, unresolved/void capture types, and mismatched storage widths throw
`std::invalid_argument` before moving the buffer. A caller passing a named buffer
retains responsibility for its owned values if validation fails. The closure is
noncopyable; the function/type metadata and its owning runtime must outlive it.

- `getCaptureCount()` reports logical captures, not slots or parameter count.
- `acceptsArgumentCount(count)` checks the explicit argument count against the
  callable's parameters and the closure's capture count. It does not validate
  argument types, result support, runtime ownership, or compilation readiness.
- `getCaptureType(index)` returns the declared capture type.
- `getCaptureStorage(index)` borrows that capture's complete immutable slots.
  Empty captures return an empty span with no slot pointer.
- `getCaptureValue(index)` retains scalar/reference access. Any struct capture,
  including a one-slot or empty struct, requires `getCaptureStorage` and throws
  `std::invalid_argument` through the scalar accessor.
- Invalid capture indices throw `std::out_of_range`; they no longer return a
  placeholder value or null type.

`VirtualMachine::createClosure(runtime, functionId)` copies captures from the
enclosing active script frame using the declared physical local/parameter
offsets and borrowed receiver layout. The runtime must match the VM, the ID must
identify a script function, and captures must belong to that active parent.
Invalid requests fault explicitly rather than returning an empty closure.
Closure capture copies full struct values, preserves zero-slot capture
positions, and releases completed/partial copies when copying throws.

### Typed callback invocation

`Interpreter::runFunction(closure, arguments)` accepts a `const Closure&` and
explicit `InterpreterValue` arguments in logical parameter order. Do not append
capture arguments yourself. The interpreter supplies complete owned capture
copies after the explicit arguments and returns an owned typed result.
The closure's script function must be compiled and registered in the interpreter's
runtime. Invalid explicit counts/types, foreign closures, and uncompiled targets
throw `std::invalid_argument` without executing the callback.

Scalar/reference, empty-struct, and complete struct arguments/results are
supported. Explicit struct parameters and captured structs have independent
invocation storage. Modifying them does not replace the caller's value or the
closure's saved snapshot. Repeated invocation starts from the same captured
struct values; contained class objects remain shared, including mutations
performed before a callback throws. Returned values can outlive the interpreter,
VM, closure, and inputs while their runtime/type metadata remains alive.

Source callbacks can capture struct locals, parameters, and struct `this`,
including nested and empty structs. Captures are snapshots taken when the closure
is created. Nested callbacks propagate complete value copies from their enclosing
callback's current invocation. Captured class receivers retain ordinary object
identity; captured struct receivers do not write back to the original receiver.

All callback calls execute synchronously, including zero-slot signatures.
Typed calls restore enclosing VM registers/frame and running state.
Copying/execution failures propagate to the host;
temporary argument/result cleanup occurs, but shared-object side effects are
not rolled back. Fatal VM fault recovery remains unsupported.

`VirtualMachine::executeFunction(closure, rawArguments)` accepts struct captures
and discards results of any type, including full and empty structs, without
copying a result just to release it. Its typed call storage releases returned
references and struct fields and restores the enclosing VM registers.
The raw-result overload remains limited to scalar/reference/void results.
Both overloads retain scalar/reference explicit arguments. Use typed interpreter
calls for aggregate explicit arguments or for retrieving struct results.

Custom delegate fields follow ordinary assignment and invocation rules; they
do not issue registration warnings or implicitly aggregate results.

`VirtualMachine::run(closure, rawArgumentSpan)` provides the raw closure-call
contract on a caller-owned VM. It borrows the explicit arguments and the closure's
capture spans, copying each value directly into its invocation stack storage.
Typed closure calls follow the same ownership rule: each explicit argument and
capture receives one owned invocation copy, not an intermediate value snapshot.
Argument mutation cannot alter the closure's storage. Empty captures contribute
no slots, and insufficient argument stack capacity is reported before copying.
The raw VM overload accepts only scalar/reference explicit arguments and
scalar/reference/void results. Its completed result is owned by the VM result
register; hosts copy or release it through the declared result type.

`InterpreterCallFrame(machine, closure)` copies explicit arguments from the
active native call and supplies the closure's captures. The overload taking a
raw argument span uses those scalar/reference arguments instead. These closure
frames own their argument copies and struct-result buffer, but borrow the scalar result register until
the caller transfers a completed result with `releaseResult()`. An interrupted
bytecode register is not treated as a typed return value during cleanup.
This low-level frame does not validate host arguments or provide general VM
fault unwinding.

For already prepared calls, `VirtualMachine::executeFunction(function)` and
`executeClosure(closure)` require
the complete copied arguments and any hidden return pointer to be on the stack
in the callable's physical layout. It executes the body without copying values.
The caller owns argument/result cleanup. Both functions return `void`; completion
and exceptions restore the enclosing execution frame and running state.
This low-level entry point
does not validate host arguments or allocate call storage.

The former `VirtualMachine::yield`, `hasYielded`, suspension status returns,
and configurable aggregate-yield diagnostic overload have been removed.
`ExecutionState` no longer contains a yield flag, and the runtime no longer
registers `op_yield`. C++ hosts using these APIs must be updated and rebuilt.
Execution failures continue to propagate as exceptions; `stop` still terminates
the current execution.

Compiled format literals use compiler-resolved lookups or generated compiled
functions, executed directly by the VM. They do not construct an `Interpreter`
or `InterpreterContext`. Their shared call-storage owner copies captures directly
from the current VM frame into invocation slots, supplies complete return
storage, and releases owned values after conversion. No capture-value vectors
or intermediate result snapshots are required. Empty values pass a null storage
pointer to conversion. Raw single-slot lookup APIs cannot provide multi-slot
values and report an explicit storage error rather than supplying a dummy value.

Dynamic templates and interpreted format literals use
`Interpreter::formatString` to evaluate placeholder expressions. Both execution
paths share type conversion and storage/lifetime machinery, not expression
evaluation. The interim frame-context `Interpreter::runFunction` overload has
been removed.

## Parameterized types

`Runtime::registerParameterizedType(name, argumentCount, factory, initializer = {})`
declares a public type family. Its TypeManager counterpart registers only the
catalog family, without namespace publication. The factory has the signature
`std::unique_ptr<Type>(Runtime*, TypeId, const std::vector<const Type*>&)`. It receives
the owning runtime, reserved specialization ID, and resolved type arguments.
It returns a fully constructed, unregistered descriptor carrying that runtime
and ID. It must not register the
returned descriptor itself, including through `registerClass`.

The runtime-owned manager validates and registers the descriptor. Runtime
publishes a public specialization before calling its optional initializer with
`(Runtime*, TypeId)`. A catalog-only family performs no automatic publication.
The ID identifies the registered
specialization and can be used to retrieve it and add its members. The manager
caches the specialization after initialization succeeds.
`getParameterizedType(name, arguments)` creates a specialization on first use
and reuses it on subsequent requests without rerunning either callback. Arguments must
be non-void, public types owned by that runtime. Invalid requests are logged and
return null.

`getParameterizedTypeArgumentCount(name)` returns the registered family's arity,
or an empty optional if the family is not registered.

Public registration and its factory/initializer aliases are available on Runtime.
Family lookup, specialization caches, constructor-inference, and member-template
catalog metadata remain on TypeManager. Public member-template registration uses
Runtime. Factory and initializer callbacks retain
their `Runtime*` parameters; register executable members through that runtime.
`getParameterizedTypeNames(names)` appends family
names in registration order without clearing existing entries.
`TypeManager::getMemberTemplateSignature(family, name)` returns a family-specific
metadata snapshot, or an empty optional when absent.
`Runtime::getMemberSignature(name)` combines explicitly registered public template
signatures with native members; catalog-only templates do not affect that lookup.

If a factory produces a specialization whose namespace conflicts with a public
declaration, Runtime rejects it before catalog registration or initialization.
Declarations made by the factory remain registered. Exceptions thrown by the
factory or initializer propagate unchanged.

Runtime's low-level `publishTypeFamilyNamespace(name, argumentCount)` publishes
a registered manager-owned family into hub indexes. Missing families, mismatched
arity, duplicate publication, and namespace collisions throw `NomadException`.
Public families declared before their hub are included when that hub is created;
catalog-only families are not adopted.
Include `<nomad/compiler/CallableValidation.hpp>` and use
`nomad::canRegisterMemberSignature(runtime, name, type, parameters, error)` to
check a proposed member against the shared parser signature without registering
it. The function borrows a const Runtime; an incompatible proposal returns false
and an error description without logging or creating a specialization. It
replaces the former Runtime method. Ordinary hosts should use Runtime's public
family registration APIs.

Requesting a specialization creates a descriptor, not an object. The compiler resolves parameterized
annotations in script parameters, function parameters, and delegate declarations
through the same registration API.

The script compiler rejects struct type arguments, including structs nested in
another argument and arguments chosen by constructor inference. Ordinary
non-struct specializations remain supported. Registering a host type family does
not make the built-in collections accept struct elements.

### Constructor inference signatures

After registering a parameterized type family, hosts can register one constructor
inference signature with `registerConstructorTemplate(name, parameters)`.
These declarations are independent of whether the concrete constructor is native
or script-defined. They describe inference only; hosts must separately register
and compile or implement the selected constructor.
Each `TemplateParameter` describes either a concrete `Type*` or a
`TypeParameterIndex{index}` referring to the family's zero-based type-argument position.
For example, for an already registered two-argument family named `Pair`:

```cpp
if (!runtime.getTypeManager().registerConstructorTemplate(
    "Pair",
    {
        nomad::defTemplateParameter("key", nomad::TypeParameterIndex{0}, "The key."),
        nomad::defTemplateParameter("value", nomad::TypeParameterIndex{1}, "The value.")
    }
)) {
    throw nomad::NomadException("Failed to register Pair constructor template");
}
```

Every family type argument must appear at least once. Repeated references are
allowed. Concrete types must belong to the runtime and be non-void, as with native
constructor parameters. Unknown families, invalid type-argument indices,
incomplete signatures, and duplicate registrations log an error and return
`false` without changing the registered signature.

`getConstructorTemplate(name)` returns an optional copy of the signature,
or an empty optional when none is registered. Registering or retrieving this
metadata does not create a specialization or register an executable constructor.
`inferConstructorTypeArguments(name, argumentTypes)` deduces the family's
type arguments from a vector of static constructor argument types. The vector
uses signature order, including null entries for compiler-supplied source file,
function, and line arguments. Null entries cannot bind generic type parameters
or match ordinary concrete parameters.

The returned `ConstructorInferenceResult` contains a `ResolveStatus`, a complete
`typeArguments` vector on success, and an `error` message on failure.
`isResolved()` reports success. Missing signatures return `UnknownName`, incorrect
argument counts return `NoMatchingArity`, and invalid types, conflicting bindings,
or mismatched concrete parameters return `NoMatchingTypes`. Failed deduction
returns no partial bindings and does not log; callers can report the returned
diagnostic in their own context.

Generic bindings must be registered public, non-void types from the same runtime.
Repeated bindings and concrete parameters require the same type; deduction does
not use implicit conversions or guess a common type. Returned type arguments
follow the family's type-parameter order, not constructor argument order.
Deduction neither creates specializations nor invokes constructors.

Scripts can omit constructor type arguments for families with a registered
inference signature. The constructor arguments' static types determine the
specialization; the assignment destination does not participate. Explicit type
arguments bypass deduction. Families without a signature still require explicit
type arguments.

For a two-parameter family with the `Pair` signature above, `new Pair "key" 1`
selects `Pair<string int>`. Argument expressions can include variables and nested
inferred constructors. Deduction does not execute argument expressions.
The selected specialization is reused through the normal type registry, and its
concrete constructor must still match the arguments. Hosts register that
constructor with `Runtime::registerNativeClassConstructor`, usually in the type-family
initializer. Compiled scripts and the interpreter both support inferred
construction through the existing native constructor execution paths.

### Native class types and constructors

`ClassType` describes a class type and its type arguments. Its default value
is null, and its text representation is its type name. Specialized types may
provide other default values and formatting.

The type lifecycle functions use pointers to the first slot of one typed value:

```cpp
virtual void initValue(RuntimeValue* storage) const = 0;
virtual void copyValue(
    const RuntimeValue* source,
    RuntimeValue* destination
) const = 0;
virtual void freeValue(RuntimeValue* storage) const noexcept;
```

Provide `getSize()` contiguous, valid `RuntimeValue` slots. Nonempty values require
non-null pointers. Zero-slot types, including `void`, access no storage and may
receive `nullptr`; their lifecycle operations do not alter a supplied slot.

`initValue(&value)` initializes cleared, unowned storage with the type's default;
it does not run script constructors or release existing contents.
`copyValue(&source, &destination)` copies into cleared storage or replaces an
owned value. Class and string copies retain their existing reference semantics,
and self-copy is supported. Release owned contents through `freeValue(&value)`;
this does not release the storage itself. If initialization or copying throws,
the operation releases all destination resources and clears every destination
slot before propagating the exception. No caller cleanup is needed for that
failed operation. Failed copying may discard the previous destination value;
use `assignValue` when it must be preserved. All lifecycle overrides must honor
these guarantees, including host-defined types.
All `freeValue` overrides must be `noexcept`. Lifecycle operations require valid runtime
metadata: using an unresolved compiler placeholder or an unfinalized struct
for cleanup terminates the process. Checked layout queries continue to report
invalid metadata with exceptions. Initialization, copying, and assignment may
still throw; mutable collection defaults remain independently allocated.

Use `RuntimeValueGuard` from `<nomad/script/RuntimeValueGuard.hpp>` to release
owned contents of existing typed storage automatically on scope exit:

```cpp
const auto* type = runtime.getStringType();
RuntimeValue value;
const RuntimeValueGuard guard(*type, &value);
value.setStringValue("hello");
```

The guard adopts cleanup without initializing, copying, retaining, or allocating.
It calls the type's `freeValue` on normal exit, early return, or exception;
it never releases the slot storage itself. The type and `getSize()` contiguous
slots must outlive the guard. Storage must contain cleared or valid owned
contents, and null storage is permitted only for zero-slot types with valid
metadata. Do not guard borrowed references.

After transferring ownership elsewhere, call `guard.release()` on a non-const
guard to disarm cleanup. This does not clear or modify the slots or change
reference counts. The guard cannot be copied or moved, and its constructor,
destructor, and `release()` do not throw. `RuntimeValue` itself remains non-owning.

Assignment uses one API with optional external scratch:

```cpp
NomadIndex getAssignmentScratchSize() const;
void assignValue(
    const RuntimeValue* source,
    RuntimeValue* destination,
    RuntimeValue* scratch = nullptr
) const;
```

`getAssignmentScratchSize()` returns zero for values occupying zero or one slot,
and `getSize()` for larger values. Zero-slot assignment accesses no storage and
accepts null pointers. Single-slot assignments such as
`assignValue(&source, &destination)` use one local temporary without allocating
scratch on the heap.

For larger values, supply `getSize()` cleared, valid `RuntimeValue` slots.
Supplied scratch must be disjoint from source and destination; source and
destination may overlap, including self-assignment. Missing required scratch
raises `NomadException` with the type name and required slot count.

Assignment copies into scratch before releasing the destination, preserving the
previous value if copying fails. The prepared contents transfer into destination
storage, and scratch is cleared after success or failure.
Initialization and script constructors do not run during copying.

This API manages existing slot storage; it does not reserve VM frames or enable
struct declarations. An already-owned staged return result can transfer directly
when aggregate execution is implemented, without an additional assignment copy.

Hosts overriding these functions must use the pointer signatures; existing
callers passing a `RuntimeValue` reference must instead pass its address.

Register a constructor through
`Runtime::registerNativeClassConstructor(typeId, definition)`.
`NativeConstructorDefinition` supplies parameter definitions, a `function` callback, and
documentation. By default, the constructor creates its declaring type.
The overload taking `(typeId, createdTypeId, definition)` registers a constructor
that creates another registered public class type while retaining its declaring
owner. Existing constructor signature and reserved-name rules apply.
`ClassType::getConstructors()`
lists that type's registered constructors as borrowed `const Constructor*`
pointers, in registration order. These pointers remain valid until the runtime
is destroyed. A constructor returning another type is listed under its declaring
type, not its result type.

Scripts invoke constructors with `new` and the type's name:

```cpp
const auto typeId = runtime.registerClass("Example", nomad::ClassMode::Closed);
const auto registeredType = runtime.getType(typeId);
if (!registeredType) {
    throw nomad::NomadException("Failed to create Example type");
}
const auto constructorId = runtime.registerNativeClassConstructor(typeId, {
    .parameters = {{runtime.getIntegerType()->getId(), "size", ""}},
    .function = [](nomad::VirtualMachine* machine) {
        machine->getResult().setObjectValue(new ExampleObject(machine->getIntegerParameter(0)));
    },
    .documentation = ""
});
if (constructorId.isInvalid()) {
    throw nomad::NomadException("Failed to register Example constructor");
}
```

Parameter types and the constructed type must be types registered with that runtime;
parameters cannot be `void`. Registration failures are logged and return `CallableId::INVALID`.
Constructors of one type may differ in parameter count or types. Duplicate parameter
signatures are rejected, even if their parameter names differ. Use an empty parameter
list for a parameterless constructor.

Callback parameters must be last, and every constructor overload of the same
owner must have the same callback tail. Do not mix parameterless or value-only
constructors with callback-taking constructors under that owner. Use named
factories when different callback tails are needed.

When a class creates a different kind of object, use
`runtime.registerNativeClassConstructor(typeId, createdTypeId, definition)`.
Different overloads of one class may then create different types. The created type must be a public
class type.

All IDs are local to the receiving runtime. Invalid or non-class owner/result IDs,
invalid parameter IDs, and missing callbacks are rejected before a constructor is
published. Definitions are owned inputs; modifying one after registration does not
change the registered constructor. Registration returns its `CallableId`.

Constructor parameters follow the same conventions as native function
parameters, including `filename`, `$function`, and `linenumber`.

The compiler checks argument types and count and uses the selected constructor's
created type. The callback uses the same `VirtualMachine*` calling convention as
native functions: read borrowed stack arguments through `getParameter(index)` or
typed accessors such as `getIntegerParameter(index)`. Store an object of the
created type with one owned reference in the VM result. Retain any argument
object stored in the new instance. A missing or null object result raises an
error. If the callback stores an object result and then throws, that result is
released. `NativeConstructor::getFn()` exposes the registered callback.
The former `factory`/argument-span contract is replaced by this callback API.
Validate value restrictions inside the callback: construction runs at evaluation
time in both compiled scripts and the interpreter.

For a constructor with type arguments, use
`Runtime::registerNativeParameterizedConstructor(name, argumentCount, initializer)`. Its
initializer receives the specialized name and resolved type arguments; it registers
a public type with `Runtime::registerClass` and its constructors with
`Runtime::registerNativeClassConstructor`.
Specializations are reused on subsequent requests through
`TypeManager::getParameterizedConstructorName(name, arguments)`. The manager owns
the family registrations and specialization cache. The TypeManager registration
variant is catalog-only and does not publish a family namespace entry.
`getParameterizedConstructorNames` appends registered family names to the supplied vector.

## Deferred native function signatures

Native functions can reference script types before those declarations have been
compiled. Pass a generated `typeReference()` to `Compiler::deferType`, then use
the returned `const DeferredType*` with ordinary `defParameter` and return-type
arguments. Concrete runtime types and placeholders can be mixed in one signature:

```cpp
using Settings = nomad::generated::log::log_SinkConfiguration;
const auto* settingsType = compiler.deferType(Settings::typeReference());
const auto id = runtime.registerNativeFunction(
    "isActive",
    [](nomad::VirtualMachine* machine) {
        const auto settings = Settings(*machine, machine->getParameter(0).getObjectValue());
        machine->setBooleanResult(settings.getActive());
    },
    {nomad::defParameter("configuration", settingsType, "")},
    runtime.getBooleanType(),
    ""
);
```

Registration immediately returns the permanent `CallableId` and publishes the
declaration's name and parameter names. `NativeFunction::isSignatureResolved()`
reports readiness. Before resolution, parameter and return pointers hold
compiler-owned placeholders; `getTypeName()` exposes their declared names.
Placeholders have invalid type IDs and are not published in the runtime's type
catalog. They cannot initialize, copy, free, or format values or provide storage.
Calling an unresolved native function or obtaining its callback throws.

Compilation resolves native signatures after script pre-parsing and the `parse`
callbacks, before parsing function bodies. This also happens in analysis mode,
without running callbacks or script initializers. Missing types, invalid types, nontrailing callback parameters, duplicate overload
signatures, and incompatible overload sets produce compilation diagnostics. Script-dependent signatures are not usable in earlier compiler
callbacks or compile-time expressions evaluated before this boundary.

Resolution preserves callable IDs and does not republish declarations on later
compilations. References resolve independently in each runtime. Hosts with already
declared types can explicitly call `Compiler::resolveDeferredTypes()`;
it throws on unresolved types or invalid overloads. Resolving a signature does not
compile a script constructor or resolve a generated wrapper's field binding.

The compiler owns `DeferredTypeTarget` objects, which expose the requested
`TypeReference`, a diagnostic description, and `resolve(const Type*)`. Register
additional targets with `Compiler::registerDeferredTypeTarget`; null targets and
empty type names are errors. Targets must use the supplied canonical runtime type
or throw if it is invalid for their destination. Their referenced destinations
must outlive compilation.

Native function parameter and return targets are collected automatically at the
resolution boundary, including functions registered by `parse` callbacks.
`FunctionParameterTypeTarget` identifies its destination by callable ID and
parameter index; `FunctionReturnTypeTarget` uses the callable ID. They never
retain addresses into a parameter vector. All requested names must resolve before
targets are applied, and native signatures and overload sets must validate before
callbacks become usable. Successful resolution releases the targets; compilation
failure aborts startup.

For custom native-function targets, `Runtime::getNativeFunction(id)` on a mutable
runtime returns the mutable destination. The const overload returns the same
descriptor as `const NativeFunction*`. Both return null for a non-native/invalid ID.
`resolveParameterType(index, type)` and `resolveReturnType(type)` assign only
matching canonical types belonging to that function's runtime. They reject
invalid indices, non-deferred slots, and completed signatures, and leave the
function uncallable. Include `<nomad/compiler/CallableValidation.hpp>` and call
`nomad::completeNativeFunctionSignatures(runtime)` after applying targets.
It checks all pending types, callback ordering, and overload sets before marking
any pending function complete. Failures throw without logging or making pending
callbacks usable; successful completion does not execute callbacks. This free
function replaces `Runtime::validateNativeFunctionSignatures()` and does not
require an active Compiler.
`NativeFunction::completeSignatureResolution()` validates
the individual signature, including callback order, before making it callable.
It is the final step used by batch completion, not a substitute for overload-set
validation. A callback-order failure leaves all pending signatures incomplete
during batch validation; direct completion also leaves the rejected function
uncallable.

`Compiler::deferType` reuses one placeholder per name in that compiler and rejects
empty names. Resolution replaces signature pointers with canonical runtime types;
it does not turn placeholders into forwarding types. All requested placeholder
names must exist, even if a placeholder has no targets. The compiler must outlive
pending declarations and custom targets; after successful resolution, native
signatures no longer depend on its placeholders. Failed compilation aborts startup.

Deferred signatures currently support free native functions, including hub
functions, through the VM-callback API. Native properties, methods, constructors,
and automatic C++ object/enum conversion in the typed callable adapter are not
included.

## Typed native functions

For primitive and string functions, `registerNativeFunction` can infer script
parameter and return types from a C++ callable:

```cpp
nomad::NomadInteger measure(const nomad::NomadString& text, nomad::NomadFloat scale) {
    return static_cast<nomad::NomadInteger>(text.size()) *
        static_cast<nomad::NomadInteger>(scale);
}

const auto id = runtime.registerNativeFunction(
    "measure",
    measure,
    {
        {"text", NomadParamDoc("The text to measure.")},
        {"scale", NomadParamDoc("The multiplier.")}
    },
    NomadDoc("Measures scaled text length.")
);
```

The typed overload omits the explicit return type. It extracts stack arguments,
calls the C++ function, and stores its result. Parameter names and documentation
remain explicit; there must be exactly one `TypedParameterDefinition` per C++
argument. Invalid counts, empty parameter names, and null function pointers are
logged and return `CallableId::INVALID` without publishing a function.

Use the corresponding
`registerHubNativeFunction(hubId, localName, callable, parameters, documentation)`
overload for a hub member. Both APIs share the existing callable catalog and
overload resolution with VM-callback registrations.

Supported C++ values are `NomadBoolean`, `NomadInteger`, `NomadFloat`, and
`NomadString`. Arguments may be passed by value or const lvalue reference.
Results are returned by value, or `void`. The types must match exactly: for
example, use `NomadInteger` rather than `int`, and `NomadFloat` rather than
`double`. Integer arguments and results preserve the full `NomadInteger` range.

Argument references are valid only for the duration of the callback; do not
retain their addresses. A string passed by value is a C++ copy that the callback
may modify without changing the script argument. String results are copied into
owned Nomad strings, including embedded null characters.

Free functions (including `noexcept`) and copyable non-generic lambdas, including
captured and mutable lambdas, are supported. Registration stores its own callable
by value; mutable capture state persists between calls. Reference captures remain
the host's responsibility and must outlive the registered callable.

Objects, enums, hidden source arguments, methods, and arbitrary C++ numeric
conversions are not inferred. Mutable-reference arguments, volatile-reference
arguments, rvalue-reference arguments, reference results, generic lambdas,
move-only callables, and member-function pointers are rejected at compile time.
Disambiguate overloaded C++ functions explicitly before registration.

Callback exceptions follow the existing VM-callback contract; the typed adapter
adds no exception translation or additional unwind cleanup. The existing
compiled-call fault path can retain formatted temporary strings when a native
callback throws.

Keep the existing VM-callback overload for bindings needing direct VM access or
explicit script types.

## Native object methods

Use `runtime.registerNativeClassMethod(typeId, NativeMethodDefinition{...})`
for methods on a registered class type. Read the instance inside the callback:

```cpp
[](nomad::VirtualMachine* vm) {
    auto* object = vm->getThisAs<MyObject>();
    object->setValue(vm->getIntegerParameter(0));
}
```

Use `registerNativeFunction` for module/free functions,
`registerHubNativeFunction` for hub members, and the runtime's
`registerNativeClassMethod` or `registerNativeStructMethod` for a
method on a class or struct type identified by its runtime-local `TypeId`.
Global function lookup and enumeration exclude methods.

`ClassType::getMethods()` lists the type's registered methods as borrowed
`const Method*` pointers, in registration order.
The pointers remain valid until the runtime is destroyed, even when additional
methods are registered. Use a method's `getId()` with Runtime's callable accessors.

`getThis()` returns the borrowed instance; `getThisAs<T>()` performs a static cast.
The host must pair the descriptor with the correct C++ class. Access without an
active method or with a null instance faults. Retain a reference explicitly if the
instance must outlive the call.

Object methods may mutate the instance through parameter and temporary references.
They do not replace the receiver binding or roll back changes to object contents.
Script-defined methods use the same receiver and argument ownership contracts.
To invoke a native or already compiled script method from the host, use
`Interpreter::runObjectMethod(receiver, methodId, arguments)` with owned typed
values. It returns an owned value instead of leaving a result in VM registers.
The prior active receiver and registers are restored after the call. Invalid
IDs, uncompiled methods, and incorrect argument counts raise
`std::invalid_argument` before execution. Use `runStructMethod` for struct
receivers and its independent receiver/result snapshots.

## Native indexers

Register an indexer with
`Runtime::registerNativeClassIndexer(typeId, NativeIndexerDefinition{...})`.
The definition supplies `valueTypeId`, a non-empty `std::vector<TypeId>` named
`indexTypes`, `getter`, `setter`, and `documentation`.
The index vector specifies the number and types of indices. All IDs are local
to the receiving runtime, and all value/index types must belong to that runtime
and be public, non-void types. An class type may register one indexer per index
count; lookup uses the receiver type and number of indices, not index-type
overloading.

Registration and `getNativeIndexerId(classType, indexCount)` return an
`IndexerId`, or `IndexerId::INVALID` on failure or missing lookup. Registration
failures are logged. Include `<nomad/script/NativeMember.hpp>` for the ID and
`NativeIndexerDefinition` and `NativeIndexerInfo`. Runtime retains the indexer
ID catalog and lookup operations. IDs are runtime-local and remain stable as more
indexers are registered. They do not implicitly convert to integers or other
ID categories. `getNativeIndexerInfo(id)` returns a borrowed
`const NativeIndexerInfo*`, or `nullptr` for invalid or unregistered IDs.

Invalid or non-class owner IDs, invalid value/index IDs, and definitions with
no getter or setter are rejected without publishing an indexer. Definitions are
owned inputs; modifying one after registration does not change the registered
indexer.

Instead of supplying `getter`, set `getterMethodId` to a declared native method
on the same class. Its parameters must match `indexTypes` exactly and its return
type must match `valueTypeId`; supplying both forms of getter is rejected.
The method may be bound after declaration, before script initialization.
The borrowed `NativeIndexerInfo` exposes the same getter ID, and execution uses
the method's current implementation.

```cpp
const auto* info = runtime.getNativeIndexerInfo(id);
if (info) {
    // Inspect the borrowed metadata through info->...
}
```

The class type owns each indexer's metadata. `ClassType::getNativeIndexer(indexCount)`
returns a borrowed `const NativeIndexerInfo*`, or `nullptr` when absent.
`ClassType::getNativeIndexers()` enumerates that type's indexers, while
`Runtime::getNativeIndexers()` enumerates the runtime-wide borrowed catalog in
registration order. Both enumerate const metadata pointers; these pointers
remain valid as more indexers are registered, until the runtime destroys their
owning types. `getNativeIndexerInfo` returns the same type-owned metadata
without copying its index types, documentation, or callbacks. Keep the runtime
alive while using a borrowed pointer; callers cannot mutate the metadata.

Hosts retaining a mutable registered class type may also call
`ClassType::registerNativeIndexer(runtime, info)`. This existing low-level
operation accepts `NativeIndexerInfo`; supply an invalid ID and that object
type as `info.classType`. The same registration rules
apply; foreign-runtime types, preassigned IDs, and duplicate index counts are
rejected without changing the owner or catalog.

Omit the setter for read-only indexing, or omit
the getter for write-only indexing. Invalid access is rejected during compilation.

```cpp
const auto indexerId = runtime.registerNativeClassIndexer(classType->getId(), {
    .valueTypeId = runtime.getStringType()->getId(),
    .indexTypes = {runtime.getIntegerType()->getId()},
    .getter = [](nomad::VirtualMachine* machine) {
        const auto* object = machine->getThisAs<MyObject>();
        machine->setStringResult(object->getText(machine->getIntegerParameter(0)));
    },
    .setter = {},
    .documentation = NomadDoc("Read text at the given index.")
});
if (indexerId.isInvalid()) {
    throw nomad::NomadException("Failed to register text indexer");
}
```

Callbacks use the native-method calling convention: `getThisAs<T>()` accesses
the receiver and `getParameter(i)` or a typed parameter accessor reads index
`i`. For N indices, the setter reads the assigned value from parameter N.
The receiver is evaluated first, then arguments are evaluated and pushed
right-to-left, just like function arguments. For assignment, the value is the
last parameter and is therefore evaluated before the indices.

Callbacks borrow the receiver and parameters. A getter writes an
owned result through the VM's result setters; retain any existing object returned from
the receiver. A setter must retain an object value it stores and release any
replaced value; it returns `void` and must not write a result.
Parameter and receiver frames are restored after the callback, including on
failure. Use `machine->fault(...)` to report invalid indices or other
access errors.

## Typed native object methods

Built-in string methods use the same object-method API. Read the instance with
`getThisAs<Object>()`:

```cpp
const auto methodId = runtime.registerNativeClassMethod(runtime.getTypeId("string"), {
    .name = "textSize",
    .parameters = {},
    .returnTypeId = runtime.getTypeId("int"),
    .function = [](nomad::VirtualMachine* machine) {
        const auto* instance = machine->getThisAs<const nomad::NomadStringObject>();
        machine->setIntegerResult(static_cast<nomad::NomadInteger>(instance->getLength()));
    },
    .documentation = NomadDoc("Return the number of bytes in the string.")
});
if (methodId.isInvalid()) {
    throw nomad::NomadException("Failed to register textSize method");
}
```

The callback borrows the receiver for the duration of the call. Keeping it
requires `addRef()` and a corresponding `releaseRef()`.

The accessor uses `static_cast`, with no runtime C++ type check. The host must
pair the registered Nomad type with its correct C++ object class and provide a
valid receiver when invoking methods directly. Script type checking selects the
method for the receiver's Nomad type; it cannot validate the host's C++ pairing.
An incorrect pairing causes undefined behaviour.

Use `getThisAs<const Object>()` to obtain a pointer to const.
Calling the accessor outside an active method faults.

## Iterable objects

Hosts can make an object usable in `for value in source` without collection-specific
compiler support:

1. Derive a cursor from `IteratorObject`, constructed with the registered element
   type. Implement `onMoveNext(RuntimeValue&)`: return `true` after writing one
   owned element into its empty output, or `false` at completion. The cursor must
   retain any source objects it needs and release them when destroyed.
2. Obtain the cursor's script type with
   `runtime.getTypeManager().getIteratorType(elementType)`.
   It exposes parameterless `moveNext` and the read-only `current` property.
   Reading `current` before a successful advance or after completion faults.
3. Use `Runtime::registerNativeClassIterable` to register a parameterless native factory method and its
   association with the source type. The factory returns a fresh cursor of that
   iterator type. Its name is not prescribed:

```cpp
runtime.registerNativeClassIterable(sourceType->getId(), {
    .valueTypeId = elementType->getId(),
    .factory = {
        .name = "iterator",
        .parameters = {},
        .returnTypeId = runtime.getTypeManager().getIteratorType(elementType)->getId(),
        .function = createIterator,
        .documentation = ""
    }
});
```

`NativeInterableDefinition`, declared in `<nomad/script/NativeMember.hpp>`,
supplies the element type ID and a
`NativeMethodDefinition` for the factory. All IDs are runtime-local. The source
must be a class type, and the element type must be registered, public, and
non-void. The factory must have a callback, take no arguments (including
compiler-supplied parameters), and return the matching iterator type.
Duplicate associations, conflicting member names, and invalid registrations throw
`NomadException`. Invalid definitions do not publish a factory or association;
resolving the iterator type may create its registered specialization.
The runtime owns the factory metadata and callback; changing the input definition
after registration does not change the registered factory.
`TypeManager::getIterableInfo(sourceType)` returns an optional association
containing its factory ID. Obtain iterator specializations with
`TypeManager::getIteratorType(elementType)`.

The source `ClassType` owns its iterable association. Include
`<nomad/script/ClassType.hpp>` for `IterableInfo`.
`ClassType::getIterableInfo()` returns an optional snapshot containing
the element type, iterator type, and factory `CallableId`. Manager lookup returns
the same snapshot, or an empty optional for a non-iterable or foreign-runtime type.
Hosts retaining a mutable registered class type may call
`ClassType::registerIterableType(runtime, elementType, factory)` directly;
the same ownership, signature, and duplicate-registration checks apply. The
already registered factory must belong to the source type and take no arguments,
and its return type must match the iterator type for the element type.
Neither lookup permits changing the registered association.

Each factory invocation must create independent iteration state. An iterator
owns its published value; consumers receive normal typed copies, including
reference ownership for object values. Iteration state is released when iteration
completes, a loop exits with `break`, or the function returns.

## Member declarations for parameterized type families

Declare member parsing signatures before compiling scripts that use inferred
constructors. This lets scripts access members before any concrete specialization
has been created:

```cpp
if (!runtime.registerMemberTemplate("KeyValue", "key", nomad::MemberType::Property) ||
    !runtime.registerMemberTemplate("KeyValue", "value", nomad::MemberType::Property)) {
    throw nomad::NomadException("Failed to register KeyValue member signatures");
}
```

The family must already be registered with `registerParameterizedType`. A property
declaration takes no parameters. For methods, supply `TemplateParameter` entries
using concrete types or `TypeParameterIndex`:

```cpp
if (!runtime.registerMemberTemplate(
    "Box", "store", nomad::MemberType::Method,
    {nomad::defTemplateParameter("value", nomad::TypeParameterIndex{0}, "")}
)) {
    throw nomad::NomadException("Failed to register Box.store signature");
}
```

Declarations do not create types, executable members, or callbacks. Continue to
register each specialization's concrete members in its initializer. Return types,
property access permissions, and argument type checking come from those concrete
members.

Member declarations are source-independent. Hosts register them today; a future
script-type declaration pass can use the same API before parsing member bodies.
This API does not add execution support for script-defined types.

Public members sharing a name must agree on parameter count and parser-dependent
parameter types, including callbacks and hidden source parameters. A property and
a zero-parameter method have the same parsing shape, as with concrete members.
Generic method parameters parse as ordinary value expressions.
Incompatible declarations and concrete registrations are rejected with a logged
error. Duplicate declarations within a family are also rejected.

`Runtime::getMemberSignature(name)` returns a copy of the public parsing signature.
Public templates take precedence over concrete-member fallback. If several
families publish the same name, the earliest registered family supplies the
signature, regardless of template-registration order. Generic parameter types
are represented by null pointers. Existing member-ID and overload queries
continue to return only concrete members.

`TypeManager::registerMemberTemplate(family, name, MemberSignature)` is catalog-only.
It checks the family, duplicates, member kind, property arity, parameter names,
and concrete type ownership, but not global compatibility. A null parameter
type represents a generic value. Different catalog families may store
incompatible signatures without changing Runtime's public parser lookup.
Use the Runtime entry point above for script-visible parsing declarations.

The family-specific `getMemberTemplateSignature(family, name)` returns an owned
snapshot that remains valid as the family catalog grows; referenced types remain
borrowed from the runtime. The former one-name catalog lookup and template-definition
registration signature are removed, not forwarding aliases.

## Native object properties

Use `runtime.registerNativeClassProperty(typeId, NativePropertyDefinition{...})`.
Either callback may be empty for a write-only or read-only property. Both
callbacks access the borrowed instance through `getThisAs<T>()`.

The getter's `result` is write-only output storage. Do not read or release its
previous contents. Return an owned value by assigning it or using a value setter.
For a typed copy, use `Type::assignValue` into a fresh local `RuntimeValue`, then
assign that local to `result`; this retains object references without reading the
output's previous contents.

```cpp
const auto propertyId = runtime.registerNativeClassProperty(typeId, {
    .valueType = runtime.getFloatType(),
    .name = "value",
    .getter = [](nomad::VirtualMachine* vm, nomad::RuntimeValue& result) {
        result.setFloatValue(vm->getThisAs<MyObject>()->getValue());
    },
    .setter = [](nomad::VirtualMachine* vm, const nomad::RuntimeValue& value) {
        vm->getThisAs<MyObject>()->setValue(value.getFloatValue());
    },
    .documentation = NomadDoc("Instance value.")
});
if (propertyId.isInvalid()) {
    throw nomad::NomadException("Failed to register value property");
}
```

Members require a registered class type. Property setters mutate that instance,
not the variable holding its reference.

## Object reference helpers

Include `<nomad/script/Reference.hpp>` to use `Reference<T>` for strong references
to `NomadObject`-derived C++ objects. Each nonempty handle keeps one reference
alive; it does not provide exclusive ownership of the object.

Object headers expose a `<CppTypeName>Ref` alias for their strong-reference
handle, such as `NomadObjectRef`, `NomadStringObjectRef`, `ScriptObjectRef`,
`ClosureRef`, and `EntityObjectRef`. Prefer these aliases over spelling
`Reference<T>` at call sites. Include `Reference.hpp` when using the base
`NomadObjectRef` alias.

- `Reference<T>(pointer)` retains a borrowed pointer.
- `Reference<T>::adopt(pointer)` takes over one existing reference without
  retaining it. Use this for a new object or a factory result that already
  transfers a reference to the caller.
- Copies retain the same object. Moves transfer the reference and empty the
  source. Derived-to-base conversions follow ordinary pointer convertibility;
  downcasts are not provided.
- `reset(pointer)` retains a borrowed replacement before releasing the previous
  reference. `reset()` and destruction release the handle's reference.
- `get()`, `operator->`, and `operator*` provide borrowed access. Dereferencing
  requires a nonempty handle.
- `detach()` empties the handle and transfers its reference to the caller
  without releasing it. The caller must release or adopt that reference.
- Default construction, `nullptr`, and adopting a null pointer create empty
  handles. Boolean conversion is true for nonempty handles; comparisons with
  `nullptr` test for emptiness.

Object types may be forward-declared in member declarations; their
`NomadObject` inheritance must be visible where reference operations are used.
Reference management does not throw. It does not collect reference cycles or
extend the lifetime of runtime metadata borrowed by the object.

`ArrayObject::createCopy` returns `ArrayObjectRef`; `MapObject::createCopy`
returns `MapObjectRef`, and its array snapshot methods return `Array1dObjectRef`.
Their container values remain independent snapshots;
nested object values retain their shared-reference semantics. Use `detach()`
when transferring a returned handle's reference into a raw `RuntimeValue` slot.
Value slots remain raw typed storage, and raw-pointer getters remain borrowed.

`nomad::addRef(object)` and `nomad::releaseRef(object)` accept null pointers.
Use `current = nomad::replace(current, next)` to retain a replacement before
releasing the previous reference; self-replacement does not change the count.
The returned pointer must be assigned by the caller. This shares `next` rather
than adopting its existing reference.

Use `value.asObject<T>()` to read a borrowed, typed object pointer from a
`RuntimeValue`. It preserves null and does not change the reference count.
Like `getThisAs<T>()`, it relies on the host supplying the correct C++ class.

DLLs must use compatible C++ ABI settings and remain loaded while their callbacks
or objects are alive.

## Variable categories

| Category | Read | Assign | Change type | Add new |
|---|---|---|---|---|
| Parameters, including existing captures | Yes | No | No | No |
| Frame variables | Yes | Yes | No | No |
| Interpreter variables | Yes | Yes | Yes | Yes |

Assignment to a new unqualified name creates an interpreter variable in the
context. Existing parameters and frame variables cannot be shadowed through
assignment. Unknown qualified names report an error rather than creating an
interpreter variable.

Runtime context variables such as `global.score` and engine-defined dynamic
variables are separate from interpreter variables. They retain their runtime
access and type rules.

## Evaluating against a script frame

During execution of a script instruction, construct a frame-bound context:

```cpp
const auto* callable = machine.getCurrentCallable();
if (callable == nullptr) {
    throw nomad::NomadBug("An active script callable is required");
}
const nomad::Interpreter interpreter(machine);
nomad::InterpreterContext context(interpreter, *callable);
const auto succeeded = interpreter.execute("value + local", context);
```

The context borrows live local and parameter values, not copies. Writes to frame
variables update the originating frame. Functions, methods, and constructors
are supported; member frames also expose their receiver as `this`.
New interpreter variables stay in the context and never change the compiled
callable's locals, parameters, or captures. `context.getCallable()` exposes
context-owned resolution metadata representing both sets of variables.
`getCallable()` has mutable and const overloads, both validating any borrowed
script frame before access. The mutable overload is intended for parsing and
resolving interpreter input. The callable remains owned by the context and is
not registered with the runtime. Access through an invalidated frame-backed
context throws `NomadBug`, including read-only access.
`context.getFunction()` remains function-only and returns `nullptr` for member
frames. `machine.getCurrentFunction()` likewise remains function-only.

Construct this context while the script's parameter frame is active, not inside
a native call that has replaced it with native arguments. The context must not
outlive the script frame or be used as another frame's context. Nested calls
restore the originating VM frame and result/intermediate registers.

Names from enclosing functions are available only if already captured by the
compiled function. Interpretation does not introduce new compiled captures.

## Errors and execution

Syntax and resolution errors are recorded in the context and return `false`.
Assignment validation happens before evaluating its right-hand side.
`execute` also reports execution exceptions through the context, clears any
partial result, and returns `false`. Direct typed host calls such as
`runFunction` and `runObjectMethod` retain their exception contracts.

An execution fault is fatal even when `execute` reports it through the context
rather than throwing. Do not continue evaluating code on the faulted VM.
Syntax and resolution errors do not have this restriction.

Native and script calls use the caller-supplied VM. The host must initialize the
runtime and any engine execution context required by its registered APIs.
Context-owned typed values manage their own string lifetimes.

Binary operands are evaluated left-first in both compiled and interpreted
expressions. Logical operators retain their short-circuit behavior. In
particular, the left value is retained before a right-hand function call can
change its source variable.

`CompilerMode::Script` selects compiled script resolution; `CompilerMode::Interpreter`
selects interpreted resolution without changing compiled function definitions.
Console and frame evaluation do not require separate compiler modes.

## Dynamic format strings

The script format string operator `$expression` and interpreted format literals use the same
runtime template evaluator. C++ hosts can call `Interpreter::formatString` with a template, context, source
name, line, and column.
Its `DynamicFormatResult` contains partial text plus structured diagnostics for
that template. Each diagnostic includes a message, source location, and zero-based
byte offset and length in the template. Diagnostics are also logged; nested
templates emit their own diagnostics.

Formatting treats context diagnostics, the published result, and loop control
as disposable evaluation state. It resets that state before evaluation and
between segments, including for empty and literal-only templates. It does not
save or restore earlier context state. Variable, parameter, and receiver
bindings remain live, so placeholder side effects are still visible.
Each returned result owns only that call's template diagnostics; every returned
diagnostic is logged through `log::error`, and the context accumulates no history.
Template text and source-name views may refer to the prior published string
result; formatting captures those inputs before discarding it.

Whole structs format as their type name, matching ordinary class objects; fields
are not enumerated, including for empty structs. Explicit fields such as
`{point.x}` and `{player.location.name}` use ordinary expression evaluation and
the field type's existing string conversion. Complete struct intermediates and
returns never require scalar `InterpreterValue::getValue()` access.

Compiled expression placeholders own captured struct copies. Mutating such a
copy does not write back to the original struct, while contained class objects
retain shared identity. Dynamic templates use live context/frame receivers.
Both preserve left-to-right placeholder evaluation and
ownership of extracted strings and temporary results.

Placeholders require exactly one non-void expression. Assignments, statements,
and multiline input are rejected before execution. Placeholder evaluation retains
the supplied source line for resolution and diagnostics; these restrictions do
not apply to general source input passed to `execute`.

Syntax and resolution errors become inline markers and processing continues after
a closed bad placeholder. Execution exceptions from called code propagate,
including native expression calls. The console `execute` entry point still
reports execution exceptions in the context. No template or evaluated-value cache
is used.
