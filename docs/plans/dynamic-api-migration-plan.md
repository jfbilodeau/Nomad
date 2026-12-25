# Dynamic API migration plan

## Goal

Move engine-defined dynamic variables and ordinary functions with dotted names
to explicitly declared hub members or class-instance members. Preserve existing
behavior unless a change is reviewed and approved.

## Approved boundaries

- Implement one reviewable step at a time, then stop for approval.
- Do not change engine ownership, compiler architecture, or language semantics
  without discussing the change first.
- Reuse existing callable, property, hub, and compilation APIs. Do not introduce
  parallel implementations, compatibility aliases, new syntax, or new opcodes
  without approval.
- Prefer Nomad implementations for behavior that existing primitive members and
  ordinary functions can express. Keep native integration where live engine
  state, resources, or asynchronous scheduling require it.
- Entity and Scene should be ordinary Nomad classes composed of reusable native
  resources, not custom-allocated C++ script objects. Use existing foreign
  constructors and methods for native resources. This supersedes the earlier
  native game-object allocation/consolidation mechanism.
- Declare the `math` and `system` hubs in the system module's `.nomad` sources,
  not in C++. Both hubs are open.
- Attach module-native hub functions through the existing module parse callback,
  after script declarations are available. Their availability before compilation
  intentionally changes. Unqualified primitives remain available during module
  registration.

## Current state

- The game, audio/music, debug, logging, and OS hubs already exist. Some functions
  and constants are already genuine hub members.
- Dynamic variables can already be indexed inside hubs, but remain dynamic
  variables. Adding a hub alone does not replace their getter/setter mechanism.
- Exact qualified identifiers and context prefixes take precedence over ordinary
  member access. Lexical class/struct `this` correctly takes precedence over the
  game's `this.*` context.
- The game exposes `Audio`, `Font`, native window/view classes, and a `game.Scene`
  reference with selected methods. Scene properties/camera/events and scripting
  entity instances remain proposed.
- `other.*` property reads use the first selected entity; writes and methods
  operate across the selection. A single entity reference is not equivalent.

See [the language guide](../language.md) and
[the embedding guide](../embedding.md) for the existing contracts.

## Proposed API destinations

These destinations are proposals, not approval to implement later steps.

| Existing family | Proposed destination |
| --- | --- |
| `math.*`, `system.exit` | Explicit members of script-declared hubs. |
| `window.*` | Properties and methods of a live window object. |
| `scene.*` | Properties and methods of a scene instance. |
| Entity `this.*` APIs | Properties and methods of an explicit entity receiver. |
| `other.*`, `select*` | An explicit selection and ordinary Nomad iteration where equivalent. |
| Game/audio/music/debug dynamic settings | Live service-object properties or ordinary hub getter/setter functions. |

Hubs do not currently provide ordinary computed-property declarations. Replacing
`game.volume = value` therefore requires an approved object-member path or
getter/setter API; do not add computed hub properties as an implicit workaround.

Some names cannot become ordinary member chains unchanged. For example,
`scene.tilemap.width.pixel` treats `width` as an integer, and
`scene.trigger.layer` treats `trigger` as a function. Prefer straightforward
approved names such as `widthInPixels` and `triggerLayer` over artificial objects
introduced only to preserve spelling.

## Step 1: system module hub registration

Status: implemented, validated, and reviewed.

Approved implementation scope:

1. Add module sources declaring `open hub math` and `open hub system`.
2. Register `math.ceiling`, `math.floor`, and `system.exit` as native hub members
   during the existing parse callback.
3. Preserve their names, parameter and return types, mathematical behavior, and
   orderly shutdown behavior. Keep conversions and `breakpoint` unqualified and
   available during module registration.
4. Reuse the existing native numeric primitives and shared registration code,
   rather than duplicating their implementations.
5. Report missing declarations and failed native registrations as compilation
   errors, without silently creating C++ hubs or falling back to free functions.
6. Update the system module documentation and add focused regression coverage.

Direct calls to `registerSystemFunctions` and the game's owned-runtime path retain
their existing immediate registration behavior in this increment. Migrating those
non-module paths requires a separate decision about how they receive script-owned
declarations; do not add automatic source loading or new Runtime APIs here.

Validation:

- Check that hubs come from module scripts and accept matching open declarations.
- Check native hub membership, positive/negative rounding, class initializers
  calling the deferred functions, and shutdown after the current invocation.
- Check both executable compilation and analysis.
- Check that missing module declarations fail explicitly.
- Run the relevant CTest groups and compilation validation, then stop for review.

## Step 2: one live-state family

Status: implemented, validated, and reviewed.

Approved decisions:

- Expose one read-only `game.window` instance, without a `window` compatibility
  alias. Preserve existing member names under the new path.
- Keep `mouse` and `resolution` as live child objects.
- Replace window dynamic variables, ordinary free functions, and callbacks with
  native class members using the existing registration APIs.
- Keep SDL ownership with the game and reject access through retained references
  after game destruction. Do not add a window-creation API.
- Nomad source cannot add methods to an already registered native class. Use
  native bindings for this family rather than add language rules or duplicate
  helper APIs.

The user-added `math.PI` declaration remains unchanged.

- Use existing native class properties/methods over the current engine state.
- Preserve read/write permissions, validation, clamping, and side effects.
- Do not mirror live state in ordinary hub fields or initializer snapshots.
- Move suitable convenience routines into Nomad and remove their replaced native
  implementations. Candidates include sprite centering, anchor repositioning,
  and velocity clearing, subject to equivalent checks and side effects.
- Update the existing documentation, completion metadata, and debugger inspection
  paths rather than building a second API or inspector.

Validate the family with focused tests and the existing consuming game smoke
project. Stop before migrating another family.

Completed validation covers live aliases, child views, read/write permissions,
retained-reference failures in host and compiled calls, callback captures and
self-clearing, and debugger rendering. The language, tooling, and remaining
CTest groups, packaged headless graphical smoke project, CMake build, and strict
MkDocs validation passed. No manual graphical/gameplay validation was performed.

## Step 3: scenes, entities, and selection

### Step 3a: scene references and non-event methods

Status: implemented and validated; awaiting review.

- Expose `game.scene` using an ordinary parameterless hub function.
- Give each scene one stable reference object. References target their receiver,
  not whatever scene is currently active, and do not keep removed scenes alive.
- Missing current scenes and use after actual scene deletion raise runtime errors.
  Creation/removal queues and engine ownership remain unchanged.
- Move animated-tile, entity/text creation, loading, pause/unpause, and removal
  functions to native scene methods, without compatibility aliases.
- Leave scene properties, camera/events, custom `scene.*` variables, entities, and
  selection unchanged. Their data and event contracts need separate approval.

Completed validation covers receiver identity, operations outside the receiver's
ambient context, missing/removed scenes, queued entity/text creation, and callback
captures. The language, tooling, and remaining CTest groups, packaged headless
smoke project, CMake build, reproducible grammar generation, and strict MkDocs
validation passed. No manual gameplay validation was performed.

### Following increments

Next, discuss the scene state/context boundary before migrating properties and
camera access. In particular, removing dynamic properties while leaving the
`scene.*` prefix active must not silently turn old assignments into custom variables.
Then address scene events, entity receivers, and selection in separate reviewable
increments.

Discuss and approve the remaining contracts before implementation:

- How scripts obtain current scene/entity receivers without changing lexical
  class/struct `this`.
- Object identity, deletion, reference lifetime, and captured callback behavior.
- Whether custom context variables become stored fields, and who owns that
  storage across multiple references to the same engine object.
- Missing scene/entity behavior.
- Selection iteration, first-entity reads, broadcast writes, and result behavior.

Do not replace a broadcast assignment with a per-entity calculation unless that
behavior change is approved. Preserve right-hand-side evaluation and selection
semantics where the migration promises equivalence.

## Step 4: remaining state and legacy cleanup

Migrate the remaining game/audio/music/debug settings one family at a time.
Retain persisted debug settings and existing setter behavior.

Custom `global.*`, `scene.*`, `this.*`, and `other.*` context variables are a
separate approval boundary. Hub fields require explicit declarations, and class
fields have different storage contracts. Existing persistence targets variable
contexts and flat JSON keys; do not silently change saved data or invent new
serialization functionality.

Only retire the dynamic-variable registry, compiler/VM paths, and public host
APIs after all approved callers have migrated. Update interpreter and format
evaluation, instruction dumps, generated documentation, LSP metadata, debugger
inspection, and regression tests together.

Preserve directory-derived script function names, qualified type/enum names,
and dotted resource strings. Removing arbitrary dotted local identifiers or
changing directory-to-function naming requires a separate language decision.

## Object scripts: compiler foundation

Status: implemented, validated, and reviewed.

An object-script directory maps sources to a receiver class without changing their
path-derived identities. The file body becomes an initializer method; named `fun`
declarations become ordinary methods shared by every script targeting that class.
Method calls require explicit receivers. File-body `this.field` assignments infer
stored fields using constructor-style rules; named methods only update existing
fields. Returns retain ordinary method inference rather than becoming void-only.

The first increment provides compiler/embedding registration and tests using
existing class, method, field, and receiver-capture machinery. Initializer entries
are selected through the host method catalog by their source identity, such as
`entities.player`. Native Entity/Scene storage, project configuration, factory
binding, and named bound callbacks remain separate follow-up work.

The root `scene` API will be a current-context hub, not a replacement object value.
Object-script initializers and methods use their own typed `this`. Agree the
remaining data and callback contracts before changing those engine APIs.

Validation passed for receiver-bound initializer invocation, per-instance fields,
shared methods and overloads, ordinary return values, inline receiver captures,
editor snapshots, invalid receiver mappings, and native-property permissions.
The build, language/tooling/remaining CTest groups, grammar stability check, and
strict MkDocs validation passed. No new VM instructions were introduced.

Next: integrate native Entity/Scene field storage, project directory configuration,
factory initializer binding, and explicit receiver binding for named callbacks,
then implement the root scene facade in reviewable increments. The compiler
foundation alone does not enable object scripts in existing game projects.

## Object scripts: native scene storage

Status: implemented, validated, and reviewed within the approved scope.

This increment completes stored-field support on the existing native scene
reference before introducing Entity bindings or automatic game integration.

- Each native scene allocates one field-layout snapshot when created and
  initializes fields to their type defaults.
- Every reference to that scene shares its field values. Different scenes remain
  independent.
- Field declarations must be compiled before scene creation. Existing instances
  are not resized when the class later gains fields.
- Actual scene removal releases the stored fields and invalidates retained
  references, without changing queued removal or engine ownership.
- Scalar and struct access reuse the existing `asScriptObject` storage contract
  in the compiler, VM, and interpreter.
- Existing `scene.*` variables, game factories, and project configuration remain
  unchanged.

Validation passed for shared aliases, independent scenes, scalar/string and struct
fields, nested struct mutation, field-layout snapshots, and releasing stored
objects/self-references on removal. The build, language/tooling/remaining CTest
groups, packaged headless smoke project, grammar stability, and strict MkDocs
validation passed. No manual gameplay validation was performed.

Known limitation, explicitly deferred from this increment: a fault during a
compiled method can leave expression/register temporaries unreleased. One
reproduction is invoking an initializer that evaluates `new ScenePayload` before
writing a field through a removed scene reference. Scene removal releases its
own stored fields correctly; this is a separate execution-unwinding problem.
Low-level opcode inputs may be borrowed, so releasing registers inside failing
opcodes is not a valid general fix. Discuss an explicit exception-ownership
contract before implementing that follow-up.

Native entity reference/storage work follows below. Engine member migration,
configured object-script directories, factories, named callbacks, and the root
current-context `scene` hub remain separate follow-up contracts.

## Object scripts: native entity storage

Status: implemented, validated, and reviewed.

- Register the non-constructible `game.Entity` reference type.
- Each native entity supplies one stable reference through its C++ API and
  allocates one stored-field snapshot when created.
- References share their entity's custom fields; different entities remain
  independent. Fields start at their type defaults.
- Scenes continue owning entities. Entity removal releases its fields and
  invalidates retained references, including when its scene is removed.
- Compile fields before creating entities. Existing allocations do not expand
  when additional fields are declared later.
- Keep legacy `this.*` and `other.*` APIs, built-in entity members, callbacks,
  factories, and project configuration unchanged. Do not add another current-
  entity accessor or a compatibility alias in this increment.
- The deferred VM fault-temporary cleanup limitation remains separate.
- Preserve the user's `game.scene` accessor rename and align its existing
  consumers and documentation, without adding an old-name alias.

Validation passed for shared aliases, independent scalar/string and struct fields,
nested struct mutation, entity/parent removal, owned-field cleanup, fixed layouts,
and unchanged legacy entity APIs. The build, language/tooling/remaining CTest
groups, packaged headless smoke project, reproducible grammar generation, and
strict MkDocs validation passed. No manual gameplay validation was performed.

After review, migrate native entity members needed by existing initializer files,
then connect object-script directory configuration and factory invocation. Named
callback receiver binding and the root scene facade follow in separately reviewed
steps. Stored fields alone do not enable existing game scripts as object scripts.

## Object scripts: Nomad geometry values

Status: implemented and validated; awaiting review.

The direct entity-property increment was paused in favor of defining geometry
and derived behavior in Nomad before adding more native bindings.

- Add root `Point` and `Rectangle` structs in the game module's scripts.
- Use float fields; rectangles store top-left `x`/`y` and `width`/`height`.
- Supply zero/default and value constructors and movement methods.
- Expose rectangle `left`/`top`/`right`/`bottom` as read-only shortcut properties.
- Keep ordinary struct value semantics and permit unnormalized dimensions.
- Do not add syntax, compiler rules, or automatic property writeback.
- Leave native entity members and legacy `this.*`/`other.*` bindings unchanged.

Initial geometry validation passed for construction, movement, rectangle-edge calculations, value
copy independence, and module loading in analysis and executable compilation.
The build, language/tooling/remaining CTest groups, packaged headless smoke
project, reproducible grammar generation, and strict MkDocs validation passed.
No manual gameplay validation was performed.

After review, choose the minimal native geometry bridge for entity position/size
and implement derived operations in Nomad where possible. A native getter
returning a struct is a snapshot; mutations of that snapshot do not update the
entity unless the whole replacement is assigned back. Discuss any different
writeback behavior before implementation.

Entity nested views/methods, directory configuration, factory binding, named
callbacks, and the root scene hub remain subsequent reviewable increments.

## Object scripts: native entity scalar geometry

Status: implemented and validated within the approved scalar-first scope; awaiting review.

- Add writable `float` properties `x`, `y`, `width`, and `height` to `game.Entity`.
- Use the existing native getters/setters on the referenced entity, not the
  current entity context. Do not allocate shadow stored fields.
- Preserve `setX`/`setY` behavior: each resets the corresponding movement
  destination and invalidates position. Keep existing unrestricted size setters.
- Use the stable `EntityObject` reference's existing removal checks.
- Preserve legacy `this.*`/`other.*` APIs and selection behavior.
- Do not introduce structured position/size or native bounding-box properties.
  `setLocation` does not have the same destination behavior as coordinate
  setters, and native bounding boxes are not simply position plus size.
- Do not add compiler/VM instructions, class reopening, directory configuration,
  factory wiring, or fatal VM cleanup in this increment.

Validation passed for compiled typed receivers without shadow fields,
interpreter aliases and native storage, destination side effects, zero/negative
sizes, legacy context independence, and entity/scene removal. The remaining and
tooling CTests, compiler-export and module-runtime integration checks, test and
SDK builds, strict MkDocs validation, and byte-identical grammar regeneration
passed. Generated API output exposes all four members as read/write float
properties. No manual gameplay validation was performed.

Stop for review before selecting the next entity-member family needed by
initializer scripts. Structured geometry APIs require a separate writeback
decision; directory configuration and factory binding follow once the necessary
native members are available.

## Object scripts: entity rectangle backing

Status: native backing-storage wiring implemented and validated; awaiting review.

- Keep the existing Nomad `Rectangle` as the geometry type. Do not duplicate its
  declarations in C++ or compile module sources a second time.
- The game module compiles `Point` and `Rectangle` through normal source loading.
  Do not add a separate rectangle-validation pass or preparation hook to Game.
- Standalone C++ Game creation continues to register APIs without compiling
  scripts. Hosts compile the same module sources without another preparation API.
- Resolve types, fields, and callable signatures as the native `Rectangle` and
  `Point` bindings are connected. Report lookup/type failures at those connection
  sites rather than preflighting the declarations in Game.
- Preserve additional rectangle properties such as `topLeft` and `size`.
- Entity owns the constructed Nomad rectangle through its generated wrapper.
  Use cached float-field offsets; allow other fields and preserve their
  constructor execution and ownership.
- Native Entity construction now requires a Game-backed `Scene&`. The explicit
  `Runtime&` and nullable-scene constructor were replaced in the reviewed
  wrapper-adoption increment. Isolated entity tests use a headless Game and Scene;
  no detached-entity context or fallback is retained.
- Return native position and size as point values. Do not keep a C++ position/
  size mirror or execute script accessors every frame. Previous position,
  velocity, and destination remain distinct engine state.
- Preserve public scalar properties, coordinate meaning, movement destinations,
  physics synchronization, unrestricted dimensions, and script initialization.

Focused regressions cover actual Nomad construction, reordered fields and extra
owned fields, binding failures at entity creation, separate entities, physics
and bodyless movement, and destination preservation. Existing headless rendering
and object-script tests use the real module geometry scripts.

The remaining/tooling CTests, compiler exports, packaged graphical smoke under
SDL dummy drivers, runtime/test/compiler/CLI builds, strict MkDocs validation,
and byte-identical grammar regeneration passed. No manual gameplay validation
was performed.

Next after review: decide the public geometry snapshot/writeback contract, or
select the next entity-member family needed by initializer scripts. Entity
coordinates remain anchor/body positions, not rendered or collision bounding
boxes. Do not expose a mutable rectangle member or add automatic writeback
without another behavioral decision. Directory configuration, factory receiver
binding, and named callbacks remain subsequent increments.

## Native type adapters and generated wrappers

Status: runtime foundation and class/struct/hub generation are validated.
Entity adoption is implemented and its affected checks are validated; awaiting
review. The broader remaining-unit suite has two unrelated logging diagnostic
assertion failures.

Approved sequence:

1. Share runtime-local member/signature resolution through `TypeAdapter` and the
   existing `ScriptBindings` cache. Keep the generated logging configuration and
   enum contracts intact.
2. Add separate bound object and struct wrappers. Struct wrappers explicitly own
   a snapshot or borrow live typed storage; no automatic writeback. Handwritten
   `NomadPoint`/`NomadRectangle` wrappers expose the existing fields, methods, and
   properties without duplicating Nomad behavior.
3. Extend the existing explicit binding generator for ordinary classes, structs,
   and hubs, covering variables, constants, properties, function/method
   overloads, and constructors where applicable. Hubs use receiverless adapters
   with their own hub/context-variable/constant/property/callable IDs, not
   object or struct receivers. Preserve nested hub qualification and existing
   hub getter/setter semantics.
   Generate Point/Rectangle wrappers and replace the temporary handwritten
   implementations; do not maintain parallel handwritten and generated APIs.
   Preserve enum mappings, deterministic outputs, and nonmutating freshness
   checks. Discuss the analysis path for native-backed declarations before
   loading native modules or adding a build dependency cycle.
4. Adapt Entity to use the generated rectangle wrapper/cache, then select other
   game objects for adoption in reviewed increments. Preserve destination resets,
   physics synchronization and native reference lifetimes. Require Game-backed
   scenes rather than retaining detached entities.

Steps 1 through 3 were completed and reviewed. The current increment covers
Entity adoption in step 4 and stops before another game-object consumer.
Analysis remains script-only, without
native-module loading or build cycles. The generated game names are
`nomad::generated::game::Point` and `nomad::generated::game::Rectangle`; the old
handwritten public names/headers are removed without compatibility aliases.
Contracts bind only the members actually used by a wrapper; fields,
properties, and methods keep their distinct IDs. Field access uses resolved
storage, while constructors/accessors/methods use existing typed interpreter
calls. No new VM instructions, class/struct execution unification, global IDs,
Game validation pass, or public native geometry member is introduced.

The runtime foundation's bindings CTest passed, including existing generated logging/enum contracts
and focused cache, exact-signature, native-object, property/method, owned-field,
borrowed-alias, snapshot, and empty-struct regressions. Runtime/test/compiler/CLI
builds, module-runtime integration, packaged graphical smoke under SDL dummy
drivers, strict MkDocs validation, retained binding freshness, and byte-identical
grammar regeneration also passed. No manual gameplay validation was performed.

The generator now covers public stored members, properties, constructor/method
overloads, receiverless methods, and nested hub interfaces. Class-valued data
uses non-null references and struct results are owned snapshots; neither null
syntax nor implicit writeback is added. Private setters are omitted. Stored hub
struct variables, callbacks/generic value kinds, and native-only API analysis
remain unsupported with explicit errors. Enum mappings and legacy logging output
are preserved; generation remains explicit and inventories remain passive.

Dependencies are analyzed for declaration snapshots, then the complete source
graph is analyzed together so open hubs share their existing initializer.
Snapshots compare declaration names/signatures rather than IDs from another
runtime. No compiler or language changes are required.

Completed validation covers real emitted C++ for game geometry and a representative
class/struct/hub fixture, snapshot/reference behavior, full-length strings,
visibility, cache/signature failures, deterministic outputs, and nonmutating
freshness checks. The bindings and compiler-export CTests, module-runtime
integration, and packaged graphical smoke passed. Runtime/test/compiler/CLI
builds, strict MkDocs validation, all retained binding freshness checks, and
byte-identical grammar regeneration passed. No manual gameplay validation was
performed.

Entity now owns a generated Rectangle and shares Game-owned ScriptBindings,
Interpreter, and VM. Construction runs the Nomad value constructor; scalar
updates use the wrapper's cached fields, without per-entity VMs, synchronized
native mirrors, or per-frame script calls. Game initialization does not bind
geometry. Failed binding remains retryable after declarations are compiled.
The Game destroys its scenes/entities before its interpreter/cache and runtime.

The user approved replacing the nullable-scene/explicit-runtime constructor with
Game-backed Scene ownership. No second detached lifetime path was introduced.
Existing isolated tests were migrated to headless Game/Scene ownership.

Entity/Game geometry, scene ownership, extra-field cleanup, physics, movement
destinations, and headless rendering cases passed within the remaining-unit
suite. The suite still fails two unchanged assertions in LogModuleTest's
missing-definition/stale-binding diagnostics test; those were not changed.
Bindings, tooling, module-runtime integration, packaged graphical smoke,
runtime/test/compiler/CLI builds, and strict MkDocs validation passed.
No manual gameplay validation was performed.

Further camera-storage adoption is paused for declaration-first native bindings.
Public snapshot/writeback changes still require a separate decision.

## Declaration-first game module bindings

Status: generic class/struct constructor privacy and shared compiler-side
visibility queries, bodyless foreign callable declarations, and the real
post-compile binding fixture are implemented and validated. The source modifier
rename to contextual `foreign` is complete. Typed class/hub implementation-binding
helpers and the game/application-VM ownership split are implemented and validated.
Queued Scene/Entity initializers now use owned closures and are validated.
Named delegate declarations, optional return types, and callback-parameter type
references are also implemented and validated. Awaiting review before
closure-valued forwarding/invocation and notification return-value handling,
which precede the revised Nomad-owned object migration.

Scope and contracts:

- Keep collections unchanged, including their type factories, constructors,
  defaults, storage, indexers, and iteration.
- Use ordinary `class` declarations. `foreign` describes functions, methods,
  properties/accessors, and constructors, not a separate class category.
- Foreign callable declarations have no body and no terminating `end`. Foreign
  properties declare their type and optionally a following `set`; existing
  visibility rules apply. Value-returning foreign callables need explicit return
  signatures because there is no body to infer. Use a trailing `return Type`
  clause, for example `foreign fun measure amount:int return float`; omitting the
  clause means `void`. Constructors have no return annotation.
- `foreign` is contextual before `fun`, `prop`, or `init`, not a globally reserved
  keyword. Preserve existing variable, field, method, and function identifiers.
- Replace the source modifier `native`, without retaining a syntax alias.
  Keep C++ `Native*` APIs, backend metadata, allocation, binding, and module
  lifecycle semantics unchanged. Broader C++ API renaming is not approved.
- Move game type/member declarations, signatures, visibility, documentation,
  and suitable hubs/enums/constants to Nomad. Implement ordinary behavior in
  Nomad where practical. C++ supplies engine objects, resource/lifecycle behavior,
  and foreign implementations without duplicating the source signatures.
- Reuse existing metadata, callable resolution, interpreter APIs, and VM
  instructions. Keep Runtime/TypeManager ownership unidirectional. Do not add
  global IDs, a declaration seal, native-library loading during generation, or
  a parallel module-registration pipeline.

Module lifecycle:

1. Configuration: every module may configure compiler extensions, type families,
   and source discovery. Declaration metadata needed by scripts must exist
   before resolving their bodies.
2. Compilation: compile module and user scripts together. Foreign signatures
   and accessor availability participate in normal resolution without requiring
   their implementation callbacks during source-only analysis.
3. Post-compile: modules attach implementations through the existing
   `compilationCompleted` callback. Missing or incompatible required bindings
   stop execution; finish all bindings before script initialization.
4. Execution: initialize scripts, then the selected module executes its entry
   point and takes over the application.

Reviewable sequence:

1. Add private class/struct constructors through the existing visibility model.
   An explicit private constructor suppresses the implicit public default.
   Resolve overloads before checking access; do not fall back to a public
   overload. Preserve lexical access in methods, closures, and format expressions,
   and keep trusted host invocation. Generated public `create` APIs omit private
   constructors, including legacy configuration-class shapes.
2. Move `canAccessMember` and `canAccessConstructor` out of Runtime into shared
   `nomad::compiler` queries declared in `compiler/AccessPolicy.hpp`. They take
   a const Runtime plus explicit lexical/source context, without requiring a
   Compiler instance. Update compiler, interpreter parsing, editor,
   documentation, and binding-generator callers; remove the old Runtime APIs
   rather than keeping shims. Preserve all access/diagnostic behavior and
   trusted host invocation. Leave underlying Runtime type/hub privacy queries
   and broader access-policy separation unchanged.
3. Add bodyless native callable declarations and prove one fixture end-to-end:
   a writable property, a method, and a private native constructor. Attach real
   C++ implementations after compilation; test failure before initialization or
   entry, plus analysis without implementations. Stop for review.
   Approved follow-up: rename the source modifier to `foreign`, update related
   diagnostics/examples/editor grammar and tests, and preserve contextual
   identifiers. Validate and stop for review before generator changes.
4. Extend the existing generator with typed implementation-binding helpers for
   class and hub callables. Preserve current wrapper/enum interfaces, ownership,
   visibility, deterministic output, and nonmutating freshness checks.
   Approved host contract: per-callable helpers such as
   `CounterForeignBindings::bindAdvance<MyCounter>(bindings, callback)`.
   Class callbacks receive the concrete C++ receiver by reference; constructor
   callbacks return an owned pointer to that C++ receiver type. Hub callbacks
   have no receiver. Generate bindings for private foreign constructors/setters
   without adding public wrapper factories/setters. Reuse runtime-local
   adapters, exact signature resolution, existing VM calls, and value marshalling.
   Bind implementations only after compilation; do not re-register signatures
   or unify native/script allocation. Stop for review before step 5.
5. Separate game configuration/resource preparation from binding-dependent
   runtime startup where needed. Reuse the four phases above without a Game
   geometry-validation pass.
   Approved ownership: the host owns Runtime, Compiler, and VirtualMachine;
   Game never creates or owns them, including in its headless path. Game may own
   an Interpreter facade and game-specific ScriptBindings cache borrowing those
   host services. ModuleContext supplies the application VM, and Game attaches
   to it after successful compilation through the existing completion callback.
   Preserve current SDL/splash/resource preparation timing and parallel sprite
   loading/compilation. Analysis and packaging do not require an application VM.
   Direct C++ callers supply and retain their Runtime/VM explicitly.
   The approved scope is the application VM only: retain the debug console's
   isolated evaluation/inspection VMs rather than redesign their provisioning.
6. Prepare callable support before migrating more game declarations:
   1. Replace Scene/Entity initializer callable-ID parameters and queued fields
      with owned closures, reusing the existing Closure implementation. Capture
      at the request site, move ownership into the creation event, and invoke
      after construction in the new scene/entity game context. Preserve names,
      legacy call syntax, and the order: construction, init closure, optional
      post-create closure. Release captures when requests finish or are canceled.
      Keep this independent increment reviewable and stop for review.
   2. Replace the source declaration keyword `event` with `delegate`, without a
      second `callback` declaration keyword. Declarations are bodyless; an
      optional trailing `return Type` declares a result and omission means void.
      Named delegate signatures must be usable as parameter types. Reuse shared
      callback signature resolution, comparing parameter types/order and return
      type rather than parameter names. Preserve distinct notification identities
      even when signatures match.
      Approved model: each declaration links a named callback signature used in
      type positions with its own notification identity used by `this.on` and
      trigger APIs. Reuse existing callback descriptors and notification catalogs;
      use the C++ `Delegate*` declaration metadata names introduced by the host
      rename. Predeclare names before resolving signatures so
      source/file order does not control whether a delegate type is available.
      Closure-value forwarding/invocation and non-void notification handling
      remain separate reviewed increments.
   3. Make the existing Closure a NomadObject with reference-counted lifetime.
      Existing owning C++ handles must release their references rather than
      directly delete the closure. Preserve capture snapshots, typed cleanup,
      invocation, and window-callback reentrancy. Validate this independent
      ownership foundation and stop before changing delegate-value storage or
      introducing VM instructions.
   4. Support passing, forwarding, and invoking delegate parameters with captured
      closure state intact. Extend generated bindings for those values before
      moving callback-bearing game APIs; do not reduce closures to callable IDs.
      Review generic closure creation/indirect-invocation operations before
      adding instructions; the ownership approval does not approve those changes.
   5. Event registration may accept delegates that return values. Invoke each
      handler normally, discard its result through normal ownership cleanup, and
      warn once at registration for a non-void result. Do not skip handlers,
      suppress execution failures, log every dispatch, or invent result
      aggregation semantics.
7. Migrate ordinary Entity/Scene state and real constructors into Nomad classes
   composed of reusable native resources. Retire the existing Entity/EntityObject
   and Scene/SceneObject engine/wrapper pairs as their replacements become
   complete; do not introduce another native Entity/Scene implementation or
   duplicate their state. Keep genuinely native resources, physics, and rendering
   operations in C++. Game consolidation remains a separate reviewed step.

The actual Entity constructor should initialize Nomad-declared members, for
example scene, id, coordinates, and layer. A separate per-Entity variable-map
argument/value bag then becomes unnecessary. The earlier private-foreign
constructor preference is superseded: do not add an artificial ID-wrapper
constructor, an empty incompatible constructor, or an intentionally failing
constructor in place of real initialization.

Use ordinary ScriptObject construction for Entity/Scene and existing native
constructors for resources they reference. No allocation bridge, native payload
extension, or game-specific VM rules are needed. Preserve engine ownership,
removal invalidation, setter effects, and legacy `this.*`/`other.*` behavior while
state moves to Nomad. The supplied init-script closure remains separate from the
real constructor. Do not change collection allocation/defaults.

Validate each increment with focused language/binding/module-host regressions,
the required CMake build, and relevant runtime/documentation checks. Stop after
the native declaration/binding fixture for review before generator changes.

Constructor-privacy validation: language, bindings, tooling, compiler-export,
and LSP-process CTests passed. New regressions cover class/struct lexical
factories, callbacks, format expressions, interpreter frames, trusted host
construction, overload access rejection, generated public factories, public
documentation, and constructor highlighting. The remaining-unit suite has only
the two previously observed LogModuleTest diagnostic assertion failures.
Runtime/test/compiler/CLI/LSP builds, strict MkDocs, and reproducible TextMate
grammar regeneration passed. Collections and game API declarations were not
changed; native syntax and implementation binding were not part of that increment.
No manual editor or gameplay validation was performed.

Access-policy relocation: both queries now live in `compiler/AccessPolicy.hpp`
and use const runtime metadata with explicit lexical/source context. All
compiler, interpreter-parsing, editor, documentation, and generator callers
were migrated; the old Runtime methods were removed. Underlying type/hub
privacy queries and language behavior remain unchanged. Existing language,
binding, tooling, compiler-export, and LSP-process CTests passed. The broader
remaining-unit suite still reports only the two known logging assertions.
Runtime/test/compiler/CLI/LSP builds and strict MkDocs passed. No native syntax,
game declarations, or collection behavior changed.

Native declaration/binding foundation: source signatures now support free/hub
functions, class/struct instance methods, typed properties with optional setters,
and private native constructors. Value-returning headers use `return Type`;
void headers omit it. Declarations have no body or terminating `end`. This
foundation originally used contextual `native`; the approved nomenclature
increment below replaces that spelling.

Real C++ fixture implementations bind after module and user sources compile
together. The fixture exercises native object construction, computed/writable
properties, instance methods, hub accessors, Nomad methods calling native members,
and initializer/entry order. Focused tests cover typed struct storage,
setter/constructor privacy, malformed declarations and public type exposure,
wrong-category/empty bindings, analysis without implementations, and successful
startup retry after a missing binding. Missing implementations fail explicitly
before initialization or entry; native callback access also reports an explicit
unbound-call error.

Language, bindings, tooling, compiler-export, LSP-process, module-runtime
integration, and packaged graphical smoke CTests passed. The broader
remaining-unit suite retains only the two known LogModuleTest diagnostic
assertions. Runtime/test/compiler/CLI/LSP builds, regenerated documentation
staging plus strict MkDocs, and byte-identical TextMate regeneration passed.
The grammar handles bodyless native headers without consuming the containing
class/hub `end`; editor signatures/properties work without C++ implementations.
No manual editor or gameplay validation was performed.

Stop boundary: no generated implementation-binding helpers, game declaration
migration, collection changes, allocation unification, or resumed camera-storage
adoption in this increment. Next is step 4, typed class/hub binding helpers in the
existing generator, followed by game configuration/startup separation and the
reviewed Entity/Scene migration.

Foreign nomenclature increment: `foreign fun`, `foreign prop`, and
`private foreign init` replace the source modifier `native`, with no syntax alias.
`foreign` remains an ordinary identifier outside declaration headers. Parser
diagnostics, source fixtures, language/editor regressions, the language guide,
embedding/CLI references, and generated highlighting use the new terminology.
Grammar keyword highlighting is contextual rather than marking ordinary
`foreign` identifiers as control words.

Language/tooling, compiler-export, and LSP-process CTests passed, including real
post-compile C++ fixture execution, constructor/setter privacy, ordinary identifier
use, and rejection of the former declaration syntax. Runtime/test/compiler/CLI/LSP
builds, refreshed documentation staging with strict MkDocs, and byte-identical
grammar regeneration passed. C++ `Native*` APIs, module lifecycle, allocation,
collections, and game declarations are unchanged. No manual editor or gameplay
validation was performed. Stop for review before step 4.

Typed implementation-binding helpers: generation now emits separate
`<Type>ForeignBindings` and `<Hub>ForeignBindings` classes. Per-callable helpers
bind exact typed C++ signatures through the existing runtime-local adapters
without repeating declarations. Concrete C++ class receivers are borrowed
references; class constructors transfer owned, non-null pointers. Private class
methods/constructors and private setters remain host-bindable without exposing
private public-wrapper entry points. Existing script wrappers, enum conversions,
legacy logging output, passive CMake inventories, and dependency wrapper scope
are preserved.

The retained foreign fixture compiles generated C++ and executes real C++ object
construction, instance properties/methods, hub overloads/accessors, embedded-null
strings, enums, shared object references, configuration wrappers, and full struct
snapshots. Regressions cover exact callback types, empty/null callbacks, mutable
capture state, incompatible callable implementations, cross-runtime results,
helper-name collisions, and deterministic/nonmutating output freshness.

Generator validation also exposed and fixed two hub catalog gaps: source-declared
foreign functions now appear as hub members, and hub properties remain enumerable
even when the module declares no class/struct/enum. Accessor implementation names
stay out of ordinary hub function registration. Focused hub-only generation
coverage verifies these declarations are discoverable.

Bindings, language, tooling, compiler-export, LSP-process, and module-runtime
integration CTests passed. The first integration run timed out during OS
application packaging; an unchanged retry passed. Runtime/test/compiler/CLI/LSP
builds, refreshed strict documentation validation, retained-output freshness,
and byte-identical grammar verification passed. No manual editor or gameplay
validation was performed.

Stop boundary: struct receiver implementations, free functions outside hubs,
file-private hub declarations, callback-valued signatures, and generic collection
signatures still use manual binding APIs. No game declarations, collection
semantics, allocation unification, or camera storage were changed.
Next is step 5: separate game configuration/resource preparation from
binding-dependent startup using the approved module phases; then migrate Entity
scalar declarations, Scene, and other game APIs in reviewed increments.

Game startup/ownership separation: ModuleHost now owns and exposes the
application VM alongside its Runtime and Compiler. ModuleContext supplies that
borrowed VM to application modules; analysis and packaging have no application VM.
Game configures its API and resources against a caller-owned Runtime, then
attaches the host VM after successful compilation through the existing
`compilationCompleted` callback, before script initialization or entry execution.

Game no longer creates or owns an application Runtime or VM, including in its
headless factory. Direct C++ callers supply both lifetimes. Game retains its
borrowed-runtime binding cache and Interpreter facade; script-state shutdown
releases those views before host services are destroyed. A missing VM, a VM from
another Runtime, or replacement of an attached VM fails explicitly. Resource,
SDL/splash, audio, and parallel sprite-loading timing are unchanged. No geometry
validation pass, new module phase, or game declaration migration was added.
The debug console's isolated evaluation/inspection VMs remain unchanged, as
approved separately from application-VM ownership.

Focused regressions verify that Game borrows the exact host VM, does not execute
or attach it during configuration, attaches it before initializers, uses it for
entry, and can be destroyed without destroying host language services. Analysis
compiles the same game API without an application VM. Direct game/audio/rendering
test consumers now retain their Runtime/VM explicitly.

Audio and tooling CTests, the new game lifecycle regressions, compiler exports,
LSP process, module-runtime integration, and packaged graphical smoke passed.
The remaining-unit suite reports the two previously known LogModuleTest
diagnostic assertions and an unchanged contextual-foreign grammar-keyword
assertion in NativeStringMemberTest; these unrelated failures were left untouched.
Runtime/test/compiler/CLI/LSP builds and refreshed strict documentation validation
passed. No manual editor or gameplay validation was performed.

The next step was subsequently revised to the closure/delegate prerequisites and
single-object, Nomad-owned state target described above. No Entity scalar-only
or private-foreign constructor migration was implemented.

Initializer closure increment: Scene/Entity creation APIs and their queued events
now own initializer closures instead of callable IDs. Native callback entry
points capture at the request site; by-name and tile-map initializers use the same
closure path. Deferred invocation keeps captured values alive after the requester
returns and targets the newly created scene/entity game context. Construction,
initializer, and optional post-create callback retain that order, and existing
scene/entity naming is preserved. Unknown named entity initializers are reported
before a creation request is queued.

Focused regressions pass for captured scene/entity initializers, text entities,
post-create ordering, unchanged request targets, and typed capture release on
completion, deferral, cancellation, and game script-state shutdown. The
remaining-unit suite retains only the two known LogModuleTest diagnostic
assertions and the unchanged NativeStringMemberTest foreign-keyword assertion.
Runtime/test/compiler/CLI/LSP builds, module-runtime integration, packaged
graphical smoke, and refreshed strict documentation validation passed.
No manual editor or gameplay validation was performed.

Stop for review. The next increment introduces the `delegate` declaration,
optional `return Type`, and named callback signature references while preserving
notification identity. Delegate values must retain closures when forwarded or
invoked. Notification handlers with results will execute normally, warn once at
registration, and discard results with ordinary cleanup; no aggregation policy
is introduced. No delegate syntax, event-keyword rename, handler-result behavior,
or GameObject/EntityObject/SceneObject consolidation was implemented in this
closure increment.

Delegate declaration foundation: `delegate Name name:Type ... return Type`
replaces the source keyword `event`, with no syntax alias or separate callback
declaration keyword. The return clause is optional and defaults to void.
Declarations work at script/hub scope and are predeclared before signatures, so
callbacks can refer to later declarations or types in other sources.

Each declaration links a named FunctionType to a distinct DelegateId. Callback
compatibility compares parameter types/order and return types rather than
parameter names, including recursive delegate signatures. Existing named and
inline callback arguments use those signatures without a parallel callable
system. Notification identities remain separate even for equivalent signatures.
C++ declaration metadata now uses Delegate names; TypeManager owns the linked metadata and
Runtime publishes notification names in hubs.

Focused regressions cover void/value-returning declarations, cross-source
references, actual typed callback execution and captures, mismatched signatures,
malformed headers, private type exposure, recursive compatibility/visibility,
notification identity, and rejection of the former event syntax. Allocation
failure coverage verifies that callback metadata is not published without its
declaration and that completed catalog metadata remains valid.
Editor hover exposes delegate signatures; regenerated grammar scopes declaration
names without opening an end-delimited block.

Language, bindings, tooling, compiler-export, LSP-process, module-runtime
integration, and packaged graphical smoke CTests passed. The broader remaining
suite retains only the two known logging assertions and the unchanged
foreign-keyword highlighting assertion. Runtime/test/compiler/CLI/LSP builds,
refreshed strict MkDocs validation, and byte-identical grammar regeneration
passed. No manual editor or gameplay validation was performed.

Stop for review. Closure-value storage, forwarding/invocation from Nomad, and
generated C++ delegate-value bindings are next. Return-valued delegates already
work for individual callback parameters; notification registration/dispatch
currently reports an explicit void-only diagnostic until the approved
warn-on-registration and safe result-discard policy is implemented.
No new VM instructions, object-allocation changes, or game-object consolidation
were added in this increment.

Closure ownership foundation: Closure now derives from NomadObject, without a
second callable wrapper or a parallel capture implementation. Existing
default-deleting owners use reference-releasing ClosureOwner handles; shared
window-callback handles preserve the releaser when taking ownership.
Capture and execution behavior, callable-ID argument passing, and notification
result policy remain unchanged.

Focused lifetime regressions verify that RuntimeValue references preserve
captured strings and class objects after unique/shared host owners release
their references. Queued scene/entity closures remain alive when retained
separately after completion or cancellation, and release captures after the
last reference. Existing struct, empty-capture, receiver, and failure-cleanup
coverage remains passing.

Runtime/test/compiler/CLI/LSP builds, the language CTest, module-runtime
integration, and refreshed strict MkDocs validation passed. The remaining-unit
suite reports only the two known LogModuleTest diagnostic assertions and the
unchanged NativeStringMemberTest foreign-keyword assertion. No manual gameplay
validation was performed.

Stop for review before delegate-value storage/forwarding/invocation or
generated-binding changes. No new VM instructions or delegate argument ABI
changes were added; creation/indirect-invocation operations still need review.

Reference-handle foundation: the header-only Reference<T> manages strong
NomadObject references. Borrowed-pointer construction retains; explicit adopt
takes over an existing reference. Copies retain, moves transfer,
destruction/reset release, and detach transfers the raw reference to the caller.
Forward-declared members and safe derived-to-base transfers are supported.
Existing ClosureOwner handles are unchanged in this first step; their
follow-up alias will be ClosureRef, not ClosureOwner. Broader adoption and
delegate-value behavior remain separate steps.

The required test-target build and four focused reference lifetime regressions
passed. The language CTest has one unrelated stale event-dispatch diagnostic
expectation in CallableCatalogTest; the remaining-unit CTest retains the three
known logging/highlighting assertions. The user-approved corrections to two
stale createEvent argument-factory calls in CallNode.cpp are included.
Refreshed strict documentation validation passed. Stop for review before
migrating Closure handles or other consumers.

Counted-reference migration: ClosureOwner and shared window/audio callback
handles now use ClosureRef, an alias of Reference<Closure>. Counted game
object/storage/font handles, collection iterators and snapshots, cached empty
arrays, the runtime string pool, binding/interpreter receivers, and temporary
construction guards now use Reference<T>. New/factory references use explicit
adopt; raw ownership-transfer results use detach. Callback self-replacement
retention and immediate scene/entity/window invalidation are preserved.

Borrowed pointers, raw RuntimeValue/typed-storage slots, native resource
ownership, and the intentionally process-lifetime empty-string sentinel remain
unchanged. Collection defaults, shapes, snapshot values, and nested sharing
semantics do not change.

The full ALL_BUILD target passed. Focused copied-closure, queued-reference,
snapshot-factory lifetime regressions and existing window callback self-clearing
checks passed. Audio, bindings, tooling, value-cleanup contract, module-runtime
integration, and packaged graphical smoke CTests passed. The language and
remaining-unit CTests retain only the same four unrelated diagnostic/highlighting
assertions described above. Refreshed strict MkDocs validation passed.
No manual gameplay validation was performed.

Stop for review. The next step is closure-backed delegate storage, forwarding,
and invocation. Delegate arguments still carry callable IDs; no delegate ABI,
notification-result policy, new VM instructions, generated delegate bindings,
or game-object consolidation was implemented in this migration.

Reference alias convention: each NomadObject-derived C++ type declares its
`<CppTypeName>Ref` alias for Reference<T>. Existing counted handles use these
names, including NomadObjectRef, NomadStringObjectRef, EntityObjectRef, and the
existing ClosureRef. Non-reference-counted engine classes and borrowed raw
pointers are unchanged. The convention is recorded in contributor instructions.
The full build, bindings CTest, existing reference/snapshot lifetime regressions,
and refreshed strict documentation validation passed. The remaining-unit CTest
retains only its three known logging/highlighting assertions. No runtime behavior
changed; delegate-value behavior remains the next separate step.

Approved delegate-value increment: bare delegate identifiers remain values for
assignment, storage, return, and forwarding. Invoke them through an ordinary
typed `invoke` method on the callback descriptor. Do not recognize `invoke`
specially in the compiler. Reuse normal native constructor/method registration,
object storage instructions, and existing closure capture/typed invocation.
Copies share the same closure without recapturing; capture snapshots retain
their existing semantics. Defaults are null and invocation fails explicitly
for an unbound value. Native callback consumers retain actual ClosureRefs rather
than recreating closures from callable IDs. No new VM instructions are approved
or needed for this approach. Generated bindings, notification return handling,
and consolidated game objects remain later increments.

Approved failure-path refinement: the native delegate invocation frame borrows
the scalar result register until execution succeeds and transfers the completed
result. An interrupted bytecode register is not a typed return value and must
not be released as one. Existing typed arguments, captures, and struct result
storage retain normal cleanup. This is not general VM unwinding of script locals
or nested native-call arguments; broader fatal-fault recovery remains deferred.

Delegate-value increment completed: FunctionType uses the existing class
reference storage and owns a normal native invoke method registered through
the type-local callable catalog. The compiler does not recognize the name
invoke specially, and no new instructions were added. Callback construction
uses the existing native-constructor operation and capture implementation.
Native functions, methods, handlers, actions, systems, and timers retain actual
ClosureRefs. Forwarding, returns, and fields preserve closure identity.

Focused regressions cover invocation after the creator returns, compatible
delegate names, captured state, normal interpreter member calls, native-returned
callbacks, forwarded notification handlers, void/scalar/reference/struct/empty
results, incompatible arguments, unbound defaults, and failure-path capture
cleanup. The approved native-frame result-ownership fix is included; general
script fault unwinding remains unsupported.

ALL_BUILD, bindings, tooling, audio, value-cleanup, compiler exports, LSP process,
module-runtime integration, and packaged graphical smoke passed. Language and
remaining-unit CTests retain only three unrelated assertions: the stale
event-dispatch diagnostic expectation and the two LogModuleTest diagnostic
assertions. Refreshed strict documentation validation and reproducible TextMate
regeneration passed. No manual editor or gameplay validation was performed.

Stop for review. Next extend generated C++ bindings to preserve delegate values,
then implement the separately approved non-void notification warning/result
discard policy. Game-object allocation/consolidation remains a later step.

Approved generated-delegate bindings: emit a copyable typed C++ wrapper for each
named delegate, backed by the existing ClosureRef. Invoke with an explicit
Interpreter argument so retained wrappers do not borrow a temporary native-call
facade. Preserve unbound values during round-trips and fail explicitly on
invocation. Reuse normal callback methods, TypeAdapter, and typed marshalling;
there is no second closure implementation. Foreign binding helpers accept and
return these wrappers with signature/runtime validation. Wrapping existing
closures is in scope; constructing Nomad closures from arbitrary C++ lambdas
is not. Notification-result policy and game-object consolidation remain separate.

Generated-delegate increment completed: public named delegates now produce
copyable typed wrappers using CallbackTypeWrapper and the existing runtime-local
TypeAdapter cache. Generated callable/field/property marshalling and foreign
implementation helpers preserve ClosureRef identity, including unbound values
and structurally compatible delegate signatures. No interpreter facade is
retained by the callback wrapper; invocation takes one explicitly.

The retained foreign fixture compiles generated C++ and executes copied/retained
callbacks after their native receiver returns, class and hub callables,
delegate-valued fields/properties, embedded-null strings/captures, independent
struct values, empty structs, void handlers, and higher-order delegates.
Regressions reject incompatible signatures, forged non-closure values, wrong
runtimes and foreign results, and verify failure-path reference cleanup.
Recursive delegate wrappers compile; generator coverage verifies recursive
signatures, referenced dependency traversal, naming collisions, deterministic
output, and nonmutating freshness checks.

ALL_BUILD, the binding CTest, module-runtime integration, retained output
freshness, and freshly staged strict MkDocs validation passed. Existing logging
and language diagnostic baseline assertions were outside this focused check;
the broader unit suites were not rerun. No manual editor/gameplay validation
was performed.

Stop for review. Next is non-void notification handling: execute each handler,
warn once when registered, and discard results through normal typed cleanup.
The Nomad-owned game-object migration follows after its separate design review.

Approved notification-result increment: registration uses the declared
delegate's complete signature, including its return type. Return-valued handlers
execute normally; each successful registration or replacement warns once that
the result is ignored. Dispatch does not repeat the warning or aggregate values.
Extend the existing no-result closure execution overload with the typed call
frame so scalar/reference/struct/empty results are released without copying.
Raw result-returning APIs keep their existing limits. Preserve handler errors,
capture ownership, and callback self-replacement; no instructions or general VM
fault-unwinding policy are introduced.

Notification-result increment completed: return-valued declarations now register
and dispatch with their complete signatures. Game notification registrations
warn once per registration/replacement; handlers still execute and their
results are discarded through normal type cleanup, without aggregation or
per-dispatch warnings. The no-result closure API supports full and empty struct
results without copying them and preserves the enclosing registers. Raw
result-returning APIs and explicit-argument limits are unchanged.

Regressions verify named/forwarded signature checks, actual handler execution
across entities, scalar/string/object/struct/empty/void results, exact warning
counts across repeated dispatch and replacement, self-replacing callbacks,
propagated errors, and stable owned-value/capture lifetimes. Fault-injection
coverage verifies zero result copies when discarding structs.

ALL_BUILD, bindings, audio, value-cleanup, compiler exports, module-runtime
integration, packaged graphical smoke, and refreshed strict documentation
validation passed. The language and remaining-unit CTests retain only their
three known unrelated assertions: the stale event-dispatch diagnostic text
and two LogModuleTest diagnostic assertions. No manual editor or gameplay
validation was performed.

Closure/delegate prerequisites are complete. The subsequently implemented host
allocation bridge is superseded by the composition direction below.

### Approved Nomad game-object composition

Entity and Scene are ordinary Nomad classes. Their fields, defaults, real
constructors, and expressible behavior belong in module `.nomad` sources.
Generated C++ wrappers access those same objects; they are not another
hand-maintained engine implementation.

Native objects represent reusable resources or services, such as physics worlds,
physics bodies, textures, and fonts. Construct them through existing native/
foreign constructors and reference them from ordinary Nomad fields. Do not
replace the old Entity/Scene classes with an equally broad native state bag.
No custom allocator registration, allocation-state tracking, source syntax,
VM instructions, or collection behavior changes are part of this approach.

The field inventory supports moving identity, geometry, movement configuration,
animation playback, text layout, entity/layer membership, camera state, tile
data, action mappings, and scheduling state to Nomad. Sprite and animation
descriptors are mostly ordinary data; their texture resources remain native.
Generic signature-erased delegate dispatch still uses the existing runtime
machinery until an actual migration requirement is separately reviewed.

Preserve immediate logical removal and native-resource invalidation even when
script references survive. Parent/child references follow the reviewed downward
lifecycle ownership and explicit teardown contract: removed entities reference
the inactive placeholder scene, which does not own them. Preserve setter side
effects, creation/init-script/post-create order, and selection semantics. The
host continues to own Runtime, Compiler, and the application VM; this does not
change Game's service responsibilities.

Reviewable sequence:

1. Remove the unused host allocation bridge, its reentrancy tracking and
   allocator-only teardown, and its nongame fixtures. Restore normal script
   construction while retaining existing constructor, native-binding, closure,
   generated-wrapper, and cleanup coverage. Leave game behavior unchanged.
2. Agree the smallest reusable physics-resource API and ownership model,
   preserving the existing per-layer worlds and immediate removal behavior.
   Reuse Font and other existing resource APIs before introducing new ones.
3. Move Entity's constructor, ordinary state, and behavior into Nomad in
   reviewable groups, using resource APIs and generated bindings. Retire the
   old engine/wrapper pair when the migration is complete.
4. Move Scene's ordinary state and behavior into Nomad with the same model,
   retaining only genuine native resource/platform operations. Retire its old
   engine/wrapper pair when complete.

Validate each increment with the focused existing CTests, the workspace build,
and directly related documentation checks. Validate consuming games when an
increment changes their behavior. Stop for review after each implementation
step; this direction does not authorize an autonomous full game rewrite.

First increment completed: the custom allocation APIs, callback storage,
allocation-state tracking, allocator-only teardown, and payload fixture are
removed. Script construction again creates ordinary ScriptObjects. Existing
native/foreign constructors, collection defaults, and game behavior are unchanged.
A focused regression verifies that a Nomad constructor creates an existing
native Counter through its lexical factory, aliases share its state, and
releasing the Nomad owner releases the native resource.

ALL_BUILD, bindings, value-cleanup, module-runtime integration, and freshly staged
strict documentation validation passed. The language CTest retains only the known
stale event/delegate diagnostic assertion. Entity/Scene lifecycles have not been
migrated, and no manual gameplay validation was performed.

Stop for review. Next agree the reusable physics-resource ownership and removal
API before moving Entity/Scene state.

#### Physics-resource review and world extraction

Status: PhysicsWorld-only extraction completed. PhysicsBody, collision-result APIs,
and ordinary Entity/Scene parent ownership remain separate reviewed steps.

Current behavior to preserve:

- Scene creates five independent, zero-gravity worlds, one per layer.
- Each update synchronizes entity transforms/velocities, steps its world with
  `1 / fps` and four substeps, dispatches collisions, then reads positions back.
- Coordinates and velocities pass directly to Box2D; do not introduce a new
  pixel/metre conversion or change rectangle/circle origins in this extraction.
- Entity removal destroys its body and removes collision registrations before
  releasing the entity. Scene removal removes entities before destroying worlds.
- Collision dispatch currently uses Entity pointers in Box2D user data. Leave
  that mechanism unchanged during the world-only extraction; review its generic
  replacement before introducing PhysicsBody or moving collision logic to Nomad.

Approved first native resource:

```nomad
class PhysicsWorld
    foreign init gravityX:float gravityY:float
    foreign prop valid:bool
    foreign fun step timeStep:float
    foreign fun destroy
end
```

The constructor creates an owned native world with the supplied gravity.
`step` takes seconds explicitly, uses the current four substeps, and does not
read Game, Scene, or global context. `valid` reports native-handle validity.
`destroy` immediately releases the world and is safe to repeat; the C++
destructor performs the same cleanup if needed. Other operations on a destroyed
world fail explicitly, rather than returning success-shaped defaults.
Gravity must be finite and timesteps finite and nonnegative; a zero step remains
valid. Validate those inputs at this native API boundary.

Use the existing foreign-constructor/method/property binding path and the
standard PhysicsWorldRef alias. The C++ resource can expose a borrowed Box2D
world handle to the existing native physics code, but not to Nomad.
No custom ScriptObject storage, callback registry, mutable activity flag, or
new module lifecycle phase is needed.

First implementation scope: expose this resource and replace Scene's raw world
ownership with it, preserving layer count, stepping order, collision behavior,
and explicit destruction during scene removal. Do not migrate body storage,
shape configuration, Entity/Scene fields, or collision dispatch in the same step.
Cover script construction, stepping, explicit/repeated destruction, final-release
cleanup, and existing Scene/Entity behavior with focused tests.

Additional approved boundary fix: translate module initialization/execution
exceptions to a host-owned ModuleException while the library is loaded, preserving
the diagnostic. The destroyed-world integration check exposed a DLL-owned
GameException escaping past module unloading. This does not add VM unwinding,
execution-state recovery, or new allocation machinery.

PhysicsWorld now owns the native handle and exposes the approved source API
through generated foreign bindings. Scene layers use the same resource for
allocation, stepping, explicit destruction, tile bodies, and debug drawing.
Box2D body/shape storage and Entity-specific collision dispatch remain unchanged.

Focused regressions verify gravity/stepping against the existing four-substep
Box2D path, invalid input, explicit/repeated destruction, surviving aliases,
native-body invalidation, and final-reference cleanup. The process integration
test constructs a world during script initialization, shares it through aliases,
and verifies the destroyed-world error exits normally rather than crashing.
The host tests verify the translated exception type and preserved diagnostics.
Geometry-only fixtures now explicitly load geometry declarations rather than
unbound native resource declarations. Captureless foreign callbacks compile
without treating their function-pointer conversion as an emptiness test.

ALL_BUILD, bindings, tooling, compiler exports, LSP process, module-runtime
integration, packaged graphical smoke, refreshed strict documentation, and
retained-binding freshness checks passed. The new physics regressions and
existing game tests pass; the remaining-unit CTest has only the two known
LogModuleTest diagnostic assertions. The language suite was not rerun for this
world-only increment. The editor grammar was regenerated. No manual gameplay
or editor validation was performed.

Proposed later body ownership: PhysicsBody retains its PhysicsWorld wrapper;
PhysicsWorld does not retain body wrappers or Entity/Scene objects. This avoids
a strong cycle and dangling parent pointers. Explicit world destruction must
invalidate the native bodies immediately, even when body references survive;
retained wrappers are inert resources, not live physics. Agree this contract
and the body/shape/collision-result API before implementing PhysicsBody.

After the world extraction is reviewed, define/extract PhysicsBody and remove
Entity-specific user data from the reusable physics layer. Then begin moving
Entity's real constructor and ordinary state into Nomad. Ordinary Entity/Scene
parent-reference ownership remains a separate decision before that migration.
Stop for review before defining or implementing that next resource API.

#### PhysicsBody design review

Status: enum prerequisite and native body/shape extraction completed. A generic
collision-result API and ordinary Nomad Entity/Scene state remain later steps.

Approved resource contracts:

- PhysicsBody retains its PhysicsWorld with PhysicsWorldRef. The world does not
  retain body wrappers, so there is no reference cycle or borrowed parent pointer.
- A body owns all attached native shapes. Allow multiple circle/rectangle shapes
  and independent solid/sensor filters; do not hard-code Entity's current
  one-solid/one-sensor layout or add another reference-counted shape wrapper yet.
- `valid` checks both the owning world and body. Explicit body destruction
  immediately removes its shapes and releases its retained world reference.
  Explicit world destruction invalidates surviving body references immediately.
  Repeated destruction is safe; other operations on invalid resources fail.
- Native fields are limited to the world reference and Box2D handle. Keep
  application position/destination, shape configuration, dirty flags, callbacks,
  entity IDs, and scene/layer membership out of this resource.

Approved public surface, using the existing body enum and geometry values:

```nomad
class PhysicsBody
    foreign init world:PhysicsWorld type:body
    foreign prop valid:bool
    foreign prop x:float
    foreign prop y:float
    foreign prop angle:float
    foreign fun setTransform x:float y:float angle:float
    foreign fun setVelocity x:float y:float
    foreign fun addCircle center:Point radius:float category:int mask:int sensor:bool
    foreign fun addRectangle rectangle:Rectangle category:int mask:int sensor:bool
    foreign fun destroy
end
```

Coordinates are world units for transforms and body-local units for shapes;
angles are radians. Rectangle coordinates identify its local top-left corner;
circle coordinates identify its local center. Thus Entity can preserve its
current rectangle origin and circle origin by passing zero offsets. Keep the
existing Box2D defaults and filter bit patterns. Native input checks should
enforce Box2D requirements, not new language or general geometry restrictions.

For the first body extraction, Entity owns a PhysicsBodyRef instead of raw
body/shape handles and keeps its current application state. Scene continues
dispatching its existing collision events and retaining its existing sensor-pair
records. Resolve native body handles through Scene's existing entity collection
instead of storing Entity pointers in Box2D user data. The resource itself has
no Entity/Scene dependencies, callbacks, reverse-lookup registry, or parallel
application-state store. Tile bodies and a public collision-result API remain
separate later increments.

Before this prerequisite, Game::initEnums created `body` in C++ and legacy
entity-body functions consumed its descriptor immediately. Source-only binding
generation could not discover that declaration, and its `static` value was
rejected as a reserved C++ identifier.

Approved prerequisite: move the existing enum declaration into module Nomad
sources without changing `body.static`, `body.dynamic`, or `body.kinematic`.
Move the directly dependent legacy binding registrations to the existing module
parse/binding phase; standalone hosts must load the module declarations before
using those APIs. Add generic enum-member keyword escaping in generated C++
(`static` becomes `static_`), including emitted-name collision checks, without
changing Nomad names or existing non-keyword C++ names. Do not introduce a second
body enum, magic integer API, source modifier, or physics-specific compiler rule.
The user approved these declaration-availability and generator changes as a
separate implementation increment.

The prerequisite is complete: `modules/nomad-game/scripts/body.nomad` declares
the existing names and values. The shared legacy body-function fragment is bound
through the existing module parse phase. Standalone hosts explicitly load the
game-owned declaration and call Game::registerBodyFunctions before compiling
callers. Missing/incompatible declarations fail without creating a fallback enum.

Generated C++ escapes keyword enum members with a trailing underscore and checks
collisions using the emitted names. Script enum names and contract metadata remain
unchanged. Retained game bindings compile with `body::static_`; non-keyword
generated output, including the retained log module, remains unchanged.

Regressions verify unchanged enum mappings and native signatures, actual receiver
and multi-selection body configuration/removal, missing/incompatible declarations,
generic keyword escaping, and collision rejection in either declaration order
without writing output. Module-runtime integration checks the declared enum in
analysis and execution.

ALL_BUILD, bindings, tooling, compiler exports, LSP process, module-runtime
integration, packaged graphical smoke, refreshed strict documentation, and
retained-binding freshness checks passed. The remaining-unit CTest has only the
two known LogModuleTest diagnostic assertions. The editor grammar was regenerated;
the language suite and manual gameplay/editor validation were not run for this
declaration/binding increment.

PhysicsBody extraction completed: the resource retains its world, owns attached
native shapes, and exposes the approved source constructor, validity/pose
properties, transform/velocity setters, shape operations, and destruction through
generated foreign bindings. It has no Entity/Scene dependency or application
state. Body destruction releases its retained world; world destruction
immediately invalidates surviving body references.

Entity now owns a PhysicsBodyRef instead of raw body/shape handles and duplicate
presence flags. Its existing configuration and update state remain in place.
Scene resolves body handles through its existing entity collection; Box2D user
data no longer stores Entity pointers, and no reverse registry was introduced.
The existing sensor-pair records and dispatch remain in the game layer.
Layer transfer re-invalidates the body after moving the entity collection, so
the next physics pass rebuilds it in the destination world without changing
the scene's update-phase ordering. Tile bodies remain unchanged.

Native regressions verify actual motion, local circle/rectangle origins,
multiple shape filters, parent retention without cycles, explicit/repeated and
final-reference cleanup, world-before-body destruction, and failed input without
losing existing resources. Game regressions verify sensor begin/end receiver and
visitor contexts without native user data, retained-reference invalidation on
removal, and layer migration. Script integration verifies initialization-time
construction, typed geometry/enum arguments, shared aliases, motion, retained
parents, and explicit errors after world destruction.

ALL_BUILD, bindings, tooling, compiler exports, LSP process, module-runtime
integration, packaged graphical smoke, refreshed strict documentation, and
retained-binding freshness checks passed. All new body/game regressions pass;
the remaining-unit CTest has only the two known LogModuleTest diagnostic
assertions. The editor grammar was regenerated. The language suite and manual
gameplay/editor validation were not run for this native-resource increment.

Stop for review. Next agree a generic collision-result API, including event
identity/lifetime after destruction, before moving Entity's real constructor
and ordinary state into Nomad. Ordinary Entity/Scene parent ownership still
requires review; this increment does not authorize that migration automatically.

#### Collision-result API review

Status: approved snapshot API implemented and validated. Entity/Scene ownership
and ordinary-state migration are not part of this increment.

The native boundary should expose copied notifications, not application objects.
Box2D sensor/contact end events may refer to already-destroyed shapes, so resolving
every notification to a live PhysicsBody is not a valid general contract.
Keeping bodies alive in a world-owned event cache would also introduce the
world/body reference cycle the resource design deliberately avoids.

Approved source-defined values and ordinary callback:

```nomad
enum PhysicsCollisionKind
    SensorBegin
    SensorEnd
    ContactBegin
    ContactEnd
end

struct PhysicsCollision
    kind = PhysicsCollisionKind.SensorBegin
    firstShape = 0
    secondShape = 0

    init kind:PhysicsCollisionKind firstShape:int secondShape:int
        this.kind = kind
        this.firstShape = firstShape
        this.secondShape = secondShape
    end
end

delegate PhysicsCollisionHandler collision:PhysicsCollision
```

Add an ordinary foreign `PhysicsWorld.forEachCollision handler:PhysicsCollisionHandler`.
`step` remains simulation-only; applications explicitly enumerate notifications
after stepping. Copy all sensor/contact begin/end records into local value
storage before invoking any callback. Preserve the existing group order:
sensor begin, sensor end, contact begin, contact end, and Box2D order within each
group. For sensor events, firstShape is the sensor and secondShape the visitor.
Contact pairs retain Box2D's A/B order. Do not coalesce multiple shape pairs into
one body/entity event or add hit/manifold payloads in this increment.

The copied values remain readable if a callback destroys bodies/worlds or steps
again. A retained PhysicsCollision is ordinary Nomad struct data, not a borrowed
Box2D buffer or native resource. The world stores no callbacks, body references,
event objects, or application lookup table. Repeated enumeration reads the
currently available notifications again; it is not a consuming queue.
Handler errors propagate and stop that enumeration through the existing delegate
call path. Calling enumeration on an already-destroyed world fails explicitly.
World destruction does not synthesize a final notification batch.

Shape identity is the intentional API trade-off:

- Return an opaque integer shape token from existing addCircle/addRectangle
  methods, reusing their existing native shape IDs. Existing callers may ignore
  the result. Do not add a PhysicsShape wrapper, ID allocator, or runtime registry.
- PhysicsCollision carries those same tokens. They are scoped to the originating
  world and are not persistent IDs or promises of validity. Do not decode their
  numeric representation or compare identities from different world lifetimes.
- Tokens in saved notifications remain values after native destruction; they
  never keep a body/world alive or permit reading destroyed shape metadata.
- Callers retain the association between shapes and their application state.
  Active-pair bookkeeping and entity-removal policy stay in the application
  layer, where they can ultimately be ordinary Nomad code. Native end-event
  conversion must not query an invalid shape for its body, category, or mask.

Expose explicit `PhysicsBody.setContactEvents shape:int enabled:bool` so standalone
users can opt a shape into solid-contact notifications before stepping. Validate
the body's lifetime, shape validity, and ownership at this native boundary.
Keep existing contact-event defaults disabled and sensor-event behavior unchanged;
do not enable new game callbacks as an incidental effect of extraction.

The delegate surface reuses existing generated struct/delegate bindings and
avoids expanding generic collection binding support or adding a custom event
container. Applications that want a list can collect the callback's values with
their ordinary Nomad collections; the game module need not acquire a collections
dependency merely to expose notifications.

Approved next implementation scope: expose this source API and its
generic native snapshot path, then use the same copied notifications in Scene.
Keep the current game-level entity association, sensor-pair records, callback
contexts, and removal suppression. No Entity/Scene state migration is included.
Cover multiple shapes, sensor and opt-in contact begin/end events, destroyed
shape identities, callback-time mutation, saved values, repeated enumeration,
error propagation, ownership cleanup, and existing scene collision behavior.

Next, review ordinary Entity/Scene parent-reference ownership, then select the
first real constructor/state migration into Nomad. Neither returning live body
references in events nor a new lifecycle/lookup subsystem is approved implicitly
by the shape-snapshot approval. Stop for review after each implementation step.

Collision snapshots completed: the source-defined enum, struct, and delegate
use existing generated bindings. PhysicsWorld copies all sensor/contact
begin/end records before enumeration; Scene consumes the same native value
snapshots while retaining its current entity association, sensor-pair records,
callback contexts, and removal suppression. Shape-creation methods return opaque
tokens, and setContactEvents validates native lifetime and body ownership without
changing notification defaults.

The enumeration binding uses the existing VM-aware native method API so the
generated handler invokes on the actual caller's VM, not Game's application VM.
No interpreter is retained by the callback wrapper. There is no world-owned
event/callback/body cache, native reverse registry, custom container, compiler
hook, or new VM instruction.

The generated wrapper argument writer now omits callable metadata lookups when
all arguments already carry their own types. The collision delegate/struct
signatures exposed an unused-variable build error in that shared path. Game and
affected retained fixture outputs were regenerated; log outputs remain unchanged.

Regressions verify group and pair ordering, multiple shapes, opt-in contacts,
sensor/contact end identities after destruction, repeat enumeration, forged/
foreign/stale shape rejection, saved struct copies, callback-time stepping and
resource destruction, and handler errors stopping enumeration. Separate caller
VMs and live-object counts verify invocation context and reference cleanup.
The application-process integration test also enumerates an actual sensor pair.

ALL_BUILD, bindings, tooling, value-cleanup, compiler exports, LSP process,
module-runtime integration, packaged graphical smoke, refreshed strict
documentation, and retained-output freshness checks passed. All new collision
and existing game regressions pass; the remaining-unit CTest has only the two
known LogModuleTest diagnostic assertions. The editor grammar was regenerated.
The language suite and manual gameplay/editor validation were not run for this
native-resource and binding increment.

Stop for review. Next agree ordinary Nomad Entity/Scene parent-reference
ownership and removal behavior, then select the first constructor/state migration.

#### Ordinary game-object ownership review

Status: the delegate API increment below is implemented. MyDelegate.empty,
MyDelegate.isEmpty callback, and MyDelegate.invoke <params> callback are ordinary
delegate-namespace members; source instance invocation is removed without an
alias. Downward lifecycle ownership, ordinary detached data, warning/no-op parent
actions, and a Game-owned inactive placeholder scene that does not own detached
entities remain the selected game-object design, not an implemented migration.
No null literal, weak-reference feature, or callback struct conversion was added.

Current contracts that must not be conflated:

- Game owns Scenes and Scene owns Entities through native owning collections.
  Their parent pointers and execution/selection contexts are borrowed.
- Nomad class fields, collection elements, and closure captures retain ordinary
  strong references. A stored Entity.scene together with Scene.entities would
  therefore create a cycle; a stored callback capturing its receiver can create
  another cycle independently of the parent relationship.
- Removal requests remain queued. When processed, native removal unregisters
  callbacks/input/collision membership, destroys bodies, and detaches the wrapper.
  Scene removal removes children before destroying its physics worlds.
- Wrapper detachment currently releases its entire script-field store, including
  user-added fields and self references. Retained wrapper aliases reject further
  field access. An ordinary ScriptObject does not have that detach behavior:
  fields remain owned until reassigned or the object's reference count reaches zero.

Earlier parent proposals used ID-based lookup or retained the original parent
indefinitely after removal. The selected model instead uses an ordinary strong
parent reference while attached and replaces it with Game's inactive placeholder
when removed. Engine lifecycle ownership remains downward; explicit teardown
breaks the active scene/entity cycle. Do not introduce a second registry, new
reference kind, weak-pointer control block, or game-specific VM ownership rule.
Native resources keep their already-approved ownership contracts.

Approved removal contract for ordinary objects: separate membership from data
lifetime. When removal is processed, mark the object inactive, remove engine-owned
registrations and membership, and destroy its native resources immediately.
Known engine-owned callback registrations must release their captures; retain a
currently executing callback only until that invocation finishes. Retain the
entity through teardown, replace its parent with the placeholder, then release
the old scene's owning membership. Scene removal deactivates/detaches its children
and then destroys its worlds. Removal and shutdown must perform that teardown
before dropping scene roots, rather than rely on reference-counted destructors
to start it. Queue cancellation and shutdown release retained initializer/
post-create captures through existing paths. Neither external object aliases
nor saved collision values keep a removed body/world active.

Ordinary retained data remains inspectable and keeps its normal assignment
semantics after removal. Parent-dependent operations warn and do nothing.
This intentionally replaces the old wrapper's total field-storage invalidation.
Do not hide game-specific tombstones in the VM or add a second state-holder
object solely to recreate wrapper detachment. Existing direct PhysicsBody/
PhysicsWorld validity and destruction contracts are unchanged.

Approved clearing semantics: release the reference held by the assigned field or
variable, not explicitly destroy the referenced object. Other aliases remain
valid. Releasing the last reference can still invoke ordinary destructor cleanup;
clearing does not call the resource's explicit destroy operation on every alias.
Logical removal and its explicit native-resource destruction remain separate.

Approved delegate clearing API: expose MyDelegate.empty as a typed empty value.
Preallocate one singleton for each delegate type within its Runtime, rather than
allocate on access or assignment. Reassigning a field or variable to that value
releases only its previous reference; do not mutate a shared callback to clear it.
No callback struct conversion or general null literal is selected.

Expose MyDelegate.isEmpty callback as an ordinary type-level predicate. It tests
semantic emptiness, including existing default-unbound values and empty values
from structurally compatible delegate types. Do not implement it only as pointer
equality with the receiving delegate type's own singleton. A noncapturing or
empty-bodied real callback is still a bound callback.

Expose MyDelegate.invoke <params> callback as an ordinary type-level callable,
with the delegate value as its first explicit argument. Preserve the declared
parameter and return types, capture sharing, typed result cleanup, and actual
caller VM. Migrate Nomad callers, tests, and documentation, then remove the source
instance invoke member; the user explicitly selected replacement, not both
spellings. Preserve the existing generated C++ delegate wrapper contract with an
explicit caller Interpreter.

Use ordinary shared declaration/member resolution for all three members; do not
add name-based compiler hooks or specialized VM instructions. Preserve the
existing error on unbound invocation, rather than silently produce default
results. A universal callback.null and an instance clear method are not selected.

This callback API does not introduce clearing for other class-reference fields.
Existing native teardown can still release storage and registrations. Resolve
remaining ownership needs before moving those fields wholly into Nomad; do not
add a general empty-reference feature speculatively. This review does not promise
collection of arbitrary user-created reference cycles.

Selected placeholder-scene contract:

- Game owns one inactive placeholder scene. Removed entities retain it as their
  parent, but the engine does not add them to its owning entity collections or
  registrations. Merely changing the parent does not enroll an entity there.
- Keep the placeholder outside active-scene registration, updates, drawing,
  input, and physics processing, with no live worlds or callbacks. Current native
  Scene construction creates five worlds, so merely excluding a live scene from
  updates is insufficient.
- Parent-dependent game actions through the inactive placeholder warn and do
  nothing. Ordinary scene data remains shared: user-added fields on the
  placeholder are visible to all detached entities referring to it. Existing
  aliases to a previous real scene are not redirected.
- Deliberately stored user references can still form cycles. Do not add language
  restrictions, silently weaken captures, or clear arbitrary retained user data
  to prevent them. Automatic null propagation is not approved.

#### Type-level delegate API increment: complete

Each named delegate now publishes a closed namespace with empty, isEmpty, and
invoke through the existing hub/member machinery. Empty values are preallocated,
capture-free closures retained by runtime constants, one per named delegate type.
Existing default-unbound fields remain supported; isEmpty recognizes both forms,
including empty values passed through compatible delegate signatures.

Callbacks have no source instance members. Type-level invocation takes the
callback as its first explicit argument and reuses the existing closure call
frame, typed cleanup, and caller VM. Empty invocation raises an explicit error
for void, scalar, reference, struct, and empty-struct results. Clearing a callback
preserves aliases and releases captures when the last bound reference is gone.
No compiler name hook, new opcode, callback ABI conversion, or allocation registry
was added.

Generated C++ delegates bind the namespace contract while preserving their
invoke(interpreter, arguments...) interface and explicit caller Interpreter.
Retained game and foreign-fixture bindings were regenerated; wrapper-fixture and
log outputs remain current. The physics collision consumer's type lookup was
updated for the delegate namespace adapter; Entity/Scene behavior is unchanged.

Validation: ALL_BUILD, bindings, tooling, value-cleanup, compiler exports, LSP
process, module-runtime integration, and packaged graphical smoke passed. All new
and migrated callback/closure tests passed. The full language CTest has only the
known CallableCatalogTest.cpp:319 event/delegate diagnostic-text assertion; the
remaining-unit CTest has only the two known LogModuleTest.cpp:271 assertions.
Retained-output freshness, regenerated editor grammar, and refreshed strict
MkDocs validation passed. No manual gameplay/editor validation was performed.

Stop for review. Next select the first ordinary Entity/Scene constructor/state
migration using the agreed non-owning placeholder scene. Preserve real Nomad
initialization, setter effects, queued init/post-create ordering, stable
context/selection behavior, and host Runtime/Compiler/VM ownership. Prefer
ordinary Nomad APIs and lifecycle code; do not add a cycle collector, hidden
lifecycle system, or game-specific VM behavior.

#### Entity movement-point storage increment: complete

Entity's previous position, velocity, and destination now use the existing
generated Nomad Point wrapper, following its existing Rectangle storage model.
The native PointF member copies are removed. Creation invokes the real Point
constructor for previous position with the constructed rectangle's coordinates,
and the real default Point constructor for velocity and destination. Updates
mutate those existing values rather than recreate them or discard extra fields.

Native previous-position, velocity, and destination getters now return PointF
snapshots, matching the existing position/size accessors; no mirrored native
cache is retained. The embedding guide documents the host accessor contract.
Movement mathematics, arrival timing/context, setter side effects, physics dirty
flags, and the existing scalar/PointF setLocation distinction are unchanged.
No new Nomad API, generated binding, native resource, or VM rule was introduced.

Focused coverage verifies six Point constructor calls for two entities, actual
Nomad defaults, independent instances, reordered layouts with extra owned
payloads, mutations without reconstruction, and cleanup when construction
throws. A movement regression verifies five update steps and exactly one arrival
callback on the correct entity. Existing physics/destination regressions pass.

ALL_BUILD, module-runtime integration, and packaged graphical smoke passed.
All game cases in the remaining-unit CTest passed; that group retains only the
two known LogModuleTest.cpp:271 assertions. The language and binding groups were
not rerun for this geometry-storage-only slice. Freshly staged strict
documentation and whitespace checks passed. No manual gameplay validation was
performed.

Stop for review. Entity/Scene wrappers, parent relationships, queued removal, and
the placeholder-scene implementation are not changed by this increment. Next
move the game.Entity declaration, its ordinary constructor, and the first scalar
state group into module sources through the existing declaration/binding phases.
Do not introduce a temporary EntityState class or a native backing-state bag;
review the exact constructor cutover before changing ownership or removal.

#### Inline struct bindings and context-free class handles: complete

The user paused further Entity migration to address the size and lifetime cost
of generated bindings. The selected representation is an inline
std::array<RuntimeValue, N> for each struct, not an allocated generic wrapper or a
boxed NomadObject. Reference-free generated structs are standard-layout and
trivially copyable. Structs containing owned references have generated
copy/move/assignment/destruction that retains and releases those slots, including
references in nested structs and private fields. These operations need no
interpreter, VM, runtime metadata pointer, or binding-cache pointer in the value.

Generated contracts now describe the complete physical field layout, including
private and nested fields, in declaration order. Binding rejects changed
types, offsets, widths, ordering, or field counts instead of adapting an inline
value to a different shape. Regenerate bindings after schema changes. This
intentionally replaces the earlier dynamic geometry-wrapper tolerance for extra
or reordered runtime fields. Existing layout-independent handwritten adapters
and dynamic borrowed-storage APIs remain available for their own contracts.

The user additionally required that class wrappers not retain a VM or
interpreter. Modern generated class handles therefore retain only their existing
NomadObject reference, without an adapter pointer or separately allocated
receiver. Ordinary class allocation remains ScriptObject; foreign/native
resources keep their existing native allocation. Class handles can be copied to
retain the same object. Legacy configuration-class handles and hub/delegate
facades keep their existing cache-lifetime contracts; no game allocation bridge
or new resource layer was introduced.

Generated constructors, methods, and computed properties take explicit
ScriptBindings and VM/Interpreter parameters. VM overloads create only a
short-lived Interpreter facade and forward to the same implementation.
Returning an object or struct does not retain that facade. Computed struct
getters are non-const C++ operations, as separately approved, so Nomad getters
that mutate their receiver keep their effects without mutable storage or a
copied receiver. Stored scalar/string/enum struct fields need no execution
context; other field access supplies bindings for type validation.

getReference exposes contiguous owned slots; getStorage borrows read-only slots.
Importing typed values/spans copies rather than borrows them. toValue(bindings)
provides typed marshalling without conflicting with source fields named value.
Scalar/string-only values can cross matching runtimes or outlive a runtime;
ScriptObject and closure fields retain their existing runtime-lifetime and
identity requirements. Inline storage does not promise allocation-free Nomad
invocation: existing call-frame and argument/result handling are reused.

Footprint/type-trait checks verify Point is 16 bytes, Rectangle is 32 bytes, and
modern class handles are one pointer on the current x64 build. Focused
regressions cover independent inline copies, owned string/object/delegate
copy/move/destruction, nested/private layouts, rejection of stale layouts,
both invocation overloads, mutating computed getters, cross-runtime reference
rejection, and results used after the original interpreter/cache/VM is gone.
Entity geometry now uses these lightweight values; game construction, physics,
callback ordering, parent relationships, and removal behavior are unchanged.

ALL_BUILD, bindings, tooling, module-runtime integration, packaged graphical
smoke, and value-cleanup validation passed. All game cases in the remaining-unit
CTest passed; its only failures remain the two known LogModuleTest.cpp:271
assertions. The language group was not rerun for this binding-only increment.
Retained binding freshness and freshly staged strict documentation checks
passed; regenerated Nomad grammar is unchanged. Whitespace checks passed.
No manual gameplay/editor validation was performed.

Stop for review. Next resume the first ordinary game.Entity declaration,
constructor, and scalar-state migration, using the lighter bindings and the
already-agreed non-owning placeholder-scene design. Do not combine that cutover
with unrelated legacy-wrapper, delegate, or hub API rewrites.

#### Runtime-owned binding cache and VM-only generated calls: complete

The user approved moving the binding cache to Runtime, removing public generated
Interpreter overloads, and acquiring bindings automatically from the caller VM.
Use VM parameters consistently for generated value operations even when only
runtime metadata is required. Declaration binding/validation still takes
Runtime so compilation and analysis need no VM.

Previously Game owned a unique ScriptBindings cache, the logging module owned
another shared cache captured by its native callbacks, and standalone hosts/tests
constructed their own caches. Runtime now owns the canonical cache and exposes
getScriptBindings. Game no longer owns, resets, or exposes a separate cache;
logging callbacks no longer retain a shared cache. All VMs for the same Runtime
reuse its adapters, while different Runtimes retain independent metadata.

Generated constructors, imports, stored class/non-scalar struct fields,
toValue, methods, computed properties, and delegate invocation take only the VM
and ordinary arguments. The VM selects its Runtime's cache automatically.
Generated bind/foreign-implementation helpers take Runtime directly. Stored
scalar/string/enum struct fields and already-bound scalar configuration/hub
fields remain context-free. Removed the public generated Interpreter overloads
without aliases; internal typed Interpreter call machinery is reused.

Ordinary class handles still retain only their object reference. Inline structs
retain only their slots. Hub/delegate facades borrow Runtime-owned metadata and
no longer retain a VM, interpreter, or separate ScriptBindings pointer.
Cross-runtime reference checks run before instance method/property execution;
the regression verifies that a failed mutating getter leaves the original
receiver unchanged. Shared-cache tests cover multiple VMs and VM destruction,
and declaration binding remains usable before any VM exists.

Retained game/log/fixture outputs and consumers are migrated. Entity/Scene
allocation, constructor/state ownership, removal, and placeholder-scene behavior
are unchanged.

ALL_BUILD, bindings, tooling, value-cleanup, compiler exports, LSP process, and
packaged graphical smoke passed. The full language group has only the known
CallableCatalogTest.cpp:319 diagnostic-text assertion; remaining units have
only the two known LogModuleTest.cpp:271 assertions. Module-runtime integration
initially timed out during packaging/extraction; its isolated rerun passed
without changing code, fixtures, or timeouts. Retained binding freshness,
unchanged regenerated grammar, refreshed strict documentation, and whitespace
checks passed. No manual gameplay/editor validation was performed.

Stop for review; the next game migration step remains the ordinary Entity
declaration/constructor/scalar-state cutover.

#### Generated DLL registration and scoped module-test sessions: complete

The user approved one active module-runtime session per process and a small
RAII module-test harness, rather than preserve overlapping application/analysis
hosts merely for in-process tests. All selected modules still receive the same
Runtime, which owns the canonical binding cache; independent bare language
Runtimes and multiple VMs remain supported.

The generator now emits a separate ModuleBindings.cpp and an explicit
NOMAD_BINDING_MODULE_SOURCES inventory entry. Compile that source only into the
owning module DLL; its optional getModuleBindings export supplies registration
and noexcept release callbacks. Ordinary host targets can still combine the
binding headers/sources from multiple modules without conflicting DLL exports.
Game and log compile the bridge; modules without generated bindings keep their
existing registration path.

ModuleHost invokes generated registration after successful existing compilation
callbacks, including VM-less analysis, before initialization. Generated module
state borrows a Runtime pointer and publishes it only after contract validation
succeeds. It neither owns the Runtime/cache nor retains a VM. A different Runtime
cannot replace a bound module's state until release. Runtime/callback destruction
still happens with DLLs loaded; registered generated state is then cleared
before unloading the DLLs and ending the active session. No new compiler phase,
language syntax, opcode, custom allocation, or interpreter context was added.
The log module's manual post-compile binding-validation callback is removed in
favor of the generated hook; actual foreign implementation callbacks remain.

ModuleTestFixture owns a test directory and one ModuleHost, borrowing rather
than duplicating the Runtime/Compiler/VM that host owns. Starting a new session
fully tears down the old one; reset explicitly ends it. The process guard rejects
overlapping application/analysis hosts before module loading, rolls back failed
startup, and excludes Runtime-free packaging. Tests that formerly overlapped
hosts now use sequential sessions while preserving their observable assertions.
Existing bare-runtime logging fixtures no longer assume the removed manual
completion callback exists. LanguageTestFixture remains unchanged.

Focused regressions cover overlap rejection without damaging the active host,
bare-runtime and packaging coexistence, startup failure/retry, auto-registration
without a VM, stale-layout compilation diagnostics, and fresh-session recovery.
The lifetime test retains the actual module DLL image across host resets to
verify that borrowed static state is cleared even without DLL unloading.

ALL_BUILD, bindings, tooling, module-runtime integration, packaged graphical
smoke, compiler exports, LSP process, and value-cleanup validation passed.
The full language group retains only the known CallableCatalogTest.cpp:319
diagnostic-text assertion; remaining units retain only the two known
LogModuleTest.cpp:271 assertions. Generated-output freshness, unchanged
regenerated grammar, refreshed strict documentation, and whitespace checks
passed. No manual gameplay/editor validation was performed.

Stop for review. The next game migration step remains the
ordinary Entity declaration, constructor, and scalar-state cutover; Entity/Scene
allocation, queued creation/removal, and the placeholder-scene design are
unchanged in this increment.

#### Source Entity declaration and presentation-state increment: complete

The game module now declares game.Entity in entity.nomad instead of creating the
type in C++. The source class has an ordinary private constructor, keeping
construction factory-only while the existing native geometry bridge remains.
Its opacity, visible, and z fields own their defaults and presentation state;
the parallel native scalar members are removed. Native accessors, rendering,
typed Nomad receivers, aliases, and legacy this/other contexts read/write that
same field storage.

EntityObject now constructs its existing ordinary ScriptObject storage through
the real Nomad constructor instead of manually applying only type defaults.
This executes source class defaults before queued initializer/post-create
callbacks. Host object-script extension fields keep their existing type-default
initialization and explicit file-body invocation. No second EntityState class,
native backing-state bag, allocator, VM hook, or mirrored field store was added.
The existing forwarding wrapper remains until the rest of Entity is migrated.

Existing height/width/x/y declarations move into the same source class as foreign
properties. The module binds their implementations after compilation using the
generated foreign helpers, preserving destination and physics invalidation
effects. Standalone Game hosts explicitly compile the owner-qualified Entity
source and call bindEntityProperties before initialization/construction; a small
test source-loader accompanies the existing geometry loader. Game creation still
does not compile scripts or run entry code.

New regressions verify shared state across typed aliases, native accessors and
legacy other broadcasting, including receiver independence from the current
entity. A modified-source test verifies actual class defaults and constructor
execution on the caller VM, per-instance values, owned extra fields, and cleanup
when construction throws. A real application-process check creates a queued
scene/entity, observes the defaults in its initializer, changes them and exits
successfully. Existing geometry, physics, alias/removal and callback-order
regressions retain their behavior.

Pause/velocity dirty flags, name/identity, geometry/vector storage, native
resources, callback registrations, parent references, and removal are not moved
in this increment. The approved inactive non-owning placeholder scene remains
future work.

Native geometry bindings validate that their receiver is a scene-created
EntityObject rather than casting ordinary constructor storage to that native
type. A focused regression covers class-internal construction followed by
geometry getter/setter calls: plain source fields remain usable, while those
native operations fail explicitly. This check stays at the native binding
boundary; no new compiler restriction or VM check is added.

ALL_BUILD, bindings, tooling, source-constructor/shared-state/native-boundary
game regressions, module-runtime integration with real queued Entity creation,
packaged graphical smoke, compiler exports, LSP process, and value-cleanup
validation passed. The remaining-unit group retains only the two known
LogModuleTest.cpp:271 assertions. Retained binding freshness, grammar
regeneration, refreshed strict documentation, and whitespace checks passed.
The language group and manual gameplay/editor validation were not run for this
source-state/native-bridge slice.

Stop for review.

Next move Entity's geometry/vector fields and their constructor inputs into its
source-owned storage, preserving coordinate setters, movement destinations, and
native physics synchronization. Review that precise state/side-effect boundary
before changing constructor arguments or removal; do not combine it with the
parent/Scene lifecycle cutover.

#### Stateless game-type binding extraction: complete

GameBindings.hpp/.cpp now own the stateless native implementations for Entity
geometry and PhysicsWorld/PhysicsBody. bindGameTypes(Runtime&) is the shared
module-level entry point; module bootstrap invokes it after successful
compilation. The narrower free bindEntityProperties(Runtime&) preserves minimal
standalone hosts that load only the Entity/geometry declarations.

Game::bindEntityProperties is removed without a compatibility shim. The old
functions/EntityProperties.cpp implementation and the physics-binding functions
in GameModule.cpp are moved, not copied. Binding code takes Runtime directly and
does not require or capture a Game instance, create another runtime/cache, or
retain an execution VM. The collision enumeration binding still supplies its
actual caller VM to typed delegate invocation.

Standalone source-loader fixtures now take Runtime rather than Game. A new
focused regression compiles the full source game-type declarations, binds their
native implementations without a Game or binding-time VM, validates normal
script initialization, and constructs/steps physics resources. Existing
minimal-host geometry/native-boundary tests and module-host callback/context
regressions retain their behavior.

Legacy context-dependent registration that genuinely uses Game services remains
unchanged for its later migration. This extraction changes no Entity/Scene
state, allocation, parent/removal semantics, native resource ownership, module
phases, script API, or generated binding contracts.

ALL_BUILD, bindings, tooling, all game/standalone regressions, module-runtime
integration, and packaged graphical smoke passed. The remaining-unit group has
only the two known LogModuleTest.cpp:271 assertions. Refreshed strict
documentation and whitespace checks passed. Generated binding contracts and the
Nomad API are unchanged; no regeneration was needed. The language group and
manual gameplay/editor validation were not run for this binding-only extraction.

Stop for review. Next resume Entity's geometry/vector storage
and constructor-input migration into its ordinary source object, preserving
coordinate/destination side effects and physics synchronization before the
separate parent/Scene lifecycle cutover.

#### Source Entity geometry/vector storage increment: complete

The approved boundary uses existing constructor-inferred public rectangle,
previousPosition, velocity, and destination fields. No typed-uninitialized field
syntax or compiler rule is added. Direct backing-field edits are ordinary mutable
state and do not automatically perform coordinate-property or physics-dirty
effects.

The private source constructor accepts x/y and runs exactly one Rectangle and
three Point constructors, preserving their actual defaults and side effects.
Each constructor result is staged in a local before its field assignment,
preserving construction/publication order without retaining a field-assignment
target across a throwing constructor. Regression checks cover failure in the
Rectangle constructor and each of the three Point constructions. No general VM
exception unwinding is added.

Height/width/x/y are ordinary Nomad properties. The x/y setters update the matching
destination coordinate and the same private position-dirty field read by native
physics. Position/velocity dirty flags also live in the source object; trusted
TypeAdapter metadata and checked ScriptObject field spans let native physics use
them without public script flags, mirrored C++ members, or a new generator API.

The native rectangle/vector members are removed. Native accessors and generated
handles use source storage, preserving snapshot semantics, unrestricted sizes,
the distinct scalar/PointF setLocation behavior, destination-preserving physics
readback, velocity invalidation, and arrival callbacks. The obsolete
bindEntityProperties API and Entity foreign-property implementations are removed;
minimal Entity/geometry hosts now need only source compilation and initialization.
GameBindings remains responsible for native physics-resource implementations.

The shared ObjectTypeWrapper stored-field setter now supplies the typed
assignment scratch required by multi-slot values, following the existing
InterpreterObjectReceiver path. This fixes the existing omission exposed by
writing the new struct fields; an owned-string/multi-slot field regression
exercises the shared setter directly. Removed Entity geometry now reports the
ordinary missing-field-storage error instead of the former native geometry
receiver error; detachment and storage-release timing are unchanged.

Regressions cover ordinary geometry on plain class-internal storage, direct
source/native/generated access to all four shared fields, independent snapshots
and instances, source property writes from another VM reaching native physics,
untracked direct backing-field writes, real constructor counts/defaults and
failure cleanup, and geometry dependency diagnostics at source compilation.
The queued-creation application-process check also exercises geometry defaults
and property changes while the initializer is executing.

ALL_BUILD, bindings, tooling, all game/standalone regressions, module-runtime
integration, packaged graphical smoke, compiler exports, and value-cleanup
validation passed. The remaining-unit group retains only the two known
LogModuleTest.cpp:271 assertions. Generated binding freshness, unchanged
regenerated grammar, refreshed strict documentation, and whitespace checks
passed. The full language group and manual gameplay/editor validation were not
run for this slice.

Layer/pause/name/identity, rendering resources, callback registrations, parent
references, EntityObject detachment, removal, and the placeholder-scene design
remain outside this increment. Stop for review. Next review the pause/speed state
and its simple control operations for source ownership, keeping native
physics/resources and callback-lifetime changes separate. Continue retiring the
native Entity/EntityObject bridge only as their remaining responsibilities move;
the parent/Scene lifecycle cutover remains a separately approved step.

#### Source Entity pause/speed controls increment: complete

The bounded follow-up moves paused and speed into ordinary source fields with
their existing false/0.0 defaults. Source pause/unpause methods set paused and
invalidate the same source velocity-dirty flag used by native physics. Native
Entity accessors and controls forward through generated bindings; the parallel
native paused/speed members and native pause/unpause implementations are removed.
Both move-to overloads write the source speed, and movement/physics read source
state. No new resource binding, compiler behavior, opcode, or retained VM is added.

Direct paused assignment deliberately retains setPause and legacy-context
semantics: it does not force a physics velocity refresh. Pause/unpause invalidate
velocity even when paused already has the requested value. Speed remains
unrestricted, changes the next active move-to update, and does not start movement.
No new restrictions or automatic property-setter effects are introduced.

Focused regressions cover source defaults, native/generated/typed and legacy
state sharing, per-instance isolation, invocation through another VM, ordinary
class-internal storage, method-driven physics stop/resume versus direct state
assignment, and source speed edits during active movement. Queued application
creation also checks pause/speed defaults and direct field writes.

ALL_BUILD, bindings, tooling, all game/standalone regressions, and module-runtime
integration passed. The remaining-unit group retains only the two known
LogModuleTest.cpp:271 assertions. Generated binding freshness, unchanged
regenerated grammar, refreshed strict documentation, and whitespace checks passed.
The full language group, packaged graphical smoke, and manual gameplay/editor
validation were not run for this slice.

Layer/name/identity, rendering resources, movement-control and callback migration,
parent references, EntityObject detachment/removal, and the placeholder Scene
remain outside this increment. Stop for review. Next review source ownership of
velocity mutation, stop/move controls, and their shared move-to-active flag;
keep arrival callbacks, frame-dependent scheduling, physics resources, and
parent/Scene lifecycle changes separate.

#### Trusted C++ member bindings and invocation names: complete

Generated class/struct methods and hub functions use invoke immediately followed
by the capitalized source name: setVelocity becomes invokeSetVelocity, with no
inserted underscore. Stored-variable and property accessors retain get/set;
constructors retain create and foreign registration retains bind names. Named
delegate invocation remains invoke. Existing C++ consumers and retained bindings
are migrated rather than keeping old-name aliases.

C++ type wrappers are trusted host interfaces and now include private stored
fields, computed properties, setters, methods, and constructors. Source access
checks remain unchanged. The source name _v generates get_v/set_v; a vel property
and setVel method have separate generated names even with matching argument
types. This requires generator/model changes only, not new call dispatch,
allocations, VM bookkeeping, opcodes, or compiler visibility rules.

Regressions cover private member access, private default
and parameterized construction, overloaded invoke methods, accessor/method
separation, and rejection of the same private operations in Nomad source.
Failure cleanup remains explicitly deferred; direct Entity constructor
assignments are retained without a source workaround. The movement-control
migration remains paused until this increment is reviewed.

The generator bootstrap, ALL_BUILD, bindings, tooling, module-runtime integration,
and packaged graphical smoke passed. The binding suite compiles and executes the
private _v/vel/setVel example, including both setVel overloads, and rejects private
member operations from Nomad source. Generated-output freshness and refreshed
strict documentation passed. The remaining-unit group reports the two known
LogModuleTest.cpp:271 assertions plus four constructor-failure cleanup assertions
from the explicitly deferred engine bug; the checks were not weakened or skipped.
No VM/compiler execution paths, Interpreter dependencies, opcodes, or allocation
contracts were changed. The full language group and manual gameplay/editor
validation were not run for this binding-only increment.

Stop for review. The next scoped step remains source-owned velocity mutation,
stop/move controls, and their shared move-to-active flag, now without a generated
C++ accessor/method naming conflict.

#### Source Entity velocity/movement controls increment: complete

The source Entity owns changed-only setVelocity overloads for scalar coordinates
and Point values, always-dirty setVelocityX/setVelocityY methods, move overloads,
stopMoving, and the private movingToDestination flag. Native APIs forward through
invoke bindings rather than duplicating their behavior. Native PointF adapters
pass scalar coordinates, preserving geometry constructor counts. Cardinal/angle
conversion remains native; frame movement, arrival dispatch, callback ownership,
physics resources, and parent/removal semantics are unchanged.

Velocity setters preserve an active move-to request. Move/stop cancel its active
flag without clearing destination, speed, or retained callback. Pair assignments
invalidate physics only when either coordinate changes; axis setters always
invalidate, including same-value assignments. Raw stored-field assignment remains
untracked. Comparisons keep the existing exact float semantics.

Native physics and movement use generated private-field bindings for their
source flags. The former handwritten synchronization-field contract is removed,
not duplicated or extended with another native field. No compiler, VM, opcode,
Interpreter-layer, general cleanup, or allocation-contract changes are added.

Regressions cover tracked/raw/axis behavior against native
physics, alternate caller VMs, legacy contexts and receiver independence,
source and native movement cancellation, move-to rearming/arrival, ordinary
constructor storage, and unchanged geometry construction counts. The consuming
application-process check exercises velocity operations during queued creation.
The known cleanup bug remains deferred with its existing checks unchanged.

ALL_BUILD, bindings, tooling, compiler exports, module-runtime integration,
packaged graphical smoke, generated binding freshness, unchanged regenerated
grammar, refreshed strict documentation, and whitespace checks passed. All new
movement tests and existing game/standalone tests pass except the four known
constructor-failure cleanup assertions. The remaining-unit group also retains
the two known LogModuleTest.cpp:271 assertions. No tests were weakened or skipped
to conceal those deferred failures. The full language group and manual
gameplay/editor validation were not run for this slice.

Stop for review. Next review moving move-to setup and per-frame steering into
Nomad, including the arrival-callback ownership/invocation boundary before moving
callback state. Keep physics resources and parent/Scene lifecycle changes
separate, and do not resume failure cleanup without explicit approval.

#### Common math hub expansion: complete

The user selected a math-only prerequisite before move-to steering. The source
math hub now declares hypotenuse and atan2 plus sine/cosine/tangent and inverses,
absolute/squareRoot/power, round/truncate, minimum/maximum/clamp, natural/base-10
logarithms/exponential, and radians/degrees conversion. Absolute, minimum,
maximum, and clamp have int overloads; other additions are float-only. Existing
ceiling/floor behavior and conversion APIs remain unchanged.

Ordinary native numeric callbacks implement the source foreign declarations.
The same function definitions register direct standalone-host functions through
the existing registerSystemFunctions API. Existing typed native binding paths
supply compile-known parameter/result types; no VM/Interpreter changes, new
opcodes, per-call metadata lookup, or execution allocation layer is added.
Module binding resolves and validates declarations before execution and reports
missing/mismatched signatures instead of silently creating replacement APIs.

Angles use radians. Floating-point functions follow standard NaN/infinity
semantics; minimum/maximum ignore one NaN, while clamp propagates NaN.
Integer absolute overflow and reversed clamp bounds raise explicit function
errors. These dynamic numeric-domain checks belong to the math functions, not
repeated compiler correctness checks in the VM.

Regressions cover the callable groups and int overloads,
atan2 quadrants, robust vector lengths, rounding/conversions, NaN/domain behavior,
explicit errors, module execution/analysis, missing declarations, source-only
binding generation, and consuming application execution. Entity steering,
callback ownership, and failure cleanup remain unchanged.

ALL_BUILD, all new math regressions, bindings/source-only generation, tooling,
module-runtime integration, compiler exports, packaged graphical smoke, refreshed
strict documentation, and whitespace checks passed. The retained editor grammar
was regenerated for the new math names. Remaining units retain only the two known
logging assertions and four deferred constructor-cleanup assertions. The language
group retains only the known CallableCatalogTest.cpp:319 diagnostic-text
assertion. No unrelated failures were changed or suppressed, and no manual
gameplay/editor validation was performed.

Stop for review. Next return to source move-to setup and steering using the new
math APIs, reviewing the arrival-callback boundary before moving callback state.
The recommended bounded path reports arrival to the existing native callback
dispatch first; no callback-lifetime, parent/Scene, or failure-cleanup change is
approved by this math increment.

#### Closed source math hub: complete

The math hub is a closed Nomad declaration in its own math.nomad source file;
declarations.nomad retains the open system hub. Every math function, including
ceiling and floor, has a source foreign signature. C++ binds those existing
signatures and supplies no additional math declarations during module parsing.
The unified math callback list also preserves the existing standalone
registerSystemFunctions entry point and numeric behavior. System remains open.

Application scripts can no longer extend or redeclare math. Existing tests now
place custom rounded helpers in their own hub while continuing to extend system;
focused regressions reject both open and closed math redeclarations. Source-only
binding analysis now covers ceiling/floor without loading native modules.
No compiler, VM, ownership, or execution-allocation behavior changes are added.

ALL_BUILD, closed-hub extension regressions, math/standalone tests, bindings,
source-only ceiling/floor analysis, tooling, module-runtime integration, compiler
exports, packaged graphical smoke, refreshed grammar, strict documentation, and
whitespace checks passed. Remaining units retain only the two known logging and
four deferred constructor-cleanup assertions. The full language group and
manual gameplay/editor validation were not rerun for this follow-up.

This change preserves the preceding uncommitted common-math increment. Move-to
steering and failure cleanup remain outside this increment. Stop for review.

#### Source move-to setup and steering: complete

Entity's private beginMoveTo method owns destination/speed setup and the existing
velocity-dirty/active effects. The private advanceMovement(framesPerSecond)
method performs steering with the ordinary math.hypotenuse/atan2/cosine/sine APIs
and returns true on arrival. It does not construct replacement geometry values.
Native Entity forwards both callback-taking setup overloads and preserves its
inactive fast gate before invoking steering.

Arrival assigns rectangle coordinates directly, clears velocity through the
existing tracked setter, and clears the active request before returning true.
It preserves the destination and position-dirty semantics, including normal
physics writeback rather than teleporting a body. Zero/negative speeds remain
unrestricted. The existing native callbacks run after steering in the same Game
context and update-system order; their storage, captures, release timing, and
callable-ID versus closure dispatch remain native and unchanged.

The new source dependency on math is explicit in standalone test hosts through
the existing system registration API. ModuleHost already loads system for game.
No new VM/compiler/opcode behavior, Interpreter dependencies, callback bridge,
allocation mechanism, failure cleanup, or parent/Scene lifecycle is added.
All earlier uncommitted math work and concurrent user source changes are retained.

Regressions cover ordinary source storage/alternate VMs,
diagonal stepping and exact arrival, zero/negative speeds, callback order/captures
and replacement ownership, physical-body writeback, and actual queued gameplay
through source steering and a native arrival callback. Existing cancellation,
rearming, and constructor-count checks remain in place. Stop for review before
selecting the source arrival-callback migration.

ALL_BUILD, all new steering/callback regressions, bindings/freshness, tooling,
module-runtime integration with actual queued steering and arrival, compiler
exports, packaged graphical smoke, refreshed grammar, strict documentation, and
whitespace checks passed. Constructor counts stay at one Rectangle and three
Points through both steering and arrival. Remaining units retain only the two
known logging and four deferred constructor-cleanup assertions; no checks were
weakened or skipped. The full language group and manual gameplay/editor validation
were not rerun for this source/host-bridge increment.

Next discuss replacing the native callable-ID/closure arrival storage with a
source delegate, including capture lifetime, cancellation/replacement behavior,
and preservation of the scene/entity callback context. Do not combine that
decision with parent/Scene lifecycle changes or resume failure cleanup.

#### Consistent callable names: cleanup validated; awaiting review

The shared Callable metadata tracks ShortName, QualifiedName, and FullName for
functions, methods, constructors, and generated callables. Source declarations
use filename$QualifiedName, with constructors named Type.init. Foreign
implementations keep their Nomad declaration origin when bound or replaced.
C++-only registration uses cpp:filename$registrationFunction$QualifiedName;
typed and owner-member registration forward the original `Location`, captured
at the public registration boundary.
Registration-function names omit compiler template/lambda decorations.

SourceIdentity retains the complete backing-file identity independently of the
readable basename, preserving file-private resolution. Overloads can share all
three names while IDs/signatures remain distinct. Existing catalog keys and VM
call dispatch are unchanged; name construction occurs only at registration or
compilation. The SourceText identity calculation is shared with compiler scopes.

The approved follow-up removes Callable's legacy name and ambiguous getName
APIs, migrating consumers to short or qualified names. Lookup keys remain in
Runtime's existing registration index, including file-private and generated
accessor keys; they are not stored as a fourth name on each callable.
Location moves to a logging-independent core header. Shared helpers normalize
MSVC/GCC function signatures and use filesystem stem rules with UTF-8 paths
and either separator. Automatic registration-boundary capture and aggregate
native definitions are retained, as approved.

The unfinished overload draft was preserved in the session patch
paused-overload-and-naming-wip.patch before isolating this naming increment.
That patch includes the overlapping early naming edits and must be reviewed,
not blindly reapplied. Shared-catalog/overload design and source math
implementations remain separate pending work, not part of this increment.

Prior naming increment validation: the full build, binding and tooling unit CTests, compiler exports,
module-runtime integration, and strict MkDocs check pass. All three new naming
regressions pass, covering source and C++ origins, typed/raw and member
registration, foreign rebinding, methods/constructors/generated names,
template/lambda callers, and same-basename private source files with independent
visibility. The language CTest retains its pre-existing parameter-layout
diagnostic assertion failure (expected event-dispatch, actual delegate-dispatch).
No manual gameplay validation was performed. Stopped for review before the
shared-catalog/overload increment.

Follow-up validation: ALL_BUILD, bindings, tooling, compiler exports, LSP process,
module-runtime integration, graphical package smoke, and regenerated strict
MkDocs pass. The native-origin fixtures cover MSVC/GCC signatures, templates,
anonymous scopes, UTF-8 filenames, and both separators. A standalone check built
and ran the shared normalization code with real GCC 13, verifying five direct,
template, lambda, and nested-lambda captures; the full Linux SDK was not rebuilt.
Private functions with matching filenames and qualified names remain distinct
from each other and a public function of the same name. Synthetic module roots
stay hidden, hub accessor names survive source updates, and normal binding,
constructor display, and interpreter validation behavior is preserved.

The 794-case language suite retains only the existing event-/delegate-dispatch
diagnostic assertion. The 786-case remaining suite retains only its two existing
logging assertions and four deferred constructor-failure cleanup assertions.
These baseline assertions were not changed. No manual gameplay validation was
performed. Stopped for review; shared overload and source math work remain pending.

#### Shared-catalog source overloads: validated; awaiting review

Ordinary source functions and hub functions use the existing function indexes,
callable catalog, and shared overload resolver. Source and foreign
implementations can contribute signatures under the same name without changing
selection priority. Headers identify their own bodies by parameter signature.
Duplicate parameter comparisons are shared with script methods/constructors;
their existing member rules and native constructor type-equivalence rules remain
unchanged. No hub-only overload path or VM instruction is added.

Free-function parser-shape rules remain unchanged. Source parameter signatures
are checked after header collection and again after later function generation
and resolution. Private source identity remains part of scoped lookup.
Named callbacks use their delegate parameter types to select an overload;
parameterless receiver calls select the zero-argument overload rather than
assuming the first declaration has no parameters.

The existing three-argument host script-registration API still requires a unique
name. The explicit-parameter overload admits source declarations sharing a name;
compilation validates their parameter signatures.
Validation: ALL_BUILD, bindings, tooling, compiler exports, LSP process,
module-runtime integration, graphical package smoke, strict MkDocs, and
whitespace checks pass. Seven new overload integration cases cover argument
types/counts, cross-file hub declarations, source/foreign declaration and
registration order, named callbacks, zero-argument receivers, recursion,
private scopes, invalid signatures, and unmatched calls. Source-hub binding
generation retains both invoke overloads.

The 801-case language group retains only the existing event-/delegate-dispatch
diagnostic assertion. The 786-case remaining group retains only its two logging
and four deferred cleanup assertions. Baseline assertions were not changed.
No manual gameplay validation was performed.

Source math implementations are not part of this increment. Stopped for review;
next convert math functions that remain accurate and reasonably fast in Nomad,
including clamp, using the shared source and ordinary assertions while retaining
the native numerical primitives that require their precision or performance.

Approved follow-up: function creation takes an ordinary parameter vector, with
no optional-container registration mode. Source-file entry collisions remain
checked during source registration; ordinary callable signatures are checked
during compilation. The stale void/value category restriction is removed.
Overload selection uses argument types/counts, then rejects a selected void call
only when a value is required; result-discard and ownership behavior are unchanged.
Return types alone still do not distinguish duplicate signatures.
Follow-up validation: ALL_BUILD, bindings, tooling, compiler exports, LSP process,
module-runtime integration, strict MkDocs, and whitespace checks pass. Regressions
cover omitted/explicit empty vectors, immediate source-entry collisions, mixed
void/string-returning source and native overloads in either order, discarded
owned results, deferred native signatures, and selected void calls in value
contexts. Duplicate parameter signatures still fail even with different returns.
The 804-case language group retains only its known diagnostic assertion, and
the remaining group retains only its two logging and four deferred cleanup
assertions. No VM/opcode changes or manual gameplay validation. Stopped for review;
source math conversion remains pending.

#### Shared source math implementations: validated; awaiting review

The approved source slice moves int/float absolute and clamp, integer
minimum/maximum, and degree/radian conversions into math.nomad. Float min/max,
rounding, trigonometric/exponential/logarithmic functions, square root, power, and
stable hypotenuse remain native. Source functions use ordinary operations;
integer-magnitude overflow and reversed bounds use ordinary assertions.
NaN propagation, infinities, signed zero, and angle-conversion precision remain
part of the existing numeric contracts.

The initial standalone CompilerContext registration embedded the authoritative
math source through CMake. That parallel loading path was rejected during review.
The embedded template, generated-header configuration and registerSystemFunctions
source-injection API are removed. Lightweight hosts now register ordinary module
source roots with their compiler and use the existing parse hook to bind native
signatures, as ModuleHost already does. There is no alternate native math
implementation, library-owned script source, hidden compilation or new compiler
loading mechanism.

Validation exposed a lexical-parameter prerequisite, approved before changing
compiler semantics: parameters and their captured values take precedence over
same-named global functions/constants/hubs; unrelated hub names no longer forbid
parameter declarations. Qualified references and receiver/keyword rules remain
unchanged. The fix is shared compiler resolution, not renaming library parameters
or changing application scripts to hide the failure.
Validation: ALL_BUILD, audio, bindings, tooling, module script staging, compiler
exports, LSP process, module-runtime integration, graphical package smoke,
binding freshness, and regenerated strict MkDocs pass. TextMate generation now
includes public source functions as well as native functions, preserving the
previous exported grammar after regeneration; a math-highlighting regression
covers both implementation kinds. The source math and standalone-host regressions cover int extremes,
NaNs, infinities, signed zero, ordinary assertion diagnostics, unresolved host
types, and shared source metadata. Angle conversions meet a 1e-6 relative float
tolerance; they are not required to be bit-identical to C++ constants.

The parameter-scope regressions cover global functions/constants/hubs, qualified
references, callback parameters, and captured parameters. Language fixtures
configure the ordinary module roots before source registration so callers can
still append source/object roots first. Compiler-inspection tests count the source under test
without mistaking standard-library functions for generated expression functions.

The 806-case language group retains only its known diagnostic assertion.
The 788-case remaining group retains only its two logging and four deferred
constructor-cleanup assertions. No baseline assertions or consuming scripts
were changed to hide engine failures. No VM/opcode changes, full Linux SDK
rebuild, or manual gameplay validation.

Stopped for review. The next migration discussion is source-owned Entity arrival
callbacks: agree on delegate capture lifetime, cancellation/replacement, and
scene/entity callback context before implementation. Parent/Scene lifecycle and
deferred failure cleanup remain separate.

Source-loading cleanup validation: ALL_BUILD, bindings, tooling, source staging,
compiler exports, LSP process, module-runtime integration, graphical package
smoke, binding freshness, unchanged regenerated grammar, and strict MkDocs pass.
Regressions verify file-backed source identity, unresolved host types, and ordinary
compiler overrides changing math behavior without rebuilding the native library.
The 806-case language group retains only its known diagnostic assertion, and the
789-case remaining group retains only the two logging and four deferred cleanup
assertions. No embedding or source-injection API references remain in native
library/test code, and no new production loading mechanism or module-ownership
change was introduced. Existing unrelated worktree changes are preserved.

#### Interactive overload return contexts: validated; awaiting review

Standalone interpreter calls preserve the result of the overload selected by
argument types, regardless of whether a void or value-returning overload was
registered first. Void calls remain valid statements and are rejected before
execution in assignments, arguments, and compound expressions. Multiline call
statements continue to discard results. Native and compiled source overloads
share the existing resolver; no VM or source-loading changes were needed.

Validation: ALL_BUILD passes. Two new interpreter regressions cover native and
source overloads in both orders, owned-string results and cleanup, value-context
rejection without side effects, and multiline result discarding. The 806-case
language group retains only its known diagnostic assertion; the 791-case
remaining group retains only its two logging and four deferred constructor-cleanup
assertions. Strict MkDocs and whitespace checks pass. These baseline assertions
were not changed. No manual gameplay validation was performed. Stopped for review.

#### Compiler options and conditional assertions: validated; awaiting review

CompilerOptions holds compilation settings and is passed as the second
CompilerContext constructor argument. Contexts own their options snapshot;
nested initializer, inference, and format-expression contexts preserve it.
Assertions remain enabled by default. Disabling them retains parsing and
type-checking but omits their condition evaluation, check, and failure message.
Application and module sources, including math, use the same setting.

The following step will connect this option to TOML and command-line overrides:
CLI overrides TOML, then development runs default to enabled and packaged games
default to disabled. An explicit setting applies to both run and package.
Packaging must preserve sources unchanged and record the effective option in
the packaged configuration, since scripts are compiled at application startup.
No configuration, CLI, packaging, or VM behavior changes in this increment.

A validation probe found a separate existing parser/tokenizer-context mismatch
for inline callbacks declared directly in hub variable initializers. That issue
is not changed here; regression coverage uses ordinary callbacks and hub
functions, with module assertions exercised from a hub initializer.

Validation: ALL_BUILD, tooling, regenerated strict MkDocs, and whitespace checks
pass. Regressions cover context-owned option snapshots, omitted condition calls
and failure messages, nested callables, module assertions, and invalid assertion
syntax/types with either option value. The 808-case language group retains only
its known diagnostic assertion; the 791-case remaining group retains only its
two logging and four deferred constructor-cleanup assertions. No baseline
assertions were changed. No manual gameplay validation was performed. Stopped
for review before configuration and CLI integration.

Approved follow-up: hub-initializer assignment resolution now reuses the supplied
CompilerContext. A scoped owning-hub/initializer state restores the caller's
settings on normal completion, reported errors, and escaping exceptions.
Options and diagnostics remain in the original context. Other context creation,
including parsing and type inference, is unchanged.

Follow-up validation: ALL_BUILD and whitespace checks pass. The new regression
verifies context identity, nested initializer-state restoration, diagnostic
ordering/source locations, and exception unwinding. Existing initializer
restrictions, format-string scopes, and source diagnostics pass. The 808-case
language group and 792-case remaining group retain only the same seven baseline
assertions. No manual gameplay validation was performed. Stopped for review;
TOML, CLI, and packaged assertion defaults remain the next step.

#### Assertion configuration and CLI: validated; awaiting review

The shared configuration reader resolves CompilerOptions in CLI, TOML, then
default order. Development projects and non-project hosts enable assertions by
default; packaged projects disable them by default. An explicit
compiler.assertions boolean applies to both development and packaging,
independently of game.debug.

The run, check, and package commands accept mutually exclusive --assertions and
--no-assertions flags. Compiler check/dump commands and runtime/packaged
executables accept them too. Application arguments after -- remain opaque.
Module hosts pass the resolved options through the existing compilation path.
Packaging uses the selected settings for preflight compilation and records
their effective values in release TOML without rewriting any sources.

Validation: ALL_BUILD, the tooling CTest group, compiler exports, module-runtime
integration, graphical package smoke, package integration, regenerated strict
MkDocs, and whitespace checks pass. Regressions cover precedence, invalid TOML,
conflicting flags, side-effect omission, module math checks, runtime overrides,
packaged defaults, and byte-identical application/module sources. Existing
assertion-based package validations explicitly enable checks to preserve their
coverage. Runtime/package validation was automated and headless; no manual
gameplay validation or full unit-suite rerun was performed.

Stopped for review. The assertion-configuration feature is complete. A proposed
separate follow-up is the known inline-callback parser/context mismatch in hub
initializers; source-owned Entity arrival delegates still require their own
design discussion before implementation.

#### Shared runtime command-line parsing: validated; awaiting review

ProgramOptions now supports a root/default handler without a command verb and
opt-in acceptance of module-owned options. Named verbs and standalone global
actions retain priority; commands remain strict unless pass-through is enabled.
Root and verb commands share option binding, validation, application-argument
boundaries, and generated help.

The runtime uses that shared parser instead of its handwritten scanner.
No-argument project discovery, module-owned options, and the original argument
vector passed to ModuleHost are preserved. Help works without loading a project,
including the shared -h alias. Registered host-option values are validated by the
shared parser. Runtime packaging includes the parser's native dependency.

Validation: ALL_BUILD, compiler exports, module-runtime integration, graphical
package smoke, package integration, regenerated strict MkDocs, and whitespace
checks pass. Regressions cover root binding/reset/help, opt-in unregistered
options, strict registered-option errors, verb/global priority, and unchanged
forwarding of all nine tokens in a mixed host/module/application argument probe.
The 794-case remaining group retains only its two logging and four deferred
constructor-cleanup assertions. No baseline assertions were changed. Runtime
checks were automated and headless; no manual gameplay validation or full
unit-suite rerun was performed. Stopped for review.

#### Hub-initializer inline callbacks: validated; awaiting review

Hub initializer expressions now parse with the original context shared by their
tokenizer, using the existing scoped hub/initializer state. Inline callback
bodies use ordinary function scope and preserve the caller's initializer state
when parsing finishes.

Approved capture boundary: initializer callbacks cannot capture entry-script
locals, parameters, or an object-script receiver. Their own parameters/locals
and nested captures work normally; globals and qualified hub members remain
accessible. Callback declarations retain their own source identity and private
access, even when different files contribute to the shared initializer.
The existing initializer and closure machinery is reused without VM changes.
This resolves the parser/context mismatch noted during assertion-option work.

Validation: ALL_BUILD, tooling, bindings, compiler exports, module-runtime
integration, regenerated strict MkDocs, and whitespace checks pass. The
810-case language group retains only its known diagnostic assertion. New
regressions cover cross-file private hub scope, delayed invocation, retained
nested captures, callback parameters and formatted results, and source-located
errors for invalid entry-frame captures. Disabled-assertion coverage now uses
an inline hub-initializer callback directly. No baseline assertions or consuming
scripts were changed to conceal failures. No manual gameplay validation or full
remaining-suite rerun was performed.

Stopped for review. The next migration discussion is source-owned Entity arrival
delegates: agree on capture lifetime, cancellation/replacement, and scene/entity
callback context before implementation. Parent/Scene lifecycle and deferred
constructor-failure cleanup remain separate.

#### Source-owned arrival delegates: validated; awaiting review

Approved lifetime and API decisions:

- Retain the stored callback after arrival, including its captures, until a new
  move-to request replaces it or entity destruction releases it. Invocation is
  still once per completed request, not once per update.
- Move/stop cancellation does not invoke or release the stored callback.
  Destination and speed remain unchanged. Velocity-only setters do not cancel
  move-to motion.
- C++ movement callbacks use ClosureRef only. Migrate callers and remove the
  CallableId movement overloads rather than retaining compatibility adapters.
  Other callback families and their APIs are outside this increment.

Bounded implementation:

1. Declare an ordinary parameterless game.EntityArrival delegate and store it
   privately in entity.nomad, initialized with the existing empty singleton.
   The existing source move-to setup accepts and replaces that delegate.
2. Make source steering return the completed delegate, or the empty value when
   there is no callback to dispatch. Clear the active request before returning
   the completed delegate, but preserve the stored reference.
3. Keep frame scheduling, the inactive-request gate, and Game's existing native
   callback dispatcher. It establishes the arriving entity/scene context and
   clears the other-entity selection while retaining the closure's lexical
   captures. Do not introduce a second context/dispatch implementation.
4. Remove native arrival callback storage and its ID-versus-closure branch.
   Use ordinary generated delegate bindings and the caller's VM explicitly.
   Keep the existing Nomad moveTo/moveToThen entry points for this slice.
5. Preserve update-system ordering, next-update rather than immediate arrival
   dispatch, callback exception propagation, and rearming from inside a callback.
   Completion must not overwrite a new request started by that callback.

Existing entity detachment already releases its source field storage; preserve
that cleanup behavior, including when a callback captures an entity reference.
No new VM/compiler behavior, per-frame callback allocation, parent/Scene
lifecycle redesign, or constructor-failure cleanup is part of this migration.

Validation covers callback identity and capture retention after arrival and
cancellation, release on replacement/destruction, rearming, game context and
lexical receiver preservation, unchanged movement/physics effects and geometry
constructor counts, generated binding/grammar freshness, and the consuming
runtime/package smoke paths.

Implemented as approved: native movement forwards closures into source storage;
source steering returns the due delegate without invoking it. The generated
game_EntityArrival handle and its private field accessors share the existing
binding machinery. Native callback-ID overloads and both native arrival fields
are removed. Existing Nomad movement entry points and consuming scripts are
unchanged.

ALL_BUILD, bindings, tooling, source staging, compiler exports, module-runtime
integration, graphical package smoke, binding freshness, byte-identical grammar
regeneration, all ten editor checks, strict MkDocs, and whitespace checks pass.
The 796-case remaining group retains only its two logging and four deferred
constructor-cleanup assertions. No baseline assertions were changed. Regressions
also verify source-only steering with another VM, reusable empty delegate
identity, a callback replacing itself while active, and failure propagation
without retrying a completed movement. Geometry constructor counts remain
unchanged. No VM/compiler changes, full language-suite rerun, Linux SDK rebuild,
or manual gameplay validation were performed.

Stopped for review. Proposed next step: discuss exposing ordinary source move-to
methods to typed entity references and the treatment of the existing
this/other entry points, especially broadcast-selection behavior, before
changing those public APIs. Other callback families, parent/Scene lifecycle,
and constructor-failure cleanup remain separate.

#### Public source move-to methods: work in progress; parser prerequisite

Approved public API for typed game.Entity receivers and lexical entity `this`:

```text
entity.moveTo x y speed
entity.moveTo x y speed callback
entity.moveTo destination speed
entity.moveTo destination speed callback
```

Coordinates and speed are floats, destination is a Point, and callback is a
game.EntityArrival. Use ordinary overloads rather than adding a moveToThen
method to the class. No-callback overloads supply the existing empty delegate;
Point overloads forward their coordinates without constructing replacement
geometry.

Promote the existing source beginMoveTo implementation into the coordinate-plus-
callback moveTo overload. Route the other overloads and native C++ movement
forwarders through that one implementation, then remove the obsolete private
method and update generated bindings/callers. Arrival ownership, retention,
cancellation, scheduling, rearming, context, and failure behavior remain as
approved in the preceding increment.

Keep the live native this/other context adapters until an explicit entity-
reference/selection replacement is designed. Bare legacy this/other values
remain integer IDs; other movement calls remain broadcasts. These adapters
select targets and forward to the same source implementation, not a second
movement implementation. Their names and accepted coordinate forms are
unchanged in this increment.

Preserve once-only argument/closure evaluation before a broadcast, the same
closure instance shared across selected targets, and existing empty-selection
behavior. Do not silently replace broadcasts with first-entity calls or
per-target argument/closure evaluation. Lexical class `this` continues to use
ordinary member lookup. A discovered primary-expression precedence defect was
fixed with explicit approval: reuse the existing member-candidate predicate
before looking up dotted free functions or constants. Ambient dotted APIs
outside lexical receivers retain their existing behavior.

Validation will cover all four source overloads through typed parameters and
entity/object-script receivers, distinct ambient game contexts, the existing
retention/rearming/physics contracts, and broadcast evaluation/callback identity.
Regenerate bindings and verify grammar freshness; run the focused unit and
consuming runtime/package checks before stopping for review.

The four source overloads, native forwarder, and regenerated game bindings are
implemented in the worktree, but this increment is not complete. Validation
exposed a second prerequisite: the parser uses the longest method signature's
parameter layout before selecting an overload. The Point-plus-inline-callback
form places its callback in a different position from the coordinate form.
It is consequently parsed as a value and reports a later unexpected `end`.
Do not rename the API or alter scripts to hide this parser limitation.

Current validation: ALL_BUILD passes. Tooling passes; the generic class/struct
receiver-precedence regression and legacy broadcast regression pass. The
811-case language group retains its known diagnostic assertion. The 798-case
remaining group has one new failing public-movement regression in addition to
its six known logging/constructor-cleanup assertions. Bindings passed before
the precedence fix. Full movement/runtime/package and grammar validation is
unfinished. Keep the failing regression visible and do not report the movement
increment as validated.

Implementation is paused by agreement for the shared-parser plan below.
Designing explicit context/selection references and removing the legacy
adapters remain separate discussions.

#### Shared overload argument parsing: implementation in progress

The user approved implementing the reviewed shared-parser prerequisite.
The existing callable catalog and shared Runtime overload resolver remain authoritative;
there must be no movement-, hub-, or native-versus-source-specific resolver.

Current reusable paths:

- Parser.cpp parses argument lists for functions, methods, and constructors.
  Its method path currently picks the longest declaration as a parsing shape.
- Argument::resolveOverloadType already resolves ordinary expressions without
  committing them to one parameter type.
- Function calls and member expressions already delegate overload selection to
  the shared Runtime resolver. Callback parsing currently needs a signature too
  early, before that selection has happened.

Proposed sequence:

1. Separate argument syntax from parameter binding in the shared argument path.
   Parse each ordinary expression once. Retain named/inline callback syntax,
   parameter names, source spans, and lexical context until its expected
   signature can be established. Reuse the current tokenizer, expression,
   function-body, and argument machinery rather than adding a second parser.
   Preserve `then` boundaries and the interpreter's existing callback limits.
2. Resolve ordinary argument types through the existing inference machinery.
   Use owner/name candidate indexes and the shared resolver to establish
   compatible parameter expectations, including callback positions/signatures.
   Do not guess from the longest/first declaration, execute expressions to learn
   types, or force unresolved source return types to resolve during parsing.
   A pending inferred type must remain distinct from an intentional
   compiler-supplied argument; the resolver currently treats null argument types
   as non-discriminating.
3. Bind callbacks to a uniquely established expected signature and finish
   ordinary resolution/capture analysis. Callback registration/materialization
   must happen once, not speculatively once per candidate. Preserve source
   identity, private access, receiver captures, and CompilerOptions.
   Extend the existing shared argument/resolution contracts where necessary;
   do not introduce an independent callback overload-ranking algorithm.
4. Preserve exact-before-compatible matching, duplicate-signature rules, and
   post-selection access/void-context checks. If a name could denote a value-
   returning call or a callback reference, keep the interpretation contextual
   until signature information can distinguish it. Report genuine ambiguity
   rather than preferring registration order or one callable implementation.
   Review that ambiguity policy before implementation.
5. Apply the shared mechanism to the existing callable entry points, keeping
   their current registration rules. Do not silently relax the documented
   free-function/hub parser-shape restrictions, predicate/event rules, or hidden
   source-parameter rules in this prerequisite. Discuss any necessary changes
   to those accepted signatures separately.

Keep all changes in the frontend. The result remains a selected callable ID and
the existing typed argument/closure representation; no VM changes, new opcodes,
runtime overload selection, or callback syntax are proposed.

Focused validation:

- A small non-game method-overload regression with callbacks at different
  positions, covering named callbacks, inline callbacks, and delegate values.
- Reversed registration/declaration order, inferred source expression types,
  parameterized callbacks, and ambiguity/unmatched-call diagnostics.
- A value-returning function used as an ordinary argument must not silently
  become a callback reference; invalid callbacks must not leave speculative
  callable registrations behind.
- Existing function/hub/constructor argument paths, private/lexical scopes,
  interpreter rejection rules, and runtime evaluation order remain unchanged.

Current draft:

- Argument syntax is collected across the candidate signatures instead of using
  the longest declaration's parameter layout.
- Inline callback bodies are registered and parsed once; their parameter types
  are bound after selection. Callback parameter types participate in inference
  convergence.
- The shared resolver distinguishes pending expression types, supplied source
  arguments, inline callback signatures, and named callable alternatives.
- Three new generic regressions pass: shifted callback positions for classes
  and structs in either declaration order; contextual parameter inference and
  lexical receiver capture; and genuine value/callback ambiguity with explicit
  expression and inline-callback alternatives.
- The original Point-plus-inline-callback movement regression now passes
  unchanged, as does the legacy broadcast regression.

The prerequisite is still incomplete. A fourth regression exposes a valid
unparenthesized value call at a mixed value/callback position:

```nomad
receiver.apply 20 increment 20 increment
```

For the coordinate-like overload, the first `increment 20` is a value-producing
call and the last `increment` is a callback reference. The draft retains the
first name as a callback candidate but consumes its argument as an outer
argument, so compilation fails. Do not require parentheses, pick a preferred
interpretation, or change the consuming source to hide this regression.

This needs deferred argument grouping as well as deferred callback typing.
The user chose a revised plan followed by review, not further implementation.
No grouping implementation or new language restriction has been approved or
added.

Validation before the resolver/layout foundation: ALL_BUILD, bindings, and
tooling pass. The 815-case
language group has the known catalog diagnostic assertion plus the new
unparenthesized-value-call regression. The 798-case remaining group retains
only its six known logging/constructor-cleanup assertions. Keep the new failing
regression visible; do not mark the shared parser or public movement migration
complete. Runtime/package and grammar freshness checks remain pending.

##### Proposed extension: defer grouping at contextual callable names

The expected interpretation of the failing source is:

```text
receiver.apply [20] [increment 20] [increment]
```

The brackets above illustrate argument boundaries; they are not proposed
syntax. Choosing an expected type for a single already-grouped argument is too
late: the current draft has already assigned the second `20` to the enclosing
method instead of the first `increment` call.

Proposed behavior:

- Preserve existing valid unparenthesized calls. Do not require source edits or
  introduce a preference for the first, longest, native, or source declaration.
- A parenthesized expression remains an explicit value expression. Inline
  `fun`/`then` syntax remains callback syntax; delegate variables and member
  reads remain ordinary expressions.
- At a bare callable name in a mixed value/callback position, retain both the
  callback-reference boundary and the ordinary-call boundary when supported by
  the candidate signatures. Pending return types do not remove either option.
- Reject genuinely ambiguous complete interpretations. For example, with
  `select(operation:Step, value:int)` and `select(value:int)`, the source
  `receiver.select increment 20` may mean either two arguments or one
  value-producing call. If both match equally well, report ambiguity rather
  than choosing a grouping.
- Preserve the existing rules for ordinary call association outside these
  contextual positions. Do not broaden free-function/hub registrations or add
  new bare factory/callback forms incidentally.

Proposed frontend representation:

1. Retain unresolved syntax at the enclosing expression boundary before
   producing the final ArgumentList. A contextual name has alternative
   consumption boundaries, not two eagerly compiled arguments. Store source
   spans and stable syntax-node references so alternative layouts can share
   the same expressions and callback bodies.
2. Share common syntax and continuations instead of copying ASTs. Reuse the
   existing tokenizer and expression/operator grammar; do not add a parallel
   expression parser or reparse each candidate signature. The design must
   account for nested calls and operators before implementation is approved.
3. Use one grammar implementation for ordinary and contextual expressions.
   Unambiguous syntax still lowers directly to the existing AST. Replace the
   draft's single-name commitment where grouping is contextual; do not layer
   an independent fallback parser over NamedCallableArgument. Reuse deferred
   inline-callback typing and the existing bound argument implementations
   where they remain applicable.
4. Parse each inline callback body and register its source function once during
   parsing, before format preparation and receiver-requirement analysis. No
   speculative functions per candidate/layout, repeated capture registration,
   or additions to the compiler's function list during inference.
5. Respect enclosing expression/call delimiters, line boundaries, event and
   source-parameter syntax, and the existing `then` root/body boundaries.
   Hidden source arguments consume no source tokens. A grouping cannot become
   valid by dropping or swallowing tokens belonging to its enclosing syntax.

Proposed shared resolution and binding:

1. Describe each syntactically valid argument layout using the existing rich
   argument descriptors plus an opaque layout identity. Runtime receives types,
   callable IDs, and layout identities, not tokens or AST nodes.
2. Extend the existing shared resolver to consider callable/layout pairs in
   its single ranking pass. Do not invoke independent member/hub/grouping
   ranking algorithms and then choose among their answers in the compiler.
   Preserve exact-before-compatible ranking across all viable pairs.
3. Keep unresolved value-call return types pending, distinct from intentionally
   supplied arguments. Preserve viable layouts until inference distinguishes
   them; do not inspect runtime values or force return inference during parsing.
4. A result identifies both the selected callable and the selected layout.
   Distinct equally ranked interpretations remain ambiguous even if they reach
   the same outer callable ID. Diagnostics should identify the contextual name
   and competing argument boundaries, not describe it as a supplied argument.
5. Bind an inline callback's parameter types when they are uniquely established.
   If several still-viable pairs agree on those parameter types, binding need
   not wait for the outer callable ID or expected callback return type. Infer
   the callback's return from its body; select its final callback type later.
   This is parameter-context agreement, not a second overload-ranking rule.
   Otherwise keep its parameter types pending and reuse the compiler's
   inference/convergence passes.
6. Materialize the selected layout once into the existing typed ArgumentList,
   FunctionCallExpression, and callback argument representation. Reuse existing
   access, return-type, value-context, closure/capture, and interpreter checks.
   Preserve right-to-left, once-only execution of the selected expressions.

Before coding, review the syntax-sharing and boundary model against:

- The failing `apply` example, with exactly one valid complete grouping.
- The `select` example, with two genuinely ambiguous complete groupings.
- An inferred first argument that eliminates a grouping only on a later pass.
- Nested unparenthesized calls, binary operators, explicit parentheses, and
  callbacks before later outer arguments.
- Inline bodies, named callbacks with parameters/captures, delegate values,
  hidden source arguments, and `then` at its existing accepted boundaries.

Do not silently cap the alternatives or discard layouts to control complexity.
Share common syntax, avoid enumerating duplicate layouts, and prune impossible
arity/syntax combinations without guessing types. If preserving these contracts
requires a wider expression-parser rewrite or a new language restriction, stop
and discuss that scope rather than implementing it under this proposal.

##### Review and implementation gates

This revision is a design proposal only. The current draft and its failing
regression remain visible for review.

After approval, implement and validate the grouping extension as the next
frontend increment. The four generic regressions must pass, including the
currently failing unparenthesized-call case; add focused genuine-grouping-
ambiguity, nesting/boundary, and evaluation-count coverage in the existing test
files. Retain the unchanged Point/inline and broadcast regressions. Run the
targeted language, remaining, binding, and tooling CTests and ALL_BUILD, clearly
separating the known seven baseline assertions from new failures. Stop for
review after the shared parser is actually validated.

##### Resolver/layout foundation: implemented and validated

The boundary review found that expression grouping must also participate.
For example, `receiver.select answer - offset` can represent a value expression
`(answer) - offset` or a callback `answer` followed by the unary expression
`-offset`. The current expression parser commits that choice before argument
resolution. Supporting both is wider than replacing NamedCallableArgument's
single-name handling.

The user explicitly selected the resolver/layout foundation as a separate
reviewable increment, without parser or grammar changes:

- Added OverloadArgumentLayout views and resolveCallableLayouts. All layouts
  and callables participate in one exact-before-compatible ranking pass.
- Existing one-layout resolution APIs delegate to that same implementation.
  Their registration, matching, access, and execution policies are unchanged.
- ResolveResult reports the selected callable and zero-based layout index,
  the number of input layouts, and viable callable/layout pairs. Pending
  interpretations remain visible without selecting a layout.
- Equally ranked distinct layouts remain ambiguous even when they reach the
  same callable ID. Candidate IDs remain distinct from layout identities.
- Multi-layout failures identify the layout-level problem rather than
  presenting the first layout's argument count/types as the whole call.
  Supplying no layouts is distinct from one zero-argument layout.
- Added four focused core regressions covering cross-layout ranking/order,
  same-callable ambiguity, pending versus supplied arguments, and missing or
  unmatched layouts. Updated the embedding API contracts.

Validation: all four new cases pass. The 819-case language group retains only
the known catalog diagnostic assertion and the existing unparenthesized-call
grouping regression. The 798-case remaining group retains only its six known
logging/constructor-cleanup assertions. The unchanged Point/inline-callback
and broadcast regressions pass. ALL_BUILD, bindings, tooling, regenerated strict
MkDocs, and whitespace validation pass. No parser, VM, opcode, movement-source,
or registration-policy changes were made in this increment.

The layout resolver is ready for parser integration; it does not itself fix
the preserved unparenthesized-call regression.

##### Expression-syntax graph design: superseded

The graph-first proposal below is historical. The later duplication review
rejected mirroring the complete AST vocabulary for ordinary expressions.
The approved replacement and its current implementation boundary are recorded
under AST simplification below; do not reintroduce this graph as the next step.

**Verified constraints**

- Parser.cpp's expression productions return one owning Expression and advance
  one mutable tokenizer position. Binary, unary, and postfix grouping is
  therefore already committed when argument binding begins.
- Expression objects are not immutable syntax. Resolution can fold owned
  values, register captures and reads, add call dependencies, and allocate
  staging locals. Sharing or cloning those objects across interpretations
  would couple alternatives or duplicate these effects.
- Compiler::inferTypes currently observes type-pointer changes, including
  callback parameters. A layout can settle without changing such a pointer;
  syntax-settlement progress must not be invisible to convergence.
- Inline bodies are registered while parsing. Format placeholders are prepared
  before receiver-requirement analysis and inference. Their literal pointers
  must remain valid across any new syntax stage.
- Tokenization is already complete before expression parsing. In particular,
  `-1` is one signed literal, whereas `- offset` contains an operator.
  The new stage must consume these existing tokens, not reinterpret their text.

**Ownership and representation**

Use a private, expression-local syntax arena, provisionally named
ExpressionSyntaxGraph. Its owner is the complete enclosing expression, not an
individual argument: alternatives can change both an argument boundary and an
operator tree. Nested inline bodies keep their own lexical function and syntax
owners.

| Record | Contents | Ownership rule |
| --- | --- | --- |
| Token cursor | Existing source identity plus physical line/token position | Borrows the existing tokenized source; no new tokenizer |
| Syntax node | Kind, full source span, payload, child node indices | Arena-owned records; no shared mutable typed AST |
| Parse result | Root node index and next cursor | Retains different valid end positions |
| Packed choice | Alternative roots/continuations | Shares identical substructure, not copies of whole trees |
| Binding facts | Known/pending type facts and viable call/layout identities | Separate from syntax; refreshed as inference progresses |
| Chosen expression | Ordinary owning Expression and ArgumentList | Materialized once; normal resolve/emission/evaluation contracts |

Node kinds cover the existing atoms, grouping, unary/binary operators, member
and index access, construction, invocation, and callback syntax. Source
occurrences with equal text or values remain distinct. Share a node only when
its source span, syntactic role, and children agree; otherwise sharing could
incorrectly merge evaluations.

A stable arena payload may own a format literal or a registered inline-body
handle that must exist before inference. This is one payload per source
occurrence, not one typed expression per candidate. Moving an owning pointer
into the selected AST must preserve the prepared literal's address.
An arena-owned typed subtree is never attached to multiple AST parents.
Transfer ownership only to the chosen tree, preserving its source and parent
links and the existing AST's read/capture identity.

The arena retains source/lexical identity, not a VM, Interpreter, or a
long-lived CompilerContext pointer. Use the context supplied by the existing
compilation phase, preserving CompilerOptions, hub initialization, private
scope, and lexical receiver rules.

**One grammar, multiple boundaries**

1. Refactor the existing expression productions to construct syntax records
   before constructing typed AST nodes. Keep their current precedence,
   associativity, postfix handling, type-argument parsing, and delimiter rules;
   do not replace them with a second grammar or a new precedence policy.
2. Read tokens through cursor views over the existing pretokenized storage.
   A cursor-to-source-position conversion is shared with the tokenizer facade
   so source origins and multiline spans cannot drift.
3. Memoize recognition by grammar production, cursor, syntactic role/boundary,
   and lexical owner. Parameter types and candidate registration order are
   not cache keys. Recognize each such subproblem once; inference may revisit
   its type facts without parsing it again.
4. At an eligible contextual callable name, retain the reference and ordinary
   invocation alternatives with their respective continuations. Propagate
   different end positions outward until the enclosing expression boundary is
   known. Choosing the most-consuming inner parse early would recreate the bug.
5. A grouping node preserves explicit parentheses. A parenthesized expression
   cannot later become a bare callback reference. Keep existing ordinary-call
   association outside the contextual fork; do not introduce arbitrary splits
   for every overloaded argument count.
6. Recognize inline `fun`/`then` bodies once using the existing block machinery.
   All layouts refer to the same body/function ID. Preserve root-only `then`,
   closing `end`/`set`, statement-line recovery, and interpreter restrictions.
7. Lexical errors are reported once as today. A failed recognition branch
   retains failure information without publishing candidate-specific errors.
   If no complete interpretation remains, publish a source-positioned
   diagnostic through CompilerContext; never silently accept a shorter prefix.

Unambiguous syntax follows the same grammar and lowers immediately. Do not
keep the current parser as a speculative fallback, rewind and reparse per
signature, or introduce shared_ptr ownership of ordinary Expression objects.

**Binding and inference without a second type checker**

- Resolve stable, unambiguous subtrees through the existing AST path. For
  unresolved associations, obtain only the metadata needed to distinguish
  layouts. Unary and binary type facts reuse
  Compiler::getUnaryOperatorResultType/getBinaryOperatorResultType; no second
  table of operator semantics or speculative constant folding.
- Reuse identifier, member, constructor-template, and access-policy helpers.
  Where an AST resolver mixes lookup with capture/read/storage mutation,
  extract its read-only lookup portion and use it from both paths. Do not copy
  those rules into the syntax arena or run ordinary onResolve once per layout.
  Canonical parameterized-type metadata remains with the existing TypeManager.
- A value-call node uses the existing resolver for its own overloads. The
  expected return type of an outer call must not select a different inner
  overload, bypass an inner ambiguity, or prefer a lower-ranked inner match.
- Build complete argument layouts from surviving syntax, then pass descriptor
  views to resolveCallableLayouts. Maintain a per-call mapping from its
  zero-based input indices back to stable syntax/layout identities. Translate
  returned indices immediately; do not retain them across rebuilt batches.
- Known constraints still apply to partially inferred arguments. In particular,
  a known callback parameter count must not disappear merely because its
  return type is pending. Audit the current rich descriptor's pending handling
  during integration; any extension belongs in the shared matcher, not a
  parallel callback resolver.
- Bind callback parameter types only when their context is uniquely
  established across still-viable interpretations. This may precede selection
  of an outer callable ID or callback return type. Infer returns from the one
  registered body; do not type-check copies under competing parameter types.
  Unsettled contextual expectations remain pending/ambiguous, not guessed.
- Keep binding progress explicit: type changes, narrowed viable choices, and
  newly established parameter context all reschedule dependents. Drain local
  syntax work before declaring an inference pass stable. Add a semantic-progress
  revision alongside the existing type snapshot, advanced only for a durable
  new fact or structural lowering, not for rebuilt batch indices, diagnostic
  repetition, or changed iteration order. Stop only when both are unchanged.
  The existing type-count-only iteration bound cannot simply be reused for
  these new states. Choices may be eliminated only by proven facts; do not
  oscillate between provisional winners. Preserve late void-return defaulting
  and settle any dependencies it unlocks before final diagnostics, without
  defaulting source returns during parsing.
- Commit capture/read/call-dependency/storage effects through the selected
  ordinary AST, not through losing interpretations. Access and void-context
  checks remain post-selection and cannot cause fallback to another overload.
  Metadata queries must not invoke getters, callbacks, constructors, or user
  functions to discover a type.

A small AST bridge can hold a still-unresolved syntax root. Once its structural
interpretation is stable, materialize the normal AST once; ordinary overload
and type resolution can continue there. Preserve the existing identifier/member,
assignment-target, storage-location, and struct-return interfaces rather than
adding another execution engine to the bridge. Emission or evaluation with an
unsettled root must fail explicitly.

Keep all actual inline bodies and format literals visible during Parse and
PrepareFormatStrings. Receiver analysis inspects syntax dependencies and those
registered bodies before inference, even if an expression has not lowered yet.
No new functions may be appended while inference iterates m_functions.

**Worked boundary cases (design traces, not executed tests)**

| Source/context | Interpretations retained | Required result |
| --- | --- | --- |
| Existing `apply 20 increment 20 increment` regression | `[20] [increment 20] [increment]`; reference-first grouping leaves four arguments | Select the complete three-argument layout; never discard the last token |
| `select increment 20`, accepting either `(Step, int)` or `(int)` | `[increment] [20]`; `[increment 20]` | Report ambiguity if both match equally |
| `select answer - offset`, with a zero-argument `answer` and matching value/callback overloads | `[(answer) - offset]`; `[answer] [-offset]` | Share operands, retain distinct binary/unary roles, report a genuine tie |
| `select answer -1` | The existing signed-literal token remains intact | Do not invent a binary subtraction interpretation |
| `select (answer) - offset` | Explicit value grouping | Never reinterpret the parenthesized call as a callback reference |
| Unknown marker followed by `increment 20`, with marker types distinguishing callback-plus-value from a value call | Both complete layouts while the marker is pending | Wait for ordinary source inference; do not force its return during parsing |
| Nested calls, indexers, or constructors containing a contextual name | Shared child results with valid next cursors and enclosing delimiters | Resolve locally with the existing rules; do not swallow outer arguments or closing tokens |
| Inline body containing `this` and a format literal | One body registration and one literal/preparation payload | Preserve lexical capture, source coordinates, options, and phase order |

Preserve accepted unambiguous forms. The already-discussed contextual ambiguity
error is the intentional association-policy change; no new parentheses rule,
call syntax, operator precedence, callback annotations, or registration policy
is proposed.

Packed syntax avoids repeated recognition and copied bodies, but does not make
the number of genuinely distinct layouts linear. Deduplicate identical layouts
and prune proven arity/syntax/type mismatches, not pending facts. Measure nested
cases before claiming acceptable scaling. If the flat layout batch becomes a
problem, discuss extending the shared resolver rather than silently truncating
alternatives or adding an arbitrary language limit.

**Implementation gates after review**

1. **Syntax capture and lowering foundation.** Introduce cursor-backed syntax
   records and refactor the one expression grammar through them, retaining one
   current interpretation. Lower to the existing AST immediately; do not
   enable competing associations yet. Cover source spans, precedence and
   signed literals, postfix/grouping boundaries, callback/format registration
   counts, and lexical receiver/options preservation. Run targeted existing
   language/tooling tests and ALL_BUILD, then stop for review. The known
   grouping regression remains visible at this stage.
2. **Contextual alternatives and binding.** After that review, enable the
   reference/invocation fork, shared continuations, metadata queries, pending
   context/progress tracking, and the layout-resolver adapter. Remove the
   draft NamedCallableArgument mechanism if it is superseded; do not retain
   it as an alternate parser or compatibility shim. Make the four generic
   parser regressions pass and add focused operator-boundary, nested,
   ambiguity, and once-only side-effect cases in existing tests. Verify the
   unchanged movement and broadcast regressions, then stop for review.
3. **Consuming projects.** Complete bindings/grammar freshness and actual
   runtime/package movement validation only after shared parser validation.

These are separate implementation boundaries, not autonomous authorization
for all three increments. The user subsequently approved the syntax-capture
foundation below. Contextual alternatives and binding remain a later reviewed
increment.

##### Syntax capture/lowering foundation: superseded

The historical foundation described here was validated, then removed by the
AST simplification below. It is not the current parsing path.

That foundation captured cursor-backed syntax records and
immediately lowered its one current interpretation into the ordinary owning AST.
Functions, constructors, members, indexers, unary/binary expressions, explicit
groups, and their argument expressions use the same capture path. Statement
callers retain their existing ArgumentList API and lower the captured arguments
through that path as well. There is no second expression grammar or fallback
parse.

ExpressionSyntaxGraph owns source-occurrence records and their child indices.
Grouping remains explicit in syntax but lowers transparently to the existing
expression representation. Each chosen node transfers into one AST owner;
attempting to lower it again raises an internal error instead of sharing or
copying mutable expression state. The graph borrows the tokenizer only during
capture/lowering; this increment does not retain unresolved syntax past parsing.

Tokenizer cursors refer to the existing pretokenized physical lines. Source
origins and exact token end columns map those cursors to source spans without
re-tokenizing numeric literals or format content. Lowering records exclusive
expression end spans while retaining the existing diagnostic anchors and
line-navigation behavior.

Inline callback bodies still register once during parsing. Syntax retains their
existing argument metadata/handles, not per-candidate body copies. Format
literals keep their object addresses while ownership transfers into the AST,
so the existing preparation queue, lexical receiver analysis, hub-initializer
rules, and CompilerOptions propagation are preserved.

Four new focused tests pass:

- Capture and lower explicit grouping, precedence, signed literal tokens, a
  nondefault source origin, and an unconsumed closing delimiter. Check the
  resulting value and reject a second AST owner.
- Capture and lower nested native calls without executing them, then verify
  once-only right-to-left argument evaluation through the interpreter.
- Register two inline callbacks and their compound format placeholders exactly
  once before resolution, then execute hub and lexical-receiver forms with
  assertions disabled.
- Keep saved cursor ranges correct across skipped lines, comments, end of
  source, and tokenizer reset.

Validation: ALL_BUILD, bindings, and tooling pass. The 819-case language group
retains only the known catalog diagnostic assertion and the preserved generic
unparenthesized-call regression. The 802-case remaining group retains only its
six known logging/constructor-cleanup assertions. All four new tests and the
unchanged Point/inline-callback and broadcast regressions pass. These include
unit-level execution checks, not manual gameplay or packaged-project validation.

No alternative grouping, memoized branch recognition, new overload policy,
type-inference progress model, VM instruction, or movement-source change is
enabled in this foundation. The known grouping regression remains visible.
No language-guide update is needed for an implementation-only refactoring.

The later review found that capturing every ordinary expression into a parallel
record vocabulary and immediately converting it back did not justify the
duplication. The AST already supports unresolved types. Different grouping
choices, not type deferral alone, are the missing capability.

##### AST simplification: graph removal implemented; review pending

The user approved replacing the mirrored syntax layer with direct ordinary AST
construction and a small temporary representation only for genuine grouping
choices. Work proceeds in reviewable slices. The first slice removes the
redundant representation without introducing another scaffold or changing
current language behavior:

- Removed ExpressionSyntaxGraph, its mirrored expression/argument records,
  public capture entry point, universal lowering pass, and build-list entry.
- The same expression grammar constructs the existing Expression and Argument
  classes directly. No second expression grammar or type checker is added.
- Removed the graph friendship from Expression. Format literals are constructed
  under their normal AST parent and retain their addresses in the existing
  preparation queue; no reparenting workaround is needed.
- Retained tokenizer cursors and exact token end positions. A small shared
  finalization function records source end spans on the existing AstNode.
- Retained deferred inline-callback binding and the existing shared resolver.
  NamedCallableArgument remains live for its current contextual behavior; it
  is not renamed, wrapped, or kept as a compatibility shim. Remove it only when
  localized grouping choices actually produce its existing expression/callback
  argument alternatives directly.
- Adapted the focused parser tests to verify observable AST behavior rather
  than the deleted graph's private representation. Their grouping, signed
  literal, source span, evaluation-order, callback registration, format
  preparation, lexical receiver, hub initializer, and assertion-option checks
  remain covered.

Validation: the 819-case language group retains only its known catalog
diagnostic assertion and the existing generic unparenthesized-call grouping
regression. The 802-case remaining group retains only its six known
logging/constructor-cleanup assertions. The adapted parser cases, Point/inline
callback regression, and broadcast regression pass. ALL_BUILD, bindings,
tooling, and whitespace validation pass.

Stop for review after this slice. The next slice adds actual grouping choices
only where competing interpretations exist, covering the whole enclosing
expression when operator association changes. Own unambiguous AST subtrees
once, reference them from alternative layouts, select using the existing shared
resolver, and materialize only the selected call/operator connections. Do not
recreate the full syntax graph, share mutable AST ownership, resolve competing
AST copies, reparse per candidate, or introduce a second type checker.

That next slice must fix the preserved unparenthesized-call regression and
cover genuine ambiguity, operator boundaries, and once-only side effects
without changing consuming sources. This graph-removal slice does not claim
that the grouping feature is implemented. No movement source, VM/opcode,
registration policy, or public language behavior is changed here.

##### Callback parameter-context agreement: implemented; review pending

The localized-choice work starts with a shared binding prerequisite rather
than another AST or syntax representation. When the existing resolver cannot
yet select an overload, ArgumentList uses its viable matches to find callback
parameter types that agree across every remaining expectation at that argument
position. Unknown or differing parameter types do not provide a context.

InlineCallbackArgument can bind those parameter types without assigning its
full delegate type or creating a bound callback argument. Its one registered
body then participates in ordinary inference; its inferred return type can
distinguish delegate signatures on a later pass. Final parameter binding reuses
the same parameter-population routine after the existing resolver selects a
callable. Ordinary arguments and named callback functions need no contextual
parameter population.

The context-agreement check does not rank overloads, choose an expected return
type, or relax registration rules. It consumes the shared resolver's result.
Callback parameter types already participate in the compiler's convergence
snapshot, so no additional inference engine or progress state is introduced.
The language guide now describes this method/constructor callback behavior.

Focused regressions cover:

- Methods and constructors on classes and structs whose delegate parameter
  signatures agree on input types but require different return types. The
  callback body determines the matching signature and execution returns the
  expected result in either declaration order.
- Conflicting callback input types remaining ambiguous and unbound rather than
  taking the first declaration's types.
- Exactly one registered function per inline callback occurrence.

Both new cases pass. The 821-case language group retains only its known catalog
diagnostic assertion and the preserved generic unparenthesized-call regression.
The 802-case remaining group retains only its six known logging/constructor-
cleanup assertions. Point/inline-callback and broadcast regressions remain
passing. ALL_BUILD, bindings, tooling, regenerated strict MkDocs, and whitespace
validation pass.

Stop for review after validation of this prerequisite. Actual token-boundary
grouping choices are still the following slice: own ordinary AST subtrees once,
represent only genuine alternative connections, select through the existing
layout resolver, and make the preserved grouping regression pass without source
workarounds. This increment does not change parsing, recreate the graph, or
claim that the grouping migration is complete.

##### Trailing callbacks and overload ambiguity: historical inventory

The user clarified that a call or parameter expression is not implicitly a
closure. A callback argument must use an existing callable, an explicit `fun`,
or a `then` continuation. For example, a literal `1` cannot satisfy the second
callback in `receiver.pick increment 1`.

Callbacks must form a contiguous suffix of a callable's parameters. The user
also chose avoiding overload sets with potentially ambiguous callback tails,
using different callable names instead of callback-tail precedence or general
argument-grouping alternatives.

The current ArgumentChoices draft is paused and is not the desired direction.
This inventory step does not change code or enable new restrictions. Cleanup
and API changes are to be handled as individual reviewable cases.

Existing registration behavior:

- Free functions and hub functions already reject callback-, predicate-, and
  event-dependent overload shapes through Runtime::canOverloadCallable.
- Native members already reject a second same-owner member registration under
  the same name. Their cross-owner parser signatures must also agree on count
  and parameter shapes.
- Source methods and constructors currently reject exact duplicate parameter
  signatures but permit different callback positions and signatures. This is
  the broader policy that admitted the problematic member overloads.

Concrete cases:

| Case | Current shape | Individual action to discuss |
| --- | --- | --- |
| game.Entity.moveTo | Coordinate and Point forms, each with and without EntityArrival | Separate callback-taking forms from value-only forms, provisionally `moveToThen` versus `moveTo`; decide whether the two callback-taking forms may share their identical terminal callback signature |
| Generated delegate invoke APIs | `Delegate.invoke callback argument...` | These are not overloaded, but put value parameters after a callback. Decide whether to reorder arguments before the callable or classify the callable as an invocation receiver before enforcing a global suffix rule |
| game.Scene.createEntity/createTextEntity | Initializer callback precedes coordinates/layer/text | Reorder value inputs before the initializer callback; update native extraction and directly dependent bindings/callers together |
| game.Scene.createEntityThen | Initializer callback, coordinates/layer, completion callback | Move both callbacks into the final contiguous block |
| Source method/constructor test fixtures | Same prefix with different callback input/return signatures; callback/value mixed signatures | Convert prohibited cases to declaration-validation coverage, rather than retaining general grouping or speculative callback inference to support them |

Production source review found the callback-taking overload set in
modules/nomad-game/scripts/entity.nomad. The other bundled Nomad source
declarations do not contain a callback-overload set. PhysicsWorld.forEachCollision
has a single handler parameter.

Existing independently named callbacks already follow the desired pattern:
game.createScene, game.createSceneThen (two trailing callbacks),
game.createSceneByNameThen, music.playThen, Audio.playOnceThen, window event
registrations, and scene update callbacks. The selection predicates each have
one predicate parameter; they do not require general callback/value grouping.
No ordering or naming change is proposed for those valid APIs in this inventory.

The artificial `pick/select` fixtures with a callback followed by a value
directly violate the new ordering requirement. They are not evidence of a
callback-language feature that should be supported.

Proposed overload invariant for review: callback-taking overloads should agree
on the presence, count, and types of their terminal callback block. Ordinary
value prefixes can use the existing overload rules. Mixing callback-free and
callback-taking signatures or different callback tails would require distinct
names. This is not implemented or assumed approved merely because the trailing
parameter-order rule was approved.

Constructors cannot simply acquire different `init` names. Conflicting callback
constructor cases need an agreed uniform tail, or ordinary separately named
factory methods, not new constructor syntax.

Recommended first case: settle the Entity movement names and callback-tail
invariant, then remove the latest general grouping machinery against that
concrete API. Handle delegate invocation and Scene creator ordering separately
before enabling blanket registration enforcement. Keep the existing source
movement implementation, arrival ownership, context adapters, evaluation order,
and once-only callback registration unchanged.

No tests were rerun for this read-only inventory. The existing WIP remains
unvalidated; its latest test build stopped on the new source-argument test's
NomadStringObject-to-NomadString assignment, not a production runtime result.

After the shared parser is validated, the following increment completes public
movement validation: retain all four
methods, validate typed/lexical receivers and once-only broadcasts, regenerate
and check bindings/grammar, and run the actual runtime/package consumers.

##### Entity callback split and trailing signatures: current approved increment

The earlier general-grouping and return-dependent callback-overload drafts are
superseded by the agreed trailing-callback rule.

Approved API:

- `moveTo x y speed` and `moveTo destination speed` remain callback-free.
- `moveToThen x y speed callback` and `moveToThen destination speed callback`
  share the same terminal `game.EntityCallback` signature.
- `game.EntityCallback` replaces `game.EntityArrival` without a compatibility
  alias. Existing speed, movement, arrival, capture-retention, and context
  behavior remain unchanged.
- Native C++ `Entity::moveTo` still accepts its optional `ClosureRef` and
  forwards through the generated `invokeMoveToThen` binding.

Source declarations require callbacks to form a contiguous suffix. Same-owner
source method and constructor overloads must agree on the presence, count,
types, and order of that suffix; ordinary value prefixes may differ. Named
callbacks do not bind supplied arguments or imply currying.

ArgumentChoices, AST extraction/grouping APIs, incomplete-call parsing, and the
layout resolver/result metadata have been removed. Ordinary AST construction
and the shared callable resolver remain. Callback parameter binding is retained
for inferred receivers and pending value types; callback bodies are registered
once, and hidden captures do not count as declared parameters.

The build-blocking misplaced tests have been moved to namespace scope. Older
fixtures using prohibited signatures now use the agreed source declarations:
callback-last free functions, uniform constructor tails, and shared callback
signatures with different ordinary value prefixes.

The foreign binding fixture now uses a single delegate-holder constructor;
default construction passes an explicit unbound delegate, preserving the null
stored value. Its callback-taking foreign method also puts the value input
before the callback. Native binders, generated wrappers, and consuming C++ tests
were updated together.

Validation complete:

- ALL_BUILD passes.
- The 827-case language group passes the changed cases and retains only its
  known catalog diagnostic assertion. The 802-case remaining group retains only
  its six known logging/constructor-cleanup assertions; movement, callback
  retention, typed/lexical receiver, and broadcast regressions pass.
- Binding and tooling CTests, compiler exports, headless module/runtime
  integration, and package integration pass.
- Game and foreign-fixture bindings are current. The editor grammar is
  regenerated and matches a second generation byte-for-byte.
- Regenerated documentation staging and strict MkDocs validation pass.

No manual gameplay validation was performed. Stop for review after this
increment; the seven known baseline assertions remain out of scope.

Next, after this increment is validated and reviewed: discuss generated delegate
invocation ordering, then Scene creator callback ordering. These existing native
APIs are deliberately unchanged. Global native registration enforcement must
wait until those individual cases are resolved.

##### Callback argument boundaries: implemented and validated

The invocation-order review exposed a distinction between creating or reading
a closure value and executing its body. Passing a named callable, `fun`, or
`then` creates a closure; it does not execute the callback body. Dotted access
and explicitly parenthesized expressions may evaluate to a compatible closure.

The user approved these callback argument forms:

- `fun ... end` and `then` continuations.
- A bare callable name, without supplied arguments.
- A dotted identifier that resolves through ordinary variable, property, or
  method-call lookup to a closure of the required type.
- An expression enclosed in parentheses whose result has the required delegate
  type, including a call that returns a delegate.

For example, `entity.moveToThen x y speed (getDelegate a b c)` can pass the
returned delegate. In `entity.moveToThen x y speed getDelegate a b c`,
`getDelegate` is a bare callback name; `a`, `b`, and `c` belong to the outer
call. Ordinary overload lookup must reject that argument list. Do not add a
special missing-parentheses check, implicitly bind those arguments into a
closure, or resurrect alternative AST groupings.

The user separately chose bare-callback priority when an overload position may
take either a value or a callback. In that position, `apply 20 increment 20
increment` is rejected through ordinary overload lookup; `apply 20 (increment
20) increment` preserves the nested value call. This is an intentional syntax
change, not a workaround for a still-supported grouping regression.

The shared parser now owns ordinary argument nodes directly. Named callable
arguments retain only their name and bound callback, without a value-call
alternative. Dotted members and parenthesized expressions reuse the existing
postfix/expression parser. The callback-tail token/bracket scanner is removed.
Complete call expressions retain surplus arguments for the existing resolver,
including single-signature free functions. Nested value calls, indexers, and
expanded notification arguments keep their ordinary argument boundaries.
Continuation body endings and stored-field fallback remain unchanged.

Focused regressions cover accepted dotted variables/properties/method calls and
parenthesized factories, once-only factory and callback execution, normal
five-argument overload failures in method/constructor/free/hub calls, invalid
delegate result types, bare parameterless factory names, and nested calls in
ordinary value positions. Existing overlap fixtures use the approved explicit
value-call boundary. Constructor-arity diagnostics now come from ordinary
overload lookup; argument-resolution errors retain their original diagnostic
instead of gaining a duplicate arity error.

Validation complete:

- ALL_BUILD, bindings, tooling, compiler exports, headless module/runtime
  integration, and regenerated strict MkDocs checks pass.
- The 831-case language group retains only its known catalog diagnostic
  assertion. The 802-case remaining group retains only its six known
  logging/constructor-cleanup assertions. All changed callback, argument,
  continuation, field-fallback, and movement cases pass.
- Existing generated binding outputs remain current; no wrapper signature or
  delegate invocation-order change was made.

No manual gameplay validation was performed.
Stop for review before changing delegate invocation order.

##### Delegate invocation order: implemented and validated

The user separately approved callback-last namespace invocation:
`Delegate.invoke arguments... callback`. Parameterless invocation is unchanged.
The generated C++ `callback.invoke(machine, arguments...)` interface remains
unchanged; its shared wrapper assembles the declared arguments before the target.
The former source/low-level-host order is removed without a compatibility alias.

The existing native invocation bridge remains the only execution path. It
locates the target after the full physical width of the declared inputs, using
their current parameter stack widths rather than a logical argument count or
a registration-time struct-size snapshot. The existing InterpreterCallFrame
copies arguments from offset zero. Capture ownership, borrowed scalar-result
transfer, struct destinations, empty values, nested reentry, and failure cleanup
remain unchanged. No new syntax, parser special case, VM instruction, or retained
execution context was introduced.

Generated delegate contracts use the same target-last ordering, and primitive/
enum argument metadata starts at parameter zero. Game, foreign-fixture, and
wrapper-fixture outputs were regenerated; retained log bindings are unchanged.
Dependent source and low-level host calls use the new order.

Focused regressions cover named/`fun`/`then` targets, ordinary right-to-left
factory/value evaluation and once-only callback execution, rejection of the old
order, and recursive delegates whose target and input have the same type.
The recursive cases check actual invocation identity in source, low-level host
calls, and generated C++ wrappers, rather than relying on successful compilation.
Existing scalar/string/struct/empty/higher-order and failure-cleanup cases remain
part of validation.

Validation complete:

- ALL_BUILD, bindings, tooling, compiler exports, the LSP process test, and
  headless module/runtime integration pass.
- The 834-case language group retains only its known catalog diagnostic
  assertion. The 802-case remaining group retains only its six known
  logging/constructor-cleanup assertions. All new invocation and existing
  scalar/string/struct/empty/higher-order, capture, reentry, and cleanup cases
  pass.
- Retained bindings are current. The editor grammar is regenerated and matches
  a second generation byte-for-byte. Refreshed strict MkDocs validation passes.

No manual gameplay validation was performed. Stop for review after this
increment. Scene creator ordering and global native registration enforcement
remain separate, unapproved changes.

Next: review moving Scene creator value inputs before their initializer and
completion callbacks; then enable global native suffix enforcement once all
known ordering violations have been resolved.

##### Scene creation callback order: implemented and validated

The user approved reordering the three exposed Scene methods:

- `createEntity x y layer initializer`
- `createEntityThen x y layer initializer onCreated`
- `createTextEntity x y layer text initializer`

Names and void results remain unchanged. The initializer-first signatures are
removed without aliases. By-name methods already have trailing callbacks and
retain their existing arguments. Metadata gives the two `createEntityThen`
callbacks distinct names, `initializer` and `onCreated`.

Only the native registration metadata and argument extraction changed.
Game::addEntityToScene and the creation queue are unchanged: retain the closures
at the request site, construct the entity, invoke its initializer in the new
scene/entity context, then invoke its completion. Capture ownership, deferred
execution, failure propagation, text, coordinates, and layers are preserved.
There is no new Scene wrapper, Nomad class migration, or execution path.

Dependent unit, runtime-integration, and packaged-smoke scripts use the new
order. Existing tests retain named and inline initializers, text, scene-target
identity, and delayed captures. A focused regression verifies completion and
initializer factories before layer/Y/X inputs, no callback execution while
queuing, initializer-before-completion execution, distinct layer extraction,
and a final `then` completion.

Validation complete:

- ALL_BUILD, bindings, tooling, compiler exports, headless module/runtime
  integration, and packaged graphical smoke pass.
- The 803-case remaining group passes the changed Scene cases and retains only
  its six known logging/constructor-cleanup assertions.
- Existing retained bindings are current; no generated Scene wrapper was added.
  The editor grammar was regenerated and matches a second generation
  byte-for-byte. Refreshed strict MkDocs validation passes.

The full language suite and manual gameplay validation were not rerun for this
native API increment. Stop for review.

Next: review global native callback-suffix enforcement using the existing
signature validator. Do not silently extend this increment to registration
policy changes or native Game helper signatures.

##### Native callback-suffix enforcement: implemented and validated

The user approved applying the existing callback-order rule to all Runtime
native function/hub-function, class/struct method, and constructor registration
paths, including declaration-only registrations. Native constructor overloads
also use the existing identical-tail rule, matching source constructors.

Known invalid signatures are rejected with the existing logged error and
invalid-ID contract before publication. Function signatures using compiler-owned
deferred types are checked after their types resolve. Batch validation checks
all pending signatures before any are marked complete; explicit
NativeFunction::completeSignatureResolution also enforces callback order before
making an individual function callable.

The existing validators are reused without a second signature algorithm.
Constructor tails compare presence, count, and types in order; ordinary value
prefixes may differ. Free/hub and native method overload restrictions are
unchanged. Predicates and expanded notification syntax are unchanged. There
is no registration seal, VM guard, special opcode, or native Game helper
signature change.

Focused regressions cover invalid first/interleaved callbacks across immediate
and declaration-only registrations, no publication on rejection, valid multiple
trailing callbacks, class/struct constructor-tail consistency, deferred failures
in executable and analysis compilation, batch completion atomicity, explicit
completion rejection, and a deferred parameter following a known callback that
resolves to another callback rather than being rejected prematurely.

Validation complete:

- ALL_BUILD, bindings, tooling, compiler exports, the LSP process test,
  headless module/runtime integration, packaged graphical smoke, and refreshed
  strict MkDocs checks pass.
- The 839-case language group passes the changed cases and retains only its
  known catalog assertion. The 803-case remaining group retains only its six
  known logging/constructor-cleanup assertions.
- Existing generated bindings remain current. No exported signatures, wrapper
  interfaces, or grammar entries changed in this enforcement increment.

No manual gameplay validation was performed.

Stop for review after validation. The callback parsing, invocation, Scene
ordering, and native registration prerequisites are then complete. Next return
to the remaining dynamic-API/member migration inventory and agree on the next
source-owned conversion; do not expand this increment into Scene state,
camera/events, Entity/context migration, or the deferred lifecycle fixes.

##### Compiler-layer validation utilities: implemented and validated

The user requested that language-validation rules and diagnostic wording not
belong to Runtime. The approved first increment relocates the stateless helpers
without changing semantics:

- `validateCallbackParameterOrder` and
  `validateCallbackOverload` are free functions declared in
  include/nomad/compiler/CallableValidation.hpp and implemented in the matching
  compiler source file.
- `describeResolveFailure` is a free function in the existing CompilerDiagnostic
  header/source pair.
- The three former Runtime methods are removed without forwarding shims.
  Compiler, native registration/completion, adapters, engine/system, and test
  callers use the shared functions directly.

Validation timing, callback restrictions, constructor-tail matching, diagnostic
wording, structured resolution results, and completion state are unchanged.
The shared helpers require neither Runtime state nor an active Compiler.
FunctionResolution.hpp now includes the CallableId declaration it uses; the
formatter's standalone include exposed that missing dependency during compilation.

Existing callback, overload, diagnostic, native/deferred, binding, and game tests
cover the relocation. The 839-case language group retains only its known catalog
assertion; the 803-case remaining group retains only its six known logging/
constructor-cleanup assertions. ALL_BUILD, bindings, tooling, compiler exports,
the LSP process test, headless module/runtime integration, and refreshed strict
MkDocs checks pass. Existing generated binding outputs remain current.
No manual gameplay validation was performed.

Stop for review after this increment. Next move the catalog-dependent
overload/parser-shape policy out of Runtime, then separate compiler-phase
validation orchestration from registration/completion state. Runtime catalog
storage, IDs, lookup, and matching remain unchanged; contextual registration
errors and these remaining policy methods are not claimed relocated by this
first slice.

##### Compiler subnamespace removal: implemented and validated

The user explicitly requested removing the compiler subnamespace, including
the earlier AccessPolicy functions. Access-policy and callback-validation
declarations and definitions now use the parent `nomad` namespace directly.
Compiler, registration, LSP, binding-generation, and documentation callers use
the same functions without namespace aliases. Public host API references are
updated. The compiler directory remains unchanged.

A workspace search finds no remaining subnamespace declarations or qualified
calls. Validation and visibility behavior are unchanged. The 839-case language
group retains only its known catalog assertion; bindings and tooling pass.
ALL_BUILD, compiler exports, the LSP process test, headless module/runtime
integration, and refreshed strict MkDocs checks pass. The remaining-unit suite
and manual gameplay validation were not rerun for this namespace-only change.

This increment preserves the earlier worktree changes. Catalog-dependent policy
relocation and deferred-validation orchestration remain separate future work.

##### Catalog-dependent callable validation: implemented and validated

The next approved increment moves `canOverloadCallable`,
`validateFunctionOverload`, and `canRegisterMemberSignature` into the existing
CallableValidation header/source pair. They remain ordinary free functions in
`nomad`, borrowing a const Runtime through its existing catalog queries.
The shared parameter-type comparison moves alongside them rather than being
duplicated. The former Runtime methods are removed without forwarding shims.

Native registration, deferred signature validation, source overload checking,
member-template registration, and native member cataloging use the same rules.
Function lookup keys, excluded callable IDs, registration order, parameter
shapes, exact signature comparisons, rejection wording, and validation timing
are preserved. Runtime still owns catalog storage, IDs, publication, completion,
and structured resolution; no new catalog API or registration state is added.

Focused additions to existing tests exercise the const catalog-backed free
functions, excluded-ID handling, invalid function IDs, and member preflight
without template publication. Existing source/private overload, native/deferred,
template, binding, and runtime coverage remains applicable.

ALL_BUILD, bindings, tooling, compiler exports, the LSP process test, headless
module/runtime integration, and refreshed strict MkDocs checks pass. The
839-case language group retains only its known catalog assertion; the 803-case
remaining group retains only its six known logging/constructor-cleanup
assertions. The changed cases pass. No manual gameplay validation was performed.
No Nomad callable signatures or generated binding/grammar entries changed.

Stop for review after validation. Next separate compiler-phase deferred
validation orchestration from registration/completion state; do not expand this
increment into that orchestration or the remaining dynamic-API migration.

##### Deferred native signature orchestration: implemented and validated

The next approved increment removes the mixed Runtime native-function signature
validation/completion method. The existing CallableValidation header/source pair
now exposes `completeNativeFunctionSignatures(Runtime&)` in `nomad`; its name
makes the existing completion side effect explicit. Compiler deferred-type
resolution and explicit host callers use this same operation without creating
another Compiler or a second validation algorithm.

The compiler utility enumerates native functions through existing Runtime
catalog IDs, checks every pending signature's canonical types, then validates
callback ordering and overload sets before completing any pending signature.
The existing NativeFunction state transition remains responsible for individual
completion. Runtime retains catalog storage, IDs, registration, and mutable
descriptor lookup. Diagnostic wording, phase ordering, declaration publication,
binding readiness, and executable/analysis compilation behavior are unchanged.
Native-property completion and implementation-binding checks are unchanged.
There is no Runtime forwarding shim, new completion state, or registration seal.

Focused host regressions verify that a later unresolved signature leaves an
earlier ready signature uncallable, that source functions are skipped during
native enumeration, that successful completion runs no callbacks, and that
completed functions execute normally. Existing overload-conflict coverage also
exercises explicit batch completion after compiler validation fails.

ALL_BUILD, bindings, the new host regression, compiler exports, and refreshed
strict MkDocs checks pass. The 840-case language group retains only its known
catalog assertion. Compiler-export completion was confirmed in the current
CTest log after the test tool disconnected.

The resumed LSP process and headless module/runtime checks pass. The interrupted
LSP run left its generated fixture directory behind; removing only that inspected
fixture allowed the fresh-directory test to run unchanged. The remaining-unit
and tooling groups and manual gameplay validation were not rerun for this
targeted orchestration change.
No Nomad callable signatures or generated binding/grammar entries changed.

Stop for review after validation. Next return to the remaining dynamic-API/member
migration inventory and agree on the next source-owned conversion; do not begin
Scene state/camera/events, Entity/context migration, or lifecycle cleanup here.

##### Remaining migration inventory: reviewed; next conversion proposed

This current snapshot supersedes the initial inventory above. The compiler
utility separation does not retire the dynamic-variable registry: real game
registrations and context consumers still use it.

| Family | Current remaining boundary |
| --- | --- |
| Entity | [entity.nomad](../../modules/nomad-game/scripts/entity.nomad) owns name, filter values, body configuration, sprite-anchor coordinates, animation identity/controls, requests/completion storage and numeric advancement, presentation, pause, geometry/vector, movement, and arrival state. Sprite/Animation metadata is source-owned behind the native selection/render bridge. Identity, layer, native body/texture resources, animation catalog/cache lookup, text state, and other callback registrations remain native. |
| Scene | There is no source Scene declaration yet. Camera, name, tilemap dimensions, tint/z, events, and scheduling remain on the native Scene or ambient `scene.*` APIs. |
| Context and selection | `scene.`, `this.`, and `other.` contexts remain registered. Custom storage and persistence are separate from declared fields. Other-entity reads use the first selection; writes and methods broadcast. Selection APIs and legacy entity functions remain. |
| Game services | Master/audio/music settings, game metadata/clear color, and persisted debug settings still use dynamic getters/setters. Live audio state, setter effects, and debug persistence must not become snapshots. |

The next proposed source-owned slice is Entity naming alone:

- Store the name in the existing source Entity, with generated bindings reading
  and writing that same storage. Do not add another state object or name cache.
- Preserve the `<entity{id}>` default, subsequent naming, by-name selection,
  animation-name fallback, diagnostics, and debugger display.
- Keep ID allocation, layer membership, Scene ownership, removal, resources, and
  other callbacks unchanged. Existing engine and legacy name consumers must use
  the same source value; context-prefix retirement remains separate.
- Before implementation, review how the source constructor receives its default
  name and the C++ string-borrowing contract: `Entity::getName()` currently returns
  `const NomadString&`.

No engine API or behavior changes are implemented by this inventory review.
Stop for scope approval before the naming conversion or a different family.

##### Source Entity naming: implemented and validated

The user approved passing the native ID to the private source constructor solely
for default-name formatting and returning C++ names as owning values rather
than retaining a native cache.

Entity now owns its name in the existing source class. Its private constructor
takes `id:int x:float y:float` and formats `<entity{id}>` using the ordinary format
string expression. EntityObject resolves that signature and supplies the existing
native ID; no source ID field or second allocation path is added.
Formatting follows geometry construction, matching the former native order and
avoiding an additional name allocation when geometry construction fails.

The native name member and formatting are removed. Native setters/getters,
selection and lookup, animation fallback, diagnostics, and debugger display use
the source value through existing generated bindings. C++ `Entity::getName`
returns `NomadString` by value. Existing legacy name entry points still forward
to the same storage; no new alias, compiler rule, VM instruction, or setter
restriction is introduced. IDs, layers, Scene/removal ownership, resources,
other callbacks, and native function-name metadata are unchanged.
Scene factories still replace the constructor default with the initializer's
qualified function name before invocation; the real runtime fixture verifies
that existing naming contract, subsequent renaming, and by-name selection.

Focused coverage verifies per-ID defaults, altered source-constructor formatting,
plain source storage, typed/native/generated/legacy aliases, by-name selection,
broadcast writes, owning snapshots after rename/removal, and name-field cleanup.
Private-constructor call fixtures use the reviewed ID input. The removal test
tracks the surviving second entity's owned strings rather than assuming it has
no strings.

ALL_BUILD, bindings, tooling, compiler exports, the LSP process test, headless
module/runtime integration, packaged graphical smoke, and refreshed strict
MkDocs checks pass. The 804-case remaining-unit group passes the changed cases
and retains only its six known logging/constructor-cleanup assertions, with
unchanged constructor-failure counts. Generated game bindings are current, and
regenerated grammar output matches a second generation byte-for-byte.
The full language group and manual gameplay validation were not rerun for this
source-state slice. No compiler, VM, ID, layer, or removal changes were made.

Stop for review after validation. Next review the Entity body/filter
configuration boundary for source-owned state, preserving native physics
invalidation and resource lifetime. Do not combine that review with layer,
Scene, selection, or parent/removal migration.

##### Source Entity filter values: implemented and validated

Review confirmed that the existing mask setters only store values; they do not
invalidate or rebuild a body. The user approved preserving that behavior and
moving only `mask`, `collisionMask`, and `sensorMask` into ordinary source integer
fields, each initially zero.

Native mask members are removed. Native setters/getters, generated bindings,
typed source references, legacy context access, and body generation share the
source values. Body generation preserves category/filter bit patterns and skips
solid or sensor shapes whose corresponding filter mask is zero. No computed
property, automatic invalidation, new restrictions, compiler/VM behavior, or
parallel state store is introduced.

Body shape/type/dimensions, invalidation flags, resource creation/destruction,
layer changes, Scene/selection/removal contracts, and other callbacks stay native
and unchanged. This is filter storage only, not a body-resource or lifecycle
cutover.

Focused regressions cover typed/native/generated/legacy sharing, independent
instances, plain source storage, negative values, broadcast writes and first-
selected reads. Actual Box2D tests verify solid/sensor filter output, no body
rebuild on mask changes, application after explicit invalidation, retained-body
invalidation, negative bit patterns, and zero-filter shape omission. The existing
runtime fixture also checks shared defaults and writes through real game startup.

ALL_BUILD, bindings, tooling, compiler exports, the LSP process test, headless
module/runtime integration, packaged graphical smoke, and refreshed strict
MkDocs checks pass. The 806-case remaining-unit group passes the changed cases
and retains only its six known logging/constructor-cleanup assertions, with
unchanged cleanup counts. Generated game bindings are current; regenerated
grammar output matches a second generation byte-for-byte.
The full language group and manual gameplay validation were not rerun for this
filter-storage slice.

Stop for review after validation. Next review the remaining body shape/type/
dimensions and invalidation boundary before source-owned configuration methods.
Reuse the existing PhysicsBody resource API; do not introduce another resource
class or combine the next slice with layer/Scene/parent/removal migration.

##### Source Entity body configuration: implemented and validated

The user approved source-owned body shape/type/dimensions and the rebuild flag,
ordinary configuration methods and read-only body properties, and a source
BodyShape enum alongside the existing body enum. BodyShape preserves the native
None/Rectangle/Circle values 1/2/3.

The existing source Entity now owns configuration defaults and implements
setNoBody, setCircleBody, and setRectangleBody. Native setters forward through
generated methods; native getters, hit testing, bounding boxes, and resource
generation read the same source properties. The native copies of the migrated
state are removed. Invalidation is stored in the source flag while the native
engine retains PhysicsBody creation/destruction and synchronization.

Selecting None again remains a no-op; circle and rectangle requests always
invalidate, even with identical values. Unused dimensions/type are retained.
Dimension validation still occurs only when the native shape is built; zero
circle radius remains valid. Failed builds leave the source rebuild request
pending. Mask writes still do not invalidate bodies. Native geometry formulas,
layer changes, scene/selection/removal ownership, and other callbacks are unchanged.

The explicit standalone Entity fixture now loads body.nomad with entity.nomad,
using the same existing source-root loader. Tests needing an absent or
incompatible body enum construct a Game before loading Entity declarations.
The modified-source fixture identifies the Entity source by name rather than
assuming it is the only source. No automatic Runtime source loading, compiler/
VM behavior, resource class, or second state store is introduced.

Focused coverage exercises source/native/generated/legacy configuration,
independent receivers, plain source storage, read-only properties, cached
dimensions, None no-ops, repeated requests, native replacement/destruction,
delayed validation, zero-radius acceptance, and failed-build retry state.
The real runtime fixture verifies legacy shape values and configuration changes.

ALL_BUILD, bindings, tooling, compiler exports, the LSP process test, headless
module/runtime integration, packaged graphical smoke, and refreshed strict
MkDocs checks pass. The 808-case remaining-unit group passes the changed cases
and retains only its six known logging/constructor-cleanup assertions, with
unchanged cleanup counts. Generated game bindings are current, and regenerated
grammar output matches a second generation byte-for-byte.
The full language group and manual gameplay validation were not rerun for this
source-configuration slice. No Runtime/Compiler/VM or resource-ownership changes
were made.

Stop for review after validation. Next review the smallest sprite/animation
state slice, preserving native resource lookup, playback/callback timing, and
removal semantics. Keep parent/Scene/layer ownership and remaining context/
selection migration separate.

##### Source Entity sprite anchors: implemented and validated

Review selected an anchor-only slice rather than changing native sprite lookup
or animation state. The user approved two source float fields, initially zero,
ordinary coordinate/Point setSpriteAnchor overloads, and an owning C++ PointF
snapshot return. Scalar storage avoids an additional Point construction per
Entity.

The native sprite-anchor member is removed. Native setters/getters, generated
bindings, typed source references, rendering, and legacy anchor/centering/
repositioning entry points share the source coordinates. Anchor changes preserve
position, movement destination, unclamped values, and sprite/animation identity.
Rendering still subtracts the offsets. Native lookup, resources, playback,
callbacks, physics, layer/Scene/selection/removal contracts are unchanged.
Existing centering/repositioning code remains on its native path in this slice.
There is no new compiler/VM behavior, resource API, alias, or state cache.

Focused tests cover source/native/generated/legacy sharing across caller VMs,
independent receivers, broadcast writes, source overloads without a Game,
Point input-copy semantics, owning snapshots after changes, unchanged entity
coordinates/destinations, centering, and retained native sprite identity.
The runtime fixture checks shared defaults and anchor updates during real startup.

ALL_BUILD, bindings, tooling, compiler exports, the LSP process test, headless
module/runtime integration, packaged graphical smoke, and refreshed strict
MkDocs checks pass. The 809-case remaining-unit group passes the changed cases
and retains only its six known logging/constructor-cleanup assertions, with
unchanged cleanup counts. Generated game bindings are current, and regenerated
grammar output matches a second generation byte-for-byte.
The full language group and manual gameplay validation were not rerun for this
anchor-only slice. Entity construction still uses one Rectangle and three Points.

Stop for review after validation. Next review animation playback controls
separately from resource lookup and callback storage, preserving frame countdown,
repeat/reverse behavior, and completion timing. Keep Scene/layer/parent ownership
and remaining context/selection migration separate.

##### Source Entity animation controls: implemented and validated

The user approved moving only duration/repeat/reverse control values into
ordinary source fields: animationDuration is 1, animationRepeat is true, and
animationReverse is false by default. Native copies are removed. Native
setters/getters, generated bindings, typed source references, legacy contexts,
and both native playAnimation overloads share the same values.

Frame-loop reads remain at their existing points. Duration changes do not reset
the current countdown, and callback changes are read on the reload after
completion dispatch. Repeat/reverse decisions still occur at frame advancement.
Control writes do not start/restart playback, dirty resource lookup, or clamp
durations. Zero/negative durations retain their existing behavior.

Resource names/lookup/dirty flags, frame counters, callback registration/storage/
dispatch, native playback, and Scene/layer/removal contracts are unchanged.
There is no new source playAnimation API, playback algorithm, compiler/VM rule,
resource class, or state cache.

Focused tests cover source/native/generated/legacy sharing, independent
receivers and caller VMs, playAnimation parameter writes, plain source storage,
actual Sprite frame identity, unchanged active countdowns, repeat/reverse
completion, callback-driven duration reload, and zero/negative playback.
The runtime fixture checks shared defaults and legacy updates during startup.

ALL_BUILD, bindings, tooling, compiler exports, the LSP process test, headless
module/runtime integration, packaged graphical smoke, and refreshed strict
MkDocs checks pass. The 811-case remaining-unit group passes the changed cases
and retains only its six known logging/constructor-cleanup assertions, with
unchanged cleanup counts. Generated game bindings are current, and regenerated
grammar output matches a second generation byte-for-byte.
The full language group and manual gameplay validation were not rerun for this
storage-only slice. No playback algorithm, callback, resource, compiler, or VM
behavior was changed.

Stop for review after validation. Next review animation name/variant/direction
and deferred lookup invalidation, including source string ownership. Keep frame
countdown, resource selection, completion callbacks, and lifecycle cutovers
separate.

##### Source Entity animation identity: implemented and validated

The user approved moving animationName, animationVariant, animationDirection,
and their deferred-lookup dirty state into the existing source Entity.
The three writable string properties use private backing fields with initial
values "", "idle", and "south". The private dirty flag starts false. Native
string members and the native flag are removed; there is no mirror or cache.

Property setters dirty lookup only when the text changes. Native accessors,
generated bindings, typed source references, and legacy context APIs share
those properties. Both native playAnimation overloads still dirty lookup
unconditionally, including requests using the current variant.

Lookup remains at its existing point in Entity update, after the update
callbacks and movement. Clear the dirty flag before resolving the same native
resource key. An empty animation name uses the current Entity name at that
time; renaming the Entity alone does not dirty lookup. Unrecognized keys retain
their existing diagnostics and clear the pending request without retrying on
every update. Same-value writes do not resume animation after setSprite.

The user also approved returning owning NomadString values from the three
native getters instead of const references. Returned snapshots survive later
property writes. Full string contents, including embedded nulls on the typed
and C++ paths, are preserved. Rebuild native consumers for the return changes.

No frame counters, resource-selection algorithm, playback rules, completion
callbacks, native resource ownership, Scene/layer/removal behavior, compiler
rules, or VM instructions changed. Source properties work on an ordinary
Entity ScriptObject without a native Scene receiver.

Validation completed:

- The existing GCC Entity-state group passed before changes. MSVC and CLion
  GCC nomad_test targets built successfully after the migration.
- Two focused native cases passed 70 assertions covering shared source/native/
  generated/legacy storage, independent receivers and caller VMs, equality-only
  invalidation, owning string snapshots, embedded nulls, deferred lookup,
  empty-name fallback, missing-key behavior, stopped sprites, and both native
  play requests. Existing countdown/callback-reload coverage still passes.
- The GCC Entity-state, native-storage, binding, compiler-export, and module/
  runtime integration CTests passed. The integration runner initially found a
  stale GCC CLI without the test command; updating that existing target and
  rerunning the integration check passed.
- The existing consuming-runtime fixture now checks identity defaults and
  legacy shared writes during Entity initialization.
- The ordinary Nomad CLI passed all 135 cases and 615 expectations.
- Game bindings are current. TextMate grammar regeneration is reproducible.
  Exported API documentation confirms all three read/write string properties
  and does not expose the private dirty field. Refreshed strict MkDocs passed.
- Full unit suites, Release/Linux/macOS execution, and manual graphical/gameplay
  validation were not performed.

Stop for review. Next review the current-frame/countdown state and playback
advancement as a separate slice. Keep native resource ownership/selection,
completion dispatch, and lifecycle cutovers separate; agree any API or behavior
changes before implementing them.

##### Source Entity animation frame advancement: implemented and validated

The user approved moving the frame index/countdown and pure numeric advancement
into the existing source Entity while preserving the current behavior exactly.
The native frame members are removed. Private animationFrameIndex and
animationCountdown fields start at zero; private ordinary methods tick the
countdown, advance/wrap the frame, and reload the countdown.

The source methods use the existing repeat/reverse/duration values. Native code
still applies sprite resources, stops nonrepeating playback on the same terminal
frame, and dispatches completion callbacks. After a callback, it rechecks the
active animation before asking the source code to reload from the current
duration and selecting the current frame. No new result type, public API,
resource interface, compiler rule, or VM instruction was introduced.

Preserved boundaries:

- Setting the same animation pointer is a no-op. Changing it resets only the
  countdown, not the current frame index.
- Reverse completion remains at frame index <= 0; forward completion remains
  at frame index >= the resource's frame count. Repeat wrapping is unchanged.
- Nonrepeat stop and terminal sprite selection occur before completion dispatch.
- Repeating completion callbacks observe the previous displayed sprite;
  nonrepeating callbacks see the selected terminal sprite. They can stop or
  replace playback. Their duration/resource changes affect the same update's
  post-callback reload and sprite choice.
- Zero and negative durations remain unrestricted. Reload happens only while
  an animation is still active.
- Lookup invalidation, resource ownership, callbacks' representation/registration,
  Game execution context, and Scene/lifecycle behavior remain unchanged.

Validation completed:

- Ran the existing GCC Entity-state CTest before editing. Added two focused
  clip-boundary/callback regressions and verified both against the unchanged
  native implementation before moving the numeric code.
- The same regressions pass after migration, including same/different clip
  pointers, carried frame index, the existing reverse boundary, callback stops,
  callback replacements, and post-callback duration reload.
- Added a Nomad-written assertion sequence using ordinary Entity objects
  without native animation/scene resources. It checks countdown thresholds,
  forward/reverse wrapping, nonrepeat boundary indices, a one-frame animation,
  zero/negative/current duration reloads, and independent receivers.
- MSVC and CLion GCC nomad_test targets built successfully.
- All five selected GCC CTests passed: Entity state, native storage, game
  callbacks, bindings, and compiler exports. Existing animation-identity,
  countdown, completion, and ownership checks remain passing.
- The ordinary Nomad CLI passed all 135 cases and 615 expectations.
- Game binding generation is current. Regenerated TextMate output is unchanged.
  Regenerated public API documentation is byte-identical; refreshed strict
  MkDocs validation passed. No implementation-only changes were added to the
  public guides.
- Full unit suites, packaged/module-runtime integration reruns, Release/Linux/
  macOS, and manual graphical/gameplay validation were not performed.

Stop for review. Next review source-owned play-animation request setup and
completion-callback storage using the existing delegate APIs. Agree the
CallableId/ClosureRef embedding boundary before changing it; keep actual native
dispatch, resource ownership/selection, and lifecycle cutovers separate.

##### Source Entity animation requests and completion ownership: implemented and validated

The user approved one source-held game.EntityCallback for completion, ordinary
playAnimation/playAnimationThen source methods, and thin C++ CallableId/ClosureRef
adapters. Native resource operations, dispatch timing, and detach policy remain
separate from this storage/request migration.

The request methods set variant, duration, repeat, reverse, completion, and the
unconditional lookup-dirty flag in the existing Entity. Requests do not select
resources, advance frames, reset the index/countdown, or invoke the callback
eagerly. The callback-free method clears the old completion; the callback-taking
method retains captures. Completion does not clear the stored value.

Native callback members and the unused callable-ID-only getter are removed.
Existing C++ overloads remain: valid CallableIds use the existing VM
closure-capture API, and both forms pass through existing generated delegate
validation before replacing state. There is no mirrored ID or native closure
cache. Native dispatch borrows the callback through a retained local snapshot,
then uses the existing Game closure-execution path and original reload ordering.
Self-replacement/clearing cannot destroy that snapshot during its invocation.
Existing field-storage detach cleanup releases the stored callback.

Compiler probes confirmed that the legacy Nomad animation API already requires
a parameterless void callback. The user explicitly approved aligning the
previously looser C++ entry points with that same signature. Rejected callbacks
do not replace the previous handler or change playback settings. CallableId::INVALID
and empty ClosureRef still clear completion. No language rule, opcode, new
delegate type, resource API, or lifecycle mechanism was introduced.

Validation completed:

- The existing GCC Entity-state CTest passed before the changes.
- MSVC and CLion GCC nomad_test targets built successfully.
- All five selected GCC CTests passed: Entity state, native storage, game
  callbacks, bindings, and compiler exports.
- Three focused native cases verify source/C++ sharing, a request created on
  another VM, callable-ID conversion, rejection of parameter/result signature
  mismatches without allocation leaks or state changes, callback replacement/
  clearing, one stored strong reference, and detach/capture release back to
  the initial object count.
- A rearming completion runs on the Game VM/current animated entity while
  preserving a different lexical receiver and captured target. Its replacement
  runs at the next completion; callback-free playback clears it.
- The existing Nomad-written source-only case also verifies request settings,
  unchanged frame/countdown, forced lookup on same-variant requests, deferred
  callback execution, and clearing without native animation/scene resources.
  Existing frame, identity, and callback-reload regressions remain passing.
- The ordinary Nomad CLI passed all 135 cases and 615 expectations.
- Game bindings are current. TextMate regeneration is reproducible. Exported
  documentation exposes the two typed void request methods, not the private
  completion field. Public/embedding guides were updated, and refreshed strict
  MkDocs validation passed.
- Full unit suites, packaged/module-runtime integration reruns, Release/Linux/
  macOS, and manual graphical/gameplay validation were not performed.

Stop for review. Next review sprite/animation data and resource access needed by
the remaining native playback/selection bridge. Separate ordinary data from
genuine native resources, reuse existing resource/collection APIs, and agree
ownership and dispatch contracts before changing them. Do not start a resource
or Entity/Scene lifecycle rewrite implicitly.

##### Sprite/animation resource boundary: reviewed; direction approved

The user approved this resource direction after reviewing the remaining native
playback/selection bridge:

- Keep GPU textures owned by Game. Retained source Sprite/Animation metadata
  must not keep Game, its renderer, or SDL resources alive. After shutdown,
  metadata may remain readable, but native texture access must fail explicitly.
- Move ordinary sprite/animation data into Nomad in subsequent small slices;
  do not replace it with a broad native descriptor/state bag or a duplicate
  resource implementation.
- Preserve integer pixel metadata, lexical frame ordering, lazy animation
  lookup, and transactional sprite registration.
- Retain native asset-loading work, then publish source descriptors only after
  compilation finishes. Do not construct source objects on the parallel loading
  path while Runtime declarations and bindings are being compiled.

This increment is a review and approved direction only. No native resource
ownership, startup, source descriptor, rendering, or language code changed.

Findings:

- [Sprite](../../include/nomad/game/resource/Sprite.hpp) contains a name, borrowed
  Texture pointer, and two integer rectangles. Its source rectangle includes
  logical size and trimming offsets; the frame rectangle selects the atlas
  region. [Canvas](../../src/nomad/game/Canvas.cpp) uses both when rendering.
  Preserve that distinction and integer precision rather than silently replacing
  pixel metadata with the existing float-valued Nomad Rectangle. The exact
  source representation remains a design decision for the Sprite slice.
- [Animation](../../include/nomad/game/resource/Animation.hpp) contains three
  key strings and an ordered frame list. Its manager first checks its existing
  cache, otherwise finds sprites using name.variant.direction plus a separator,
  sorts names lexically, and caches the result. Missing frames produce the
  current failure path; this review does not choose a new missing-value API.
- [ResourceManager](../../src/nomad/game/resource/ResourceManager.cpp) validates
  an entire batch, stages native textures/sprites, reserves capacity, and commits
  without partial registration. Descriptor creation must preserve that failure
  and ownership boundary instead of appending records one at a time.
- [Game startup](../../src/nomad/game/Game.cpp) currently compiles on a worker
  while loading/uploading sprites on the calling thread, then joins and reports
  both failures when necessary. Publishing source descriptors requires an
  explicit post-compilation boundary, not a Runtime access race or an implicit
  serialization of all loading work.
- Game releases scenes/script state and resource managers before destroying its
  renderer. Current raw Sprite/Texture pointers assume those lifetimes. New
  retained source references need explicit safe texture references/invalidation,
  using the existing ownership conventions rather than keeping the renderer alive.
- The existing game.loadImage entry returns an integer texture ID. Do not
  silently change it or add a competing loader while introducing resource
  references; review any source-facing replacement separately.

An isolated source-only binding-generation probe confirmed a prerequisite:
an ordinary Animation class holding `new Sprite[0]` compiles far enough to
produce the concrete array type, but generation rejects `array1<Sprite>` as an
unsupported C++ name. Existing typed wrappers do not support concrete generic
collection values. Private fields are part of trusted generated bindings, so
making the frame list private is not a solution. Review extending the existing
generator for intrinsic arrays before the Animation descriptor migration; do
not invent a second collection type, opaque frame bridge, or language syntax.
No generator changes are part of this review.

Proposed implementation sequence, one reviewed slice at a time:

1. Establish safe references and Game-shutdown invalidation for the existing
   native texture resource. Agree the precise host/source API before changing
   ownership; leave Sprite, Animation, lookup, and playback unchanged.
2. Introduce the ordinary source Sprite descriptor and generated host access
   after agreeing integer pixel representation and the post-compilation,
   transactional publication boundary. Reuse the same descriptor for native
   rendering and legacy consumers rather than keeping synchronized copies.
3. Address the verified intrinsic-array generator prerequisite, then move
   Animation keys/frame lists and suitable lookup behavior into Nomad, preserving
   cache identity, lexical ordering, and missing-result behavior.
4. Finish the Entity sprite/animation-selection bridge using those data/resource
   APIs. Keep callback dispatch and Entity/Scene lifecycle changes separate.

Review validation consisted of direct code tracing and the isolated generator
probe. No C++ build or runtime/GPU tests were needed for this plan-only change.
Stop for review. The next implementation slice is safe texture references,
not the complete resource/catalog/Entity migration.

##### Native texture references and shutdown invalidation: implemented and validated

The user approved this first implementation slice of the resource direction:
use the existing native Texture with NomadObject/TextureRef ownership, expose
native getValid, return strong references from creation/font rendering, retain
borrowed lookup/render pointers, and invalidate every Game-created Texture
before its renderer is destroyed. No source Texture API is introduced yet.

TextureManager retains catalog references and tracks live instances without
owning every transient texture. Catalog pages, explicit target textures, and
empty/nonempty generated text textures share the same shutdown boundary.
Transient textures still disappear when their last reference is released.
Their normal destruction unregisters them, avoiding a stale shutdown pointer.

After Game shutdown, retained TextureRef values keep only the object metadata:
getValid is false, name and dimensions remain readable, and GPU access through
getSdlTexture/lock/unlock/setPixel throws ResourceException. Releasing those
references afterward does not access SDL or destroy a GPU texture twice.
No reference keeps Game or the renderer alive.

Constructors identify the Game owner. Native SDL adoption consumes SdlTexturePtr
and rejects null or foreign-renderer textures. Staged GPU objects and image
surfaces are owned while creation/metadata validation/registration can fail.
TextureManager and Entity text storage use TextureRef, and font texture creation
returns that same owning type instead of handing out a raw owner.
Borrowed sprite/texture lookups, tile rendering, and native resource identity
remain unchanged. Rebuild C++ consumers for the new ownership/signatures.

There are no Nomad source, generated-binding, loader-ID, Sprite/Animation data,
catalog ordering, transactional commit, playback, startup-scheduling, or
Entity/Scene lifecycle changes in this slice. Native Texture objects now
participate in the existing live-object count; retained invalid metadata is not
a live GPU-allocation count.

Validation completed:

- The existing CLion GCC startup/rendering CTest passed before the changes.
- MSVC and CLion GCC nomad_test targets built successfully.
- Three focused cases passed: retained catalog references/aliases survive
  Game teardown with metadata but no GPU resource; transient references release
  early and failed/mismatched adoption leaves no catalog entries or counted
  objects; generated empty/nonempty text textures are invalidated with Game.
- SDL property cleanup callbacks verify actual GPU destruction once, not just
  an invalid flag. Releasing aliases after shutdown does not destroy again.
- The final GCC startup/rendering, native-storage, and packaged graphical smoke
  CTests all passed. Existing pixel alignment, trimming/anchor, packed sprite
  registration, and rendering behavior remain covered.
- The ordinary Nomad CLI passed all 135 cases and 615 expectations.
- Game binding generation remains current; TextMate output is unchanged.
  Regenerated public Nomad API documentation is byte-identical. The embedding
  guide documents the native ownership/failure contracts, and refreshed strict
  MkDocs validation passed.
- Full unit suites, Release/Linux/macOS, hardware-GPU-specific checks, and
  manual graphical/gameplay validation were not performed.

Stop for review. Next agree the ordinary source Sprite descriptor's integer
pixel layout, source-visible texture-reference interface, and post-compilation
transactional publication. Reuse these safe native texture references and the
same descriptor in native/legacy consumers; do not keep synchronized metadata
copies. The array-binding prerequisite and Animation migration remain later
separate slices.

##### Integer/float geometry names: implemented and validated

The user selected the existing native C++ naming convention instead of adding
a separate PixelRectangle type. The game module now declares these ordinary
Nomad structs:

| Source type | Coordinate fields |
| --- | --- |
| Point | int x/y |
| Rectangle | int x/y/width/height |
| PointF | float x/y |
| RectangleF | float x/y/width/height |

PointF and RectangleF preserve the former floating-point Point/Rectangle
implementations, including defaults, constructors, movement, unrestricted
dimensions, read-only edges, and independent topLeft/size snapshots. The base
names now implement the same operations with integer fields/arguments and
integer Point results. There are no compatibility aliases, geometry-conversion
APIs, new language rules, or new VM instructions.

Entity rectangle/position/previous-position/velocity/destination storage and
point-valued movement/anchor overloads use the F types. Physics shape arguments
also use PointF/RectangleF. Generated wrappers, native implementation signatures,
host fixtures, documentation, and consuming runtime cases were updated without
changing their numeric values or execution behavior. Native C++ geometry,
BodyShape.Rectangle, and unrelated test/sample types named Point are unchanged.

The geometry helper now loads all four declarations. Focused checks cover exact
integer coordinates above the float32 exact range, signed int64 extremes,
integer movement/edges, copy and returned-point independence, default values,
typed int/float parameter observations, and fractional F-type movement/geometry.
C++ generated getter types and inline layouts are also checked.

Validation completed:

- The existing GCC binding and Entity-state CTests passed before changes.
- MSVC and CLion GCC nomad_test targets built successfully.
- All eight selected GCC CTests passed: bindings, Entity state, native storage,
  startup/rendering, tooling, remaining units, compiler exports, and module/
  runtime integration. The two new exact-type/value regressions executed.
- The ordinary Nomad CLI passed all 135 cases and 615 expectations.
- Game binding generation is current and regenerated TextMate output is
  reproducible. Exported documentation was checked for all four field types
  and the F-type Entity/physics parameters. Refreshed strict MkDocs passed.
- Wishlair1 compile-check remains blocked by its legacy event syntax and
  this.scene.createEntity calls. MeteorMiner is blocked by its obsolete
  project.entry configuration. Neither project contains affected Point/Rectangle
  Nomad references, and their scripts/configuration were not changed.
- Full unit suites, Release/Linux/macOS execution, and manual gameplay were
  not performed.

Stop for review. Return to the source Sprite prerequisite using integer
Rectangle/Point for pixel metadata, not PixelRectangle. The source-visible
texture interface, Sprite construction/mutability, and post-compilation
transactional publication still need their own agreed slice. Intrinsic-array
binding support and Animation migration remain later work.

##### Source texture metadata interface: implemented and validated

The user approved the minimal root Texture interface as the next Sprite
prerequisite. It is an ordinary module-source class with a private constructor
and four foreign read-only properties: name:string, width:int, height:int,
and valid:bool. Existing C++ Texture/TextureRef objects remain the sole native
resource implementation; the source interface does not copy pixel data or
introduce another metadata store.

The existing generator supplies the typed Texture handle, required getter
implementation contracts, runtime adapter, and automatic module wiring.
GameBindings defines the four required getters directly against the existing
native resource. There are no handwritten declaration/signature lookups or
another registration path. A shared native-payload check rejects a fabricated
host object rather than treating it as an unavailable real texture.

Nomad values, generated handles, and host references alias the same object.
Property reads use the caller VM explicitly. Game shutdown still invalidates
the GPU resource without keeping Game or its renderer alive: source valid
becomes false while name and dimensions remain readable. The unchanged native
resource layer continues to reject GPU access after invalidation.

There is no public source constructor, loader, GPU-operation API, destruction
method, or change to game.loadImage and its integer IDs. Sprite/Animation data,
lookup, publication, rendering, startup scheduling, and lifecycle code were not
changed in this increment.

Validation completed:

- The existing GCC binding CTest passed before the change.
- MSVC and CLion GCC nomad_test targets built successfully.
- All four selected GCC CTests passed: bindings, tooling, startup/rendering,
  and compiler exports.
- The new binding case executes Nomad-written assertions against a real texture
  before and after Game destruction, verifies native identity through a source
  return/alias and another VM, and rejects a fabricated non-native host value.
- The new module-host case verifies private source construction and read-only
  assignment diagnostics for every property.
- The ordinary Nomad CLI passed all 135 cases and 615 expectations.
- Game binding generation is current and regenerated TextMate output is
  reproducible. Exported documentation was checked for exactly typed read-only
  properties and no public constructor. Public/embedding guides were updated;
  refreshed strict MkDocs validation passed.
- Full unit suites, packaged/module-runtime integration reruns, Release/Linux/
  macOS, hardware GPU checks, and manual gameplay were not performed.

Stop for review. Next agree Sprite construction and mutability, then replace
its native metadata with the ordinary source descriptor using integer Rectangle
values and this Texture interface. Publication must stay transactional and run
after compilation, not on the parallel loading path. Keep intrinsic-array
binding support and Animation migration as later separate slices.

##### Source Sprite metadata and transactional publication: implemented and validated

The user approved replacing native Sprite metadata with one ordinary source
descriptor. Sprite has a private constructor and writable name, texture, source,
and frame fields; width and height are read-only source views of the logical
source rectangle. Both rectangles are integer Rectangle values. There is no
native metadata mirror, additional loader, new language restriction, or new VM
instruction.

The native Sprite is now a thin generated-handle bridge borrowing its Game for
calls. Its name/source/frame getters and Entity::getSpriteName return owning
snapshots; construction explicitly supplies Game and a real TextureRef.
Native rendering, lookup, anchor/centering, and legacy readers observe the
same source fields. Host fixtures supply compiled declarations, their VM, and
real native textures rather than placeholder null-texture frames. Copies of the
generated descriptor can survive Game shutdown while Runtime remains alive.

PreparedSpriteBatch owns staged GPU textures and plain CPU metadata, not source
objects. Native loading/upload still overlap compilation. On the calling thread,
after both succeed, publication checks catalog collisions, constructs every
source descriptor, and reserves both catalogs before either is committed.
Dropping a staged/failed batch releases its ownership. There are no partially
published staged entries on load, compile, or construction failure.

Script-state shutdown releases catalog descriptors before Runtime metadata is
destroyed and clears the native animation cache's borrowed Sprite pointers.
Texture invalidation remains at the approved Game/renderer boundary. Native
Animation ownership, lexical frame ordering, and lazy lookup policy are unchanged.

The user separately approved propagating the existing CompilationResult through
ModuleContext::compileScripts and Game::prepareScripts. Compiler errors can be
returned without exceptions, so publication checks succeeded() rather than
treating no exception as success. Existing diagnostics and worker/exception
behavior remain available. A coupled host guard now preserves failure state if
preparation throws after compiler completion; such a host cannot run application
initializers or entry afterward.

Validation completed:

- The existing GCC startup/rendering and Entity-state CTests passed before
  implementation.
- MSVC and CLion GCC nomad_test targets built successfully.
- All ten selected GCC CTests passed: startup/rendering, Entity state, native
  storage, game callbacks, tooling, bindings, audio, compiler exports, module/
  runtime integration, and the packaged graphical consuming game.
- Five new focused cases passed 79 native assertions, in addition to embedded
  Nomad assertions. They cover shared mutable metadata/native identity, owning
  snapshots, integer coordinates above float32's exact range, returned rectangle
  copies, live texture replacement, private source construction, read-only views,
  descriptor retention after Game teardown, and partial-descriptor rollback.
- The actual second Nomad Sprite constructor was made to throw in an isolated
  fixture: both catalogs stayed empty, the faulted VM was not reused, and SDL
  cleanup verified staged GPU resources were invalidated once at teardown.
- A construction observer verifies the caller thread and application VM, joined
  successful compilation, no application initialization yet, and empty catalogs
  during every descriptor constructor. Application initializers then see the
  complete published batch.
- A failed module compilation with valid assets leaves both catalogs empty.
  Existing combined failure tests and the strengthened preparation-coordinator
  before/after/skip startup guards pass. The final tooling rerun passed after
  the guard fix.
- The ordinary Nomad CLI passed all 135 cases and 615 expectations.
- Game binding generation is current and regenerated TextMate output is
  reproducible. Exported documentation was checked for the exact writable
  fields, integer read-only width/height, and no public constructor. Directly
  related public/embedding/module guides were updated; refreshed strict MkDocs
  validation passed.
- Full unit suites, Release/Linux/macOS execution, hardware-GPU-specific checks,
  and manual gameplay were not performed.

Stop for review. Next review support for intrinsic-array values in the existing
binding generator, so Animation can hold an ordinary Sprite[] without another
collection or opaque bridge. Then move Animation keys/frame lists and suitable
lookup behavior into Nomad as a separate slice, preserving cache identity,
lexical ordering, and missing-result behavior. Do not change Entity/Scene
lifecycle or callback dispatch implicitly.

##### Intrinsic array binding prerequisite: implemented and validated

The user approved using the ordinary Nomad Array1<T>/T[] and its existing
native Array1dObjectRef. There is no per-element generated collection class,
new array implementation, source syntax, or VM instruction.

Generated fields, properties, constructor/method/function signatures, named
delegates, and foreign callbacks can carry writable rank-one arrays with
non-array elements. Native references preserve array identity, shared mutations,
ordinary defaults, zero-length arrays, and existing indexing behavior. Struct
copies retain their array fields rather than copying the elements.

Native boundaries validate the expected element descriptor and runtime.
Unbound references, wrong payloads/ranks, and incompatible element types or
runtimes fail explicitly; they do not become empty arrays. Array references
retain neither a VM nor runtime metadata and must be released before their
runtime is destroyed.

Read-only, multidimensional, nested-array, and other generic collection binding
signatures remain unsupported. Different element types use the same C++ reference
type, so generation rejects method/function or constructor overloads whose C++
signatures would collide. This does not restrict ordinary Nomad overloads.

The original source-only Sprite[] generation probe now succeeds. Automatically
registered generic iterator descriptors are not emitted as source classes;
referenced array element wrappers and their dependencies are still discovered.
The foreign fixture and its required native implementation contracts were
regenerated. Production module declarations and retained bindings are unchanged.

Validation completed:

- The existing GCC binding CTest passed before the changes.
- MSVC and CLion GCC nomad_test targets built successfully.
- Binding CTests passed on both compilers. Five focused regressions cover
  ordinary array generation/dependencies, unsupported shapes, erased overload
  collisions, shared fields/properties/struct copies/delegate and foreign
  arguments/results, real empty arrays, embedded-null strings, wrong native
  references, and lifetime cleanup.
- Both compilers passed the automatic native implementation integration,
  including its compile/link-negative and stale-contract checks. Its ordinary
  Nomad test now verifies array result identity through shared element mutation,
  including a trailing non-array argument.
- The ordinary Nomad CLI passed all 135 cases and 615 expectations.
- All five retained binding inventories pass generation freshness checks.
- Full unit suites, Release/Linux/macOS execution, and manual gameplay were
  not performed.

Stop for review. The next separate slice is to agree source Animation
keys/frame lists and suitable lookup behavior using ordinary Sprite[].
Preserve cache identity, lexical ordering, missing-result behavior, playback,
and transactional publication. Do not begin that migration or change
Entity/Scene lifecycle and callback dispatch in this increment.

##### Source Animation descriptor: reviewed and approved

The array-binding prerequisite is complete. Review of the current native
resource/playback path identified a coupled interface decision:

- Animation owns three key strings and an ordered vector of borrowed native
  Sprite pointers. Its manager lazily matches the keys, gathers catalog sprites
  by the exact name.variant.direction. prefix, sorts names lexically, and caches
  only successful lookups. A missing prefix logs and returns no animation.
- An ordinary Sprite[] retains source Sprite objects, not their C++ adapter
  addresses. Entity currently stores a borrowed native Sprite pointer, and its
  playback path assigns pointers returned by Animation. Native tests also use
  uncatalogued stack Sprite adapters, so resolving frames by catalog name or
  limiting them to catalog entries would change existing behavior.
- Keeping a native frame-order vector beside Sprite[] would duplicate the
  authoritative list. Instead, frame access can return an owning thin Sprite
  view over the same source descriptor. Entity can retain such a view while
  Canvas continues reading the source metadata through the existing bridge.
  Source-object identity remains stable; C++ adapter-address identity would no
  longer identify the selected frame.
- Empty native registrations are currently accepted, but reverse selection
  calls vector::back without checking for an empty list. Writable source arrays
  make that an ordinary reachable state requiring an explicit playback policy,
  not an implicit new array restriction.
- Resource teardown already clears animations before catalog Sprite adapters
  and before Runtime metadata is destroyed. Source frame references can retain
  Sprite/Texture metadata under that same boundary without retaining Game,
  its renderer, or GPU allocations.

The user approved this implementation slice and the recommended empty-list
policy:

1. Add an ordinary source Animation with a private constructor and writable
   name, variant, direction, and frames:Sprite[] fields. Add a read-only
   frameCount view and source key matching.
2. Replace native key/frame storage with the generated descriptor. Native
   string getters return owning snapshots. Use the existing Array1dObjectRef
   marshalling; do not generate or add another collection.
3. Adapt native frame access and Entity's selected-sprite storage to owning thin
   Sprite views, preserving the underlying source descriptor rather than C++
   adapter addresses. Keep renderer metadata reads and native texture ownership
   unchanged. Do not retain a parallel native frame list or add an inverse
   descriptor-to-adapter registry.
4. Empty-list policy: show no sprite and suspend frame advancement
   and completion notifications until a nonempty frame list is available.
   Keep the selected animation and its existing frame/countdown state.
5. Preserve nonempty playback behavior, cache identity, deferred selection,
   prefix matching, lexical ordering, missing-prefix diagnostics, transactional
   resource publication, callback dispatch, and Entity/Scene lifecycle.

Validation for that slice should cover source/native aliasing and array
replacement, descriptor retention and texture invalidation, uncatalogued frames,
empty/repopulated lists, reverse/nonrepeating/callback-driven playback, native
getter snapshots, and unchanged lazy lexical lookup. Reuse the regular runtime
and existing focused binding/game/startup checks.

After review and this implementation slice, separately agree source ownership
of the resource catalog/cache and lookup/sorting APIs. The sprite catalog is
currently native-only; do not invent a new public catalog or lookup API or move
the cache implicitly while migrating the descriptor.

##### Source Animation data and owning frame views: implemented and validated

The approved source Animation now owns writable name, variant, direction, and
frames:Sprite[] values. Its constructor is private; frameCount and nameIs use
ordinary Nomad code. Generated bindings expose the descriptor and existing
Array1dObjectRef without another collection or native metadata mirror.

Native Animation construction takes Game& and retains the supplied Sprite
descriptors rather than native adapter addresses. Key getters return owning
string snapshots. Frame access returns optional owning Sprite views, including
uncatalogued frames; out-of-range and unfilled entries have no selected Sprite.
Entity retains its selected descriptor even if an input adapter disappears.
Native getSprite still returns a borrowed pointer to the selected view, but
source-object identity, not adapter-address equality, identifies the Sprite.

At the next active update an empty frame list hides the selected sprite and
freezes its frame/countdown state without invoking completion callbacks or
clearing the animation. Supplying frames resumes that state. The completion
path rechecks for an emptied/replaced list before reloading the countdown.
No new frame-count restriction or counter reset was added.

Lazy cache identity, exact prefix matching, lexical sorting, retry after a
missing lookup, nonempty timing/reverse/repeat/terminal-frame behavior,
completion dispatch, transactional Sprite publication, native texture
invalidation, and Entity/Scene lifecycle are preserved. Descriptors retain
metadata after Game shutdown under the existing Runtime lifetime contract,
not the Game, renderer, or GPU textures.

Validation completed:

- The existing GCC state and startup/resource CTests passed before changes.
- MSVC and CLion GCC nomad_test targets built successfully.
- MSVC state and startup/resource CTests passed.
- All seven selected GCC CTests passed: bindings, state, startup/resources,
  tooling, compiler exports, module/runtime integration, and packaged graphical
  smoke. The final state rerun also passed the added direct-selection lifetime
  regression.
- Six focused cases cover source/native metadata and array aliasing/replacement,
  key snapshots and matching, uncatalogued frames and retained metadata after
  Game teardown, actual one-time GPU cleanup, missing-prefix recovery and lexical
  cache behavior, direct selected-Sprite ownership, empty/repopulated playback,
  callback-driven emptying, and source construction/read-only diagnostics.
  Source assertions run through the regular runtime.
- The ordinary Nomad CLI passed all 135 cases and 615 expectations.
- All retained generated bindings are current. TextMate output was regenerated
  for the new exported API and is byte-for-byte reproducible. Exported docs
  show the exact field/property/method types and no public constructor.
- Public/embedding guides were updated, documentation staging regenerated,
  and strict MkDocs passed. The whitespace check passed.
- Full unit suites, Release/Linux/macOS execution, hardware-GPU-specific checks,
  and manual gameplay were not performed.

Stop for review. Next review the source-facing resource catalog/cache boundary,
sprite enumeration, missing-lookup results, and sorting APIs before moving any
of that behavior into Nomad. Reuse the current descriptors and ordinary arrays;
do not add a competing catalog, duplicate state, or new public lookup contract
without approval. Entity/Scene lifecycle and callback dispatch remain separate.

##### Resource catalog/cache boundary: reviewed; string-ordering prerequisite proposed

This increment reviews the remaining boundary; it does not migrate catalog
ownership, expose lookup APIs, or change runtime code.

Findings:

- SpriteManager owns the ordered native Sprite adapters. Registration returns
  their insertion index; exact-name lookup returns the first matching current
  name. Prefix enumeration has one production consumer, lazy animation lookup.
  Sprite descriptors remain mutable, so an index/map keyed only at registration
  would change rename and duplicate-name behavior.
- AnimationManager owns stable native Animation adapters. Lookup scans their
  current source keys, returns the first matching cached descriptor, and only
  builds a new entry on a successful prefix match. Missing results log and are
  not cached; later registration may satisfy the same request. Explicit native
  registration preserves the supplied frame order and must not be sorted as a
  side effect of moving lazy frame ordering.
- Entity still borrows its selected native Animation adapter and compares
  adapter addresses to detect a repeated selection. Before replacing native
  cache ownership, agree an owning descriptor-based Animation view and compare
  source-object identity so an unchanged selection still does not reset its
  countdown. The earlier owning Sprite-view work does not already solve this.
- ResourceManager constructs every Sprite descriptor and reserves both catalogs
  before either no-fail commit. Source catalog staging must finish all allocations
  and script execution before publication. Do not append entries individually
  or add fallible script calls after the texture commit.
- Catalog/cache state must remain Game-scoped. A process/runtime-wide source hub
  would change ownership; a source array synchronized with a separate native
  registration list would duplicate authoritative state. Neither is approved.
  Temporary array snapshots for a lookup/sort are not a second catalog.
- Existing arrays support typed references, iteration, indexing, and allocation.
  List/Map already exist, but require the collections module, which game does not
  currently depend on. Typed generated bindings currently support arrays, not
  those generic containers, including private fields. Do not invent a special
  resource collection or silently expand module/binding dependencies.
- There is no agreed public source missing-Sprite/Animation result contract.
  Existing native null results and diagnostics must stay intact. Array results
  naturally represent no matching frames; introducing nullable syntax, Option,
  a fake descriptor, or a zero/one-element public lookup result is not approved.
- Native string members already provide startsWith. It validates UTF-8, whereas
  the current C++ prefix comparison accepts arbitrary bytes. This difference
  must be resolved explicitly before replacing native prefix filtering.
- Lexical sorting currently uses case-sensitive, locale-independent native
  string ordering. Nomad string operators provide concatenation and equality,
  not less/greater comparisons, and native string members provide no comparison
  method. Existing arrays/lists also have no sort operation. A source sorting
  routine therefore needs an ordinary ordering primitive first.

Recommended next implementation slice, awaiting approval:

1. Add string.compare text:string returning int through the existing native
   member registration path.
2. Recommended contract: return exactly -1, 0, or 1 for case-sensitive,
   locale-independent lexicographic unsigned-byte ordering. Compare the entire
   stored string, including embedded nulls. Treat invalid UTF-8 as bytes rather
   than imposing a new resource-name restriction; this preserves native frame
   ordering. Unicode collation, natural numeric sorting, and normalization are
   not part of this proposal.
3. Use ordinary calls and existing integer comparisons. Do not add string
   relational operators, VM instructions, compiler special cases, resource-only
   comparison functions, or a new general collection-sorting API.
4. Validate empty/equal/prefix strings, upper/lower case, lexical numeric names,
   multibyte text, embedded nulls, invalid byte sequences, and repeated calls
   through the existing runtime/interpreter. Verify both ordering directions
   and normalized result values, not just a successful build.

After that reviewed prerequisite, discuss moving only lazy animation frame
ordering into private ordinary Nomad code, preserving explicit registration
order and committing a cache entry only after sorting/construction succeeds.
Keep native prefix filtering and cache/catalog ownership unchanged in that
slice. Then separately agree selected-Animation ownership and the Game-scoped
catalog/public lookup/missing-result/publication contracts before their cutover.

The user raised declaring string's foreign interface in a built-in module
before adding compare. The comparison-only proposal is paused; neither it nor
a built-in-module architecture has been approved.

Recommended direction for discussion: a built-in core module, available with
no configured modules and to standalone embedders, whose source declarations
describe existing intrinsic types rather than replace them. Keep intrinsic
string storage/identity/operators native, reuse the existing foreign binding
contracts, and migrate current members without changing their behavior.
Agree source declaration attachment and bootstrap ordering first: string is
already a closed native ClassType, ordinary class declarations reject an
existing identifier, and generated native receivers must preserve intrinsic
string marshalling. Do not silently open string as an ordinary ScriptObject
class, duplicate native/source declarations, or make bare Runtime users depend
on the SDK filesystem/module host. Add compare only after that reviewed slice.

Review evidence: native Sprite/Animation manager implementations, Entity
selection, ResourceManager publication/teardown, existing lazy-lookup regressions,
native string-member registrations, string operations, collection APIs and
generated-binding type discovery. No C++ build or runtime test was needed for
this plan-only review.

##### Built-in core string interface POC: implemented and validated

The user approved a revised, opt-in proof of concept rather than the earlier
proposal to attach an interface to a preregistered string type:

- Core source declares a native-backed string type through generated bindings.
  An internal using alias exposes that generated binding.
- Bootstrap is explicit: create the Runtime, register/compile/bind core first,
  then configure and compile consumers. Preserve the existing shared compilation
  for remaining modules; dependency-by-dependency compilation is not approved.
- Keep ordinary Runtime construction and ModuleHost startup unchanged during
  this POC. The user explicitly approved retaining the legacy path until a
  separately reviewed default cutover.
- Migrate only the existing length property. Do not add compare, migrate the
  complete string interface, or change catalogs/animation behavior yet.

The opt-in host sequence is Runtime::createForBootstrap followed by
registerCoreModule. Before registration there is no string descriptor.
The embedded core source declares foreign class string with foreign prop
length:int. The generic native-class factory creates the canonical descriptor
at that declaration; no ordinary ScriptObject storage or implicit constructor
is added. Factory registration creates no type by itself.

Core source and generated bindings are compiled into Nomad::Language, not a
separately loaded module DLL. StringBinding aliases the generated core handle.
String arguments/results retain their existing NomadString mapping, and the
native backing still supplies string defaults, storage, and operators.
Generated implementation contracts provide the required typed getter. Embedded
bindings do not export the dynamic-module entry point or retain a process-wide
single-Runtime registration guard.

Successful core registration is once per Runtime and idempotent. Runtime-local
metadata supports multiple live runtimes and later consumer compilers.
Initialization failures are explicit and require discarding that Runtime.
The old and new declaration paths reuse one native Unicode length implementation;
there is no second string representation, VM implementation, or new opcode.

The source foreign-class path reuses existing class-member parsing and foreign
declaration/binding resolution. Factories supply the owning Runtime, reserved
TypeId, name, and closed native descriptor. Unknown/mismatched factories,
duplicate types, and non-foreign stored/body members are rejected.
Ordinary class behavior is preserved.

Validation completed:

- The existing GCC language/native-member and binding CTests passed directly
  before implementation.
- MSVC and CLion GCC nomad_test targets built successfully.
- MSVC language/native-member and binding CTests passed.
- All six selected GCC CTests passed: language/native members, bindings,
  remaining Runtime/type-manager units, tooling/hosts, compiler exports, and
  automatic native implementation compile/link/freshness contracts.
- Four focused cases cover source-driven type creation, generated getter and
  deterministic binding generation, no implicit constructor/storage, generic
  factories and rejected declarations, empty defaults, Unicode/embedded-null
  counting, invalid UTF-8 and fabricated-payload faults, multiple runtimes and
  consumer compilers, idempotence, and cleanup. Bootstrap executes from an empty
  working directory with no configured SDK/module source roots.
- The ordinary Nomad CLI passed all 135 cases and 615 expectations on the
  unchanged default startup path.
- Core and all five retained generated interfaces pass freshness checks.
  TextMate grammar includes foreign-class headers and is byte reproducible.
  Windows binary export inspection confirms that the core API is available
  without a getModuleBindings export in nomad-language.
- Directly related language/embedding guides were updated. Refreshed strict
  MkDocs and the whitespace check passed. The owned grammar probe was removed.
- Full unit suites, default core-first startup migration, Release/Linux/macOS
  execution, and gameplay validation were not performed.

Stop for review. Next review the production core-first startup/default Runtime
cutover and removal of the temporary legacy registration path. Then select the
remaining string members and any separately needed declaration support before
adding comparison and resuming source animation sorting. Do not silently turn
the POC into the default or change other modules' compilation lifecycle.

##### Direct native string bindings and Runtime creation factories: implemented and validated

The user approved replacing wrapper-based native invocation with constrained
generated functions. The POC remains limited to the existing core string.length
interface and opt-in bootstrap; ordinary foreign implementation contracts and
other string members are unchanged.

Generated registerStringType<Native> installs the native descriptor factory
before source compilation. Generated bindStringMembers<Native> validates and
binds the declared interface afterward. Native supplies a TypeDescriptor alias
and exact member signatures; generated concepts check both. The entry point
validates its native receiver and invokes the implementation directly, without
constructing a generated host handle or a separate adapter object.

NomadStringObject remains the single native object, with its existing inline
state. Its getLength(machine) overload counts Unicode code points; its existing
parameterless getLength remains the byte count. Both legacy and core-first
registration use the same character-count implementation. No separate state
allocation, virtual interface, retained VM, new opcode, or duplicated string
representation was introduced.

The old core stringForeignImplementation forwarding definition and its
standalone helper header were removed. The embedded language library no longer
compiles the unneeded dynamic-module registration source. Generated host handles
remain available to C++ callers invoking Nomad objects, but are not used in the
direct native entry point.

The user also requested factory-only Runtime creation. Runtime::create and
Runtime::createForBootstrap both return unique_ptr<Runtime>; direct construction
is private. create preserves the previous default initialization, while the
explicit bootstrap factory still requires registerCoreModule. Production owners,
1,020 direct test constructions, and embedding examples were migrated. A
mechanical owner/reference transformation preserves test bodies, fixture
interfaces, constness, and destruction order.

Validation completed:

- The existing GCC language/native-member and binding CTests passed directly
  before implementation.
- The full MSVC nomad_test target built, and MSVC language/native-member and
  binding CTests passed.
- The user reported the full GCC unit run passed 100%. Our root GCC build
  attempts were stopped after two permission failures: Ninja log recompaction
  and copying a test DLL while a CLion test process was running. No process
  belonging to the user was stopped and no further root GCC build was started.
- MSVC and GCC native implementation contract integration both passed. The
  exported compile/link fixture probe verifies missing native methods and wrong
  signatures fail compilation, while a declared method without a definition
  fails linking. Existing foreign ABI/freshness/runtime integration is preserved.
- Focused compile checks reject missing/incorrect length methods, incorrect VM
  parameters, incompatible descriptor constructors, and public default Runtime
  construction. Existing core runtime cases verify Unicode versus byte counts,
  embedded nulls, invalid UTF-8, fabricated payload rejection, multiple runtimes,
  no-filesystem bootstrap, and lifetime cleanup.
- The ordinary Nomad CLI passed all 135 cases and 615 expectations.
- Core and all five retained generated inventories are current. Generated
  TextMate output is unchanged. Updated embedding documentation passed refreshed
  strict MkDocs validation, and the whitespace check passed.

The direct native POC currently covers factory-backed class properties/methods,
not native constructors. Only the string getter is exercised end-to-end.
Default core-first startup, the remaining string interface, Release/Linux/macOS,
and gameplay validation remain outside this increment.

Stop for review. Next select a setter/method or constructor extension and its
native signature/ownership contract before generalizing the POC further. Keep
the default core-first startup cutover and removal of temporary legacy
registration as a separate reviewed slice. Comparison and source animation
sorting follow those prerequisites rather than being added implicitly.

##### Direct string startsWith method: implemented and validated

The user approved migrating one existing method, not adding functionality:
core source now declares foreign fun startsWith text:string return bool.
NomadStringObject implements the const native method with an explicit caller VM.
Both legacy/default registration and the opt-in core-first path call that same
implementation; no wrapper object, copied native state, or retained VM is added.

The method preserves case-sensitive prefix matching, empty prefixes, multibyte
text, embedded nulls, and full-string argument marshalling. Both operands must
be valid UTF-8, including when a prefix is empty. Invalid operands retain the
existing explicit fault message. Other string methods and their validation
remain unchanged.

Generated ordinary-method concepts now accept either const or non-const C++
implementations with otherwise exact VM/parameter/return signatures. Getters
still require their const signature and setters their mutable signature. This
does not add source-level const syntax, conversions, or new VM instructions.

Validation completed:

- The existing GCC language and binding CTests passed directly before changes.
- MSVC and CLion GCC nomad_test targets built successfully.
- Language/native-member, binding, and native implementation contract CTests
  passed on both compilers. Three new method-specific cases reject missing
  methods, incorrect string argument signatures, and declared-but-undefined
  methods; all 13 compile/link-negative cases and existing freshness checks pass.
- Two focused runtime cases cover both startup paths: compiled Nomad calls and
  generated host calls check string arguments/boolean results, case sensitivity,
  empty inputs, multibyte prefixes, embedded nulls, invalid operands, fabricated
  receiver rejection, and typed native-call lifetime cleanup. Compile-time
  probes verify both const and mutable methods and reject wrong signatures.
- Fault-cleanup assertions target the typed native-call boundary. Existing
  compiled-script exception unwinding is not changed or claimed by this slice.
- The ordinary Nomad CLI passed all 135 cases and 615 expectations.
- All six retained binding inventories are current. TextMate output is unchanged.
  Updated embedding documentation passed regenerated staging and strict MkDocs.
- The whitespace check passed and the owned grammar probe was removed. The
  attached editor snapshot was read only; only repository files were edited.
- Full unit suites, default core-first startup migration, other platforms,
  native constructors/setters, comparison, and gameplay were not validated.

Stop for review. Next review migrating one existing string-returning method,
such as toUpper, to exercise owned string-result marshalling. Keep setters,
constructor allocation/ownership policy, and default bootstrap cutover as
separate reviewed increments; do not extend the string API or resume animation
catalog/sorting changes implicitly.

##### String counter removal and direct uppercase results: implemented; build/smoke validated

The user approved removing the duplicate string-only instrumentation and
continuing with the existing string-returning toUpper method. The user also
requested holding off all unit-test execution; validation for this increment
therefore consists of compilation, focused host smoke checks, and generated/
documentation checks only.

NomadStringObject no longer has s_liveCount, its per-instance counted flag, or
getLiveCount. RuntimeValue::getLiveStringCount is removed too, without a shim or
replacement counter. Strings continue participating in Runtime::getObjectCount;
their reference counting and shared-empty-string lifetime are unchanged.

Lifetime coverage now uses that existing object counter. Adjacent redundant
string/object snapshots and assertions were merged. String-only checks were
migrated, priming the shared empty value where needed. FunctionOutcome's
string-only execution delta was retired: a general object delta during execution
would also count legitimate retained closures and lazy cached arrays. Those
cases use test/helper teardown scopes instead, retaining existing per-call
object/reference checks. The captured-string case explicitly counts its closure
as well. The counter-only instrumentation test was removed.

Core source now declares foreign fun toUpper return string. A const native
NomadStringObject method returns an owning NomadString, and the generated direct
entry point marshals that result. Legacy/default registration uses the same
implementation. Unicode uppercase behavior, embedded nulls, original receiver
contents, and the malformed-UTF-8 fault message are preserved. No new source API,
constructor/setter policy, VM instruction, or bootstrap cutover is introduced.

Focused unit coverage was added for owned returned text, receiver/VM lifetime
independence, malformed input, and native payload rejection. Existing signature
probes and future compile/link fixtures were kept consistent with the expanded
interface. These tests were compiled, not executed.

Validation completed:

- MSVC and CLion GCC nomad_test targets built successfully, compiling the
  production changes and all affected test sources.
- A small ordinary host smoke compiled and ran against each compiler's language
  library. Both legacy/default and explicit core-first startup passed repeated
  source/native calls, empty/multibyte/embedded-null uppercase results, unchanged
  receivers, returned values retained after invoking VMs were destroyed, exact
  UTF-8 errors, fabricated receiver rejection, and whole-scope object cleanup.
- All six retained binding inventories are current. TextMate output is unchanged.
- Updated embedding documentation passed regenerated staging and strict MkDocs.
- The retired instrumentation has no remaining source/include/test references.
  The whitespace check passed; owned migration/smoke artifacts were removed.
- No CTest, unit executable, ordinary Nomad test suite, or compile/link-negative
  test runner was executed. Migrated lifetime assertions remain runtime-unverified
  until the user resumes unit tests. Other platforms and gameplay were not run.

Stop for review. Next review the remaining existing string properties and
methods as a bounded migration now that getters, string arguments, and owning
string results have been smoke-checked. Keep foreign indexer declarations,
native constructors/setters, comparison, and default core-first startup as
separate decisions. Resume deferred unit validation only with approval.

##### Remaining existing string members: migrated; MSVC build/smoke validated

Core source now declares the remaining existing properties and methods:
byteLength, isEmpty, toLower, trim, trimStart, trimEnd, endsWith, and contains.
Together with length, startsWith, and toUpper, these use generated direct
bindings in the opt-in core-first path. Default/legacy registration calls the
same native implementations rather than retaining separate method bodies.
The existing string indexer stays natively registered and unchanged.

Unicode casing/whitespace, case-sensitive searches, embedded nulls, owned
string results, and exact UTF-8 fault messages are preserved. byteLength and
isEmpty still operate on malformed UTF-8; searches still validate both operands
even for empty searches. No additional public string API, constructor/setter
policy, comparison operation, or default bootstrap change was introduced.

Existing concept probes and negative-contract stubs were kept consistent with
the expanded interface, and the core consumer case now includes the migrated
members. Unit execution remains paused.

Validation completed:

- Used MSVC only: one nomad-language production build and one focused host smoke
  compilation. No GCC build or unit-target rebuild was performed.
- The smoke passed with default and explicit core-first startup. It exercised
  properties, Unicode casing/trimming, null-containing/case-sensitive searches,
  empty searches, malformed receivers/arguments, raw properties on malformed
  input, returned text outliving its VM, and whole-scope object cleanup. Compiled
  source also exercised the unchanged Unicode string indexer.
- The affected core binding inventory is current. Generated TextMate output is
  unchanged. Refreshed strict MkDocs and the whitespace check passed.
- Owned smoke artifacts were removed. Unit/negative-contract runners,
  other platforms, and gameplay were not run.

Stop for review. Next review switching normal startup to core-first and removing
the temporary legacy string declarations, while retaining shared compilation
for optional modules and explicit failure/ownership contracts for standalone
hosts. Foreign indexer syntax, constructor/setter support, and comparison remain
separate decisions. Resume deferred unit validation only with approval.

##### Single core-initialized Runtime factory: implemented; MSVC build/smoke validated

The user clarified the intended contract: one public Runtime::create that also
initializes compiled-in core, without loading core as a DLL. This supersedes
the earlier opt-in/explicit-public-bootstrap alternatives.

Runtime::create allocates private bare state, registers/compiles/binds embedded
core outside the constructor, and returns only after success. Failure unwinds
the owning reference rather than returning a partial Runtime. The public
createForBootstrap factory, bool constructor mode, and handwritten legacy string
registrations are removed. A narrowly scoped private analysis path lets the
binding generator analyze core declarations without first declaring them twice;
it returns only binding metadata, not a second public Runtime creation API.

ModuleHost and standalone hosts use the same ready-to-use factory. Optional
module scripts still compile together. Core setup does not run application
initializers or entry points, and repeated core registration is harmless.
The metadata-only core script entry remains uncompiled, so executable function
discovery continues to exclude it. The native string indexer is unchanged.

A coupled native-member documentation issue was fixed: foreign accessor-backed
properties are now classified as native alongside legacy native properties.
This preserves highlighting for length/byteLength/isEmpty after their default
registration switches to the source interface. Editor grammar was regenerated.
Directly related tests and embedding/language documentation were updated.

Validation completed:

- MSVC-only nomad-language builds passed; no GCC or unit-target build/run.
- An ordinary host smoke ran from an empty directory: ready string bindings,
  idempotence, multiple runtimes, shared/reopened hubs, format strings, deferred
  once-only application initialization, metadata-only core entry, no-module
  ModuleHost analysis, and whole-scope object cleanup passed.
- The real package-smoke project passed nomad check using its optional modules.
- All six retained binding inventories are current, including core generation.
- Native accessor property highlighting was checked in regenerated grammar.
  Refreshed strict MkDocs and the whitespace check passed.
- Owned smoke artifacts were removed. Unit/lifecycle/negative-contract runners,
  other platforms, and gameplay remain deferred.

Stop for review. Next agree a generic source declaration for foreign indexers
before migrating the remaining native string indexer. Keep constructor/setter
support, new comparison behavior, and animation catalog/sorting work separate.
Resume unit execution only after approval.

##### GCC unit recovery after default core initialization

The user approved resuming the unit suite with GCC and removing the redundant
core string-declaration precheck. Core registration remains idempotent.

Foreign class properties backed by native accessors now participate in native
member lookup, enumeration, and qualified-name conflict checks. Editor completion
collects each property once. Host property metadata remains available through
getProperty; foreign accessors do not fabricate legacy NativePropertyInfo.

Existing fixtures now account for initialized core declarations and metadata-only
script entries. Lifetime assertions still check exact object counts, including
intentionally live wrappers and closures. The uppercase result fixture uses
distinct script and function names so it invokes the intended function.

GCC nomad_test builds passed, and all 10 unit CTest groups passed. Focused
validation also covered native metadata, callable catalogs, source/bytecode
lookup, qualified-name conflicts, and all 37 language-server cases. No MSVC build
or new language feature was included in this recovery. Documentation staging was
refreshed with the existing GCC tools; strict MkDocs and whitespace checks passed.

##### Generic read-only foreign indexer POC

The user approved `foreign prop [index:int]:string` as a class-scoped,
read-only declaration, with a generic POC before migrating string.

The declaration uses an ordinary required native getter callable and the
existing indexer execution path. Parameter/value types, index-count lookup,
receiver/index evaluation order, and member visibility retain their existing
contracts. No new VM instructions or named Nomad helper method are introduced.

The existing generator supplies the getter's native binding contract and C++
invocation wrapper. Ordinary module implementations define
invokeGetIndexedValue; direct native objects implement getIndexedValue with the
caller VM. Missing implementations remain link errors. Core string source and
its handwritten indexer registration are deliberately unchanged.

Validation completed with GCC only:

- The compiler/generator and nomad_test targets built successfully.
- Focused cases and both language/binding CTest shards passed, including
  compiled and interpreter reads, generated invocation, multiple index counts,
  exact operand order, visibility, invalid signatures, and read-only errors.
- The native build-contract integration passed ordinary Nomad execution with
  11 expectations and the missing-indexer-definition link failure. The existing
  negative-contract cases and recovery build also passed.
- All six retained binding inventories are current. Refreshed strict MkDocs
  and whitespace checks passed. No MSVC build or gameplay validation was run.

Stop for review. After review, migrate the string indexer to this path
while preserving Unicode code-point indexing, bounds faults, and read-only
behavior. Constructor/setter support and comparison/catalog work remain separate.

##### Source-declared string indexer

The user approved migrating the existing string indexer after the generic
read-only POC. Core now declares foreign prop [index:int]:string and binds it
through the generated direct-native interface.

The existing Unicode implementation moved to
NomadStringObject::getIndexedValue with the caller VM. It retains code-point
indexing, embedded nulls, invalid-UTF-8 faults, negative/out-of-range diagnostics,
and read-only behavior. No decoding algorithm, opcode, or named Nomad method
was added. The unused NativeMembers registration function and files were
removed rather than retained as compatibility APIs.

Core bindings were regenerated. Focused coverage verifies the source getter is
bound, compiled cross-module indexing, and generated C++ reads of null and
non-BMP code points.

Validation completed with GCC only:

- The nomad_test and nomadc targets built successfully.
- All 18 focused cases and 364 assertions passed, covering core bootstrap,
  generated host calls, Unicode chains, bounds/UTF-8 faults, and read-only access.
- The language, binding, remaining-runtime, and tooling CTest shards passed.
  The native build-contract integration passed, including ordinary runtime
  execution and the retained missing/wrong implementation checks.
- Core binding freshness and refreshed strict MkDocs passed. Regenerated
  TextMate output is unchanged. Whitespace checks passed.
- No MSVC build, other-platform execution, or gameplay validation was run.

Stop for review. The string interface is now fully declared in
core source. Further direct-native constructor/allocation and setter contracts,
or comparison/animation-catalog behavior, require separate discussion.

##### Integer code points from string indexing

The user requested changing the string indexer result from a one-code-point
string to int. Core now declares foreign prop [index:int]:int, and both native
and generated host calls return NomadInteger. Generic indexers on other types
retain their declared result types.

String indices still count Unicode code points, not bytes or grapheme clusters.
Embedded nulls return zero. Invalid UTF-8, negative/out-of-range indices, and
read-only assignment retain their existing errors. No character-to-string API
is included; that remains a later decision.

Core bindings, affected fixtures, exact Unicode-value checks, ordinary Nomad
string tests, and public documentation are updated.

Validation completed with GCC only:

- The nomad_test, nomadc, and nomad-runtime targets built successfully.
- All 19 focused cases and 399 assertions passed. Exact values cover ASCII,
  embedded nulls, combining marks, non-BMP characters, and U+10FFFF, with the
  existing bounds, UTF-8, interpreter-recovery, and read-only checks retained.
- The ordinary Nomad suite passed all 136 cases and 619 expectations.
- Language/binding CTest shards and native build-contract integration passed.
- Core binding freshness and refreshed strict MkDocs passed. Regenerated
  TextMate output is unchanged. Whitespace checks passed.
- No MSVC build, other-platform execution, or gameplay validation was run.

Stop for review. Character-to-string conversion is not implemented.

##### Direct-native constructor allocation POC

The user approved extending direct-native bindings with an exact static
Native::create(VirtualMachine&, arguments...) returning Native*. The factory
transfers one owned reference to a non-null object, with the caller VM passed
explicitly and never retained.

The generator binds declared foreign init overloads through the existing native
constructor execution and argument marshalling paths. Null results use the same
failure contract as ordinary foreign constructors. Existing member binding,
ownership, language syntax, and VM instructions are unchanged. Core string
declarations do not gain constructors.

The test class uses an explicit native-backed BindingModel rendered through the
existing public generator API. Automatic discovery of arbitrary native class
factories during module analysis is not added by this POC.

Validation completed with GCC only:

- The nomad_test target built successfully. Focused generation checks and the
  complete binding CTest shard passed.
- The native build-contract integration passed. The POC compiles and executes
  default/parameterized factories, compiled Nomad construction, embedded-null
  arguments, single-reference transfer, null rejection, exception cleanup, and
  recovery. Missing factories, wrong return/VM/string parameter types fail
  compilation; a declared factory without a definition fails linking.
- The existing native negative contracts and recovery build still pass.
  All six retained binding inventories are current with unchanged output.
- Refreshed strict MkDocs and whitespace validation passed. Owned failed-test
  scratch was removed. No MSVC build or gameplay validation was run.

Stop for review. Next agree how module analysis obtains native class metadata
before migrating a production factory-backed class. Keep string construction,
code-point conversion, and setter/allocation extensions separate.

##### Source-only analysis of foreign class interfaces

The user approved describing foreign classes from source during analysis when
no real native metadata factory is registered. Registered factories, including
the canonical string descriptor, retain precedence and failure behavior.

The shared compiler declaration path now creates analysis-only reference-class
metadata. Executable compilation and initialization reject these descriptors;
execution still requires actual factories and native bindings. No native DLL is
loaded, native object instance allocated, source parser duplicated, or Runtime
factory added.

Binding generation classifies these interfaces as native-backed and uses the
existing direct-native generator. Dependency interfaces remain owned by their
modules. The constructor POC now generates its bindings from an ordinary module
and source files with nomad generate-bindings, then loads those same sources for
execution with its real native factory. Its handwritten model and fixture
generator executable are removed.

Validation completed with GCC only:

- The test target and affected CLI/runtime/language-server consumers built.
  Eight focused cases and 126 assertions passed for analysis-only interfaces,
  factory precedence/failures, dependency metadata, editor support, and core.
- Language, binding, and tooling unit shards passed. Compiler-export and LSP
  process checks passed. The native build-contract integration passed normal
  CLI generation, runtime construction, and all retained negative contracts.
- The ordinary Nomad suite still passes all 136 cases and 619 expectations.
- Older collection-chain fixtures were corrected to expect the approved
  integer string code points, including a stale C++ string-pointer assertion.
  Collection behavior and existing ownership checks were preserved.
- All six binding inventories are current. Regenerated grammar is unchanged.
  Refreshed strict MkDocs and whitespace checks passed; crash scratch was
  removed. No MSVC build or gameplay validation was run.

Stop for review. Next select and discuss one production native class migration.
String constructors, code-point conversion, and further language/ownership
changes remain separate.

##### Production Texture direct-native bindings

The user approved Texture as the first production native class migration:
four read-only properties, no public constructor, and unchanged resource
loading, GPU ownership, and shutdown invalidation.

The source interface is now foreign class Texture without a dummy private
constructor. The native object supplies its metadata descriptor and exact
caller-VM getter overloads through the existing generated direct-native path.
The Game registers the real factory during setup and its module binds the
getters during the existing Parse phase. Standalone hosts retain
bindGameTypes after compiling their declarations.

Handwritten Texture forwarding implementations are removed. The existing
native getters, resource manager, GPU allocation, retained references, and
invalidation behavior remain unchanged. Game bindings are regenerated.

Validation completed with GCC only:

- The nomad_test target built the native descriptor, generated bindings, and
  affected consumers successfully.
- All six focused cases passed: standalone factory registration, direct getter
  calls, retained native identity, read-only/no-constructor enforcement, packed
  texture ownership, transient release, and shutdown invalidation.
- The complete binding, tooling, and game startup/resource CTest shards passed.
  The real package-smoke project passed its normal module-loading check.
- Game binding freshness and refreshed strict MkDocs passed. Regenerated
  TextMate output is unchanged. Whitespace checks passed.
- Resource checks were headless. No MSVC build or gameplay run was performed.

Stop for review. Next discuss migrating PhysicsWorld to the production
direct-native constructor path, keeping collision callbacks and ownership
contracts intact.

##### Production PhysicsWorld direct-native bindings

The user approved the next production increment after Texture. PhysicsWorld is
now a foreign class with the same two-float constructor, read-only valid
property, step, forEachCollision, and destroy methods.

The native type supplies its descriptor and exact caller-VM factory/member
signatures. Game initialization registers its real metadata factory alongside
Texture, and existing module/standalone binding paths bind the generated entries.
Handwritten PhysicsWorld forwarding implementations are removed.

Collision enumeration retains the existing complete snapshot before dispatch,
group ordering, typed collision values, and error propagation. It uses the
caller VM without retaining it. Box2D ownership, body retention, finite
gravity/timestep validation, four substeps, and repeated destruction are
unchanged. No VM instruction, language rule, or additional state was introduced.

Game bindings and directly affected standalone-host documentation are updated.

Validation completed with GCC only:

- The nomad_test target built the native descriptor, direct constructor/member
  bindings, and affected consumers successfully.
- All 14 focused cases and 172 assertions passed, including native constructor
  ownership, invalid-gravity cleanup, collision snapshots across callback
  mutation, callback error recovery on different VMs, body/world lifetime,
  Box2D substeps, and scene physics.
- The complete binding, tooling, game callback, and game startup/resource CTest
  shards passed. The package-smoke project passed normal module loading.
- Game binding freshness and refreshed strict MkDocs passed. Regenerated
  TextMate output is unchanged. Whitespace checks passed.
- No MSVC build, other-platform execution, or gameplay run was performed.

Stop for review. Next discuss migrating PhysicsBody, including typed geometry
arguments and shape-token methods, through the same production direct-native path.

##### Production PhysicsBody direct-native bindings

The user approved the next increment after PhysicsWorld. PhysicsBody is now a
foreign class with its existing world/body constructor, read-only state
properties, transform/velocity methods, shape-token APIs, and destroy method.

The native type supplies its metadata descriptor and caller-VM factory/member
signatures. Game initialization and existing compilation hooks register and
bind the real native type alongside Texture and PhysicsWorld. Standalone hosts
register its factory before compiling and retain bindGameTypes afterward.
Handwritten PhysicsBody forwarding implementations are removed.

Generated geometry snapshots convert through the same native geometry and
shape-token paths. Existing world retention, shape ownership, contact-event
checks, validation, and destruction behavior are unchanged. A fabricated
non-native world is rejected by the existing constructor's live-world check.
No new VM instructions, syntax, state, or argument restrictions are added.

Game bindings, focused production coverage, and host documentation are updated.

Validation completed with GCC only:

- The nomad_test target built the native descriptor, direct constructor/member
  bindings, and affected consumers successfully.
- All 14 focused cases and 199 assertions passed. Generated geometry arguments
  preserve local shape coordinates, sensor/filter settings, tokens, and contact
  event configuration. Constructor failures release ownership; bodies retain
  their worlds until destruction. Existing native validation, collision
  snapshots, callback recovery, and scene physics remain covered.
- The complete binding, tooling, game callback, and game startup/resource CTest
  shards passed. The package-smoke project passed normal module loading.
- Game binding freshness and refreshed strict MkDocs passed. Regenerated
  TextMate output is unchanged. Whitespace checks passed.
- No MSVC build, other-platform execution, or gameplay run was performed.

Stop for review. Next review Font's existing native API and lifetime contracts
and agree the source-interface migration scope before implementing it.

##### Opaque source-declared Font interface

The user approved moving only Font's existing opaque interface to foreign class
Font, without properties, methods, or a constructor. Native loading, text
measurement/rendering, ownership, and shutdown behavior remain unchanged.

The generator now supports memberless native-backed declarations and keeps
dependency factory registration owned by the declaring module. A real FontType
descriptor is registered before source compilation. The existing game.loadFont,
legacy setText functions, and legacy text.font variables register during Parse
after the source type is available. Their signatures and implementations are
preserved; no deferred-type mechanism or new runtime is introduced.

Standalone hosts use registerFontFunctions from their Parse hook. Production
and focused fixture code reuse the existing declaration and binding paths.
The font lifetime test loads through the actual game.loadFont API and retains
the same native object through Game shutdown.

Validation completed with GCC only:

- The generator and nomad_test targets built successfully.
- All eight focused cases and 170 assertions passed: memberless binding
  generation, dependency ownership, staged signatures, opaque source access,
  real game.loadFont execution, entity retention, and safe release after shutdown.
- The complete binding, tooling, remaining-runtime, game callback, and game
  startup/text CTest shards passed. The package-smoke project passed its normal
  module-loading check.
- All six binding inventories are current. Refreshed strict MkDocs and whitespace
  checks passed. Regenerated TextMate output is unchanged.
- No MSVC build, other-platform execution, or gameplay run was performed.

Stop for review. Next review Audio's existing native interface and
callback/lifetime contracts before migration.

##### Audio state and non-callback playback bindings

The user approved migrating Audio's state properties and non-callback playback
operations first. The foreign class declares writable volume, read-only playing/
paused/looping, and play/playLoop/pause/resume/stop, without a constructor.

The real native descriptor and generated direct bindings reuse AudioObject's
existing track, clamping, playback, and shutdown behavior. VM-taking entries
retain the existing detached-resource fault and do not retain the caller VM.
Handwritten registrations for migrated members are removed.

game.audio.load and Audio.playOnceThen register during the existing Parse phase.
Completion capture and dispatch remain on their existing Game-managed native
path, including scene/entity IDs, cancellation, and callback collection. Music
completion code is unchanged. No new callback signature, context ownership,
delegate, or VM instruction is introduced by this partial migration.

Game bindings, standalone fixtures, and directly affected host documentation are
updated.

Validation completed with GCC only:

- The nomad_test target built the descriptor, generated bindings, and affected
  consumers successfully.
- All 18 focused cases and 236 assertions passed, including scripted playback/
  state, generated host reads/actions, detached-resource faults, live-instance
  ownership, natural completion, cancellation, and music behavior.
- The complete binding, tooling, remaining-runtime, game callback, and game
  startup/text CTest shards passed. The package-smoke project passed normal
  module loading.
- Game binding freshness and refreshed strict MkDocs passed. Regenerated
  TextMate output is unchanged. Whitespace checks passed.
- No MSVC build, other-platform execution, or gameplay run was performed.

Stop for review. Next discuss the completion binding/context contract before
source-declaring playOnceThen. Its current Game-managed implementation remains
in place.

##### Generated hub singleton and Game font-loader POC

The user approved reusing the current per-Runtime hub registry, source member
collection, Parse-phase binding, and once-only Nomad initialization. Generated
bindings supply the singleton skeleton; native code supplies its implementation
and constructor dependencies. No binding manifest configuration, process-global
hub state, new Nomad constructor, or separate initialization framework is added.

Runtime registration accepts an owned Hub subclass and retains the same instance
when source reopens its namespace. Replacement is rejected, derived destruction
is virtual, and variable storage remains shared with the existing context table.
Generated HubInstance classes supply construct-once registration, instance lookup,
and typed virtual foreign-member placeholders.

Game registers its native GameHub before compilation. The new game source
declares only the existing loadFont function for this POC. Its normal required
foreign implementation entry dispatches to the singleton, which borrows the
engine and retains no VM. Native font loading and reference transfer are unchanged;
Game teardown detaches the borrowed engine so retained hub access fails explicitly.

The other hub implementations retain their existing generated binding paths.
Affected inventories, selective source fixtures, and public host documentation
are updated.

Validation completed with GCC only:

- The generator and nomad_test targets built successfully.
- Focused cases verify shared hub identity/storage, once-only initialization,
  virtual destruction, singleton registration/lookup, native font loading,
  preserved font references, and failure after Game teardown.
- Both Game-first and Runtime-first teardown are covered. Singleton destruction
  clears the engine's borrowed pointer when the registry ends first, matching
  ModuleHost's existing cleanup order.
- All ten unit CTest shards and the native binding build-contract integration
  passed. The ordinary Nomad suite passed 136 cases and 619 expectations.
- The real package-smoke project passed normal module loading. All six retained
  binding inventories are current; regenerated grammar is unchanged. Refreshed
  strict MkDocs and whitespace validation passed.
- No MSVC build, other-platform execution, or gameplay run was performed.

Stop for review. Next expand the source game hub by one existing
API family, then revisit Audio factory/completion wiring through the singleton.

##### Owning native hub adapter POC

The user approved replacing the virtual hub skeleton/borrowed Game model with
class-style native delegation and aggregation: Runtime owns the registered game
Hub, and the generated concrete adapter owns Game.

Generated HubInstance<Native> adapters use exact compile-time native signatures,
existing argument/result marshalling, and a factory returning unique_ptr<Native>.
The registered instance is published before native setup so it can be reopened
without recursive ownership. No manifest selection, native member virtual
interface, process singleton, or shared invalidation record is introduced.

Game implements loadFont directly. The handwritten GameHub forwarding class,
Game friendship, raw hub back-pointer, and reciprocal destructor callbacks are
removed. Module callbacks borrow Game; the game module wires the existing module
callback table to the generated native binder instead of the static implementation
entry points. Scope remains game.loadFont; other APIs and Audio completions are
not migrated.

Explicit hub shutdown destroys native state while preserving registered
metadata. Module shutdown runs before VM teardown, and Runtime destruction
provides shutdown before constants and metadata disappear. Nomad variable
initialization retains its original once-only path.

Validation completed with GCC only:

- The language/generator, nomad_test, CLI, and runtime targets built.
- Six focused cases and 146 assertions passed, covering direct signatures,
  shared singleton identity/storage, once-only initialization, real font
  loading, explicit shutdown, and native texture invalidation during Runtime
  teardown.
- The native build-contract integration passed generated property/function
  delegation and two new wrong-native-signature compilation failures, alongside
  the retained constructor, missing-definition, and recovery contracts.
- All ten unit CTest shards passed. The ordinary Nomad suite still passes
  136 cases and 619 expectations.
- The package-smoke project passed normal module loading. All six binding
  inventories are current; regenerated grammar is unchanged. Refreshed strict
  MkDocs and whitespace checks passed. Integration scratch was cleaned.
- No MSVC build, other-platform execution, or gameplay run was performed.

Stop after the POC for review before expanding the game hub or changing Audio
factory/completion semantics.

##### Source game image loader

The next approved increment extends the owning game hub with its existing
loadImage API. Its source declaration keeps the string argument and integer
return type; generated direct binding calls Game::loadImage with the caller VM.
The old native registration is removed rather than retained as a second path.

The loader still appends .png and registers a new texture for each call,
including repeated names. Texture IDs, native ownership, missing-file errors,
and recovery after a failed load are unchanged. No texture-valued return,
cache, lifecycle redesign, or Audio change is introduced.

Focused coverage uses the normal game module and Nomad functions to load a real
PNG twice, check distinct consecutive integer IDs, fail on a missing image, and
load again. Native assertions inspect the resulting texture metadata and
confirm failed loads do not allocate a catalog entry. The existing headless
compiler test now also resolves game.loadImage.

Validation completed with GCC only:

- The nomad_test, CLI, and runtime targets built successfully.
- Three focused cases and 87 assertions passed, including real source image
  loading/error recovery, headless API compilation, and existing font lifetime
  behavior.
- The game startup/text, binding, and tooling CTest shards passed together.
- The ordinary Nomad suite passed 136 cases and 619 expectations. The
  package-smoke project passed normal module loading.
- Game binding freshness, refreshed strict MkDocs, and whitespace checks passed.
  Regenerated TextMate grammar is unchanged.
- No MSVC build, other-platform execution, or gameplay run was performed.

Stop after this increment for review. Next discuss the Audio factory/completion
context contract through the owning singleton before source-declaring those
remaining APIs.

##### Source game Audio factory

The user selected game.loadAudio to align with loadFont and loadImage. The
source game hub now declares that factory, and generated direct delegation
calls Game::loadAudio on the existing hub-owned Game. The old game.audio.load
registration is removed rather than retained as an alias.

The factory preserves extensionless dotted preloaded resource names,
independent Audio instances/tracks, shared reference identity, unavailable
playback faults, and missing-resource errors. Native references are transferred
through the existing typed Audio wrapper. No Audio constructor, private factory,
new generator capability, second Game owner, or lifetime record is introduced.

Completion callbacks retain their current captured Game, scene/entity IDs,
main-thread dispatch, and cancellation. Audio.playOnceThen and music completion
registration are unchanged. Standalone audio script fixtures now use the same
owning Game hub; selective font/compiler fixtures include the Audio declaration
required by the Game hub's new factory signature.

Focused coverage loads through ordinary Nomad functions and the generated C++
hub handle, checks distinct instances and shared aliases, fails and recovers
without leaking instances, and verifies retained Audio and factory access after
hub shutdown. Existing script control and unavailable-playback coverage use the
new public name.

Validation completed with GCC only:

- The nomad_test, CLI, and runtime targets built successfully.
- Seven focused cases and 123 assertions passed, covering the source/generated
  factory, aliasing, instance release, failure recovery, shutdown, unavailable
  playback, existing completion/cancellation, and font/image/compiler behavior.
- The Audio, game startup/text, binding, and tooling CTest shards passed together.
- The ordinary Nomad suite passed 136 cases and 619 expectations. The
  package-smoke project passed normal module loading.
- Game binding freshness, refreshed strict MkDocs, and whitespace checks passed.
  Regenerated grammar explicitly includes game.loadAudio and excludes
  game.audio.load.
- No MSVC build, other-platform execution, or gameplay run was performed.

Stop after this factory increment for review. Next discuss the source/native
callable signature for Audio.playOnceThen, then source-declare it while
preserving the existing Game-context capture and completion/cancellation
contract.

##### Audio completion signature review

The user selected a named AudioCompletion delegate with no parameters and a
void result. Audio.playOnceThen will accept that callback signature while
retaining the existing Game/closure/scene/entity capture, native dispatch, and
cancellation behavior. The signature and method migration are not implemented
yet.

Documentation support comes first: current source foreign declarations create
empty method and parameter documentation, so removing the C++ completion
registration now would lose generated API help. The first documentation
increment should cover callable descriptions and parameter help before moving
Audio.playOnceThen into source.

The user selected ## documentation comments with --- section separators,
parameter-name labels without tags, and unlabelled return text. Blank ##
lines remain Markdown paragraph breaks. Parameterless callables omit the
parameter section.

##### Source callable documentation

The first documentation increment collects descriptions, named parameter
help, and return text from contiguous ## comments before callable declarations.
Exact --- lines delimit sections; other blank lines and Markdown remain part
of the documentation. Parameter labels accept whitespace around the colon.

Ordinary functions, class/struct methods and constructors, and foreign
callables use the same metadata path. Generic foreign specializations preserve
their declaration's documentation. Existing C++-registered documentation remains
unchanged, and no runtime instructions or execution behavior are added.

The API reference, editor hover, and signature help expose the source
descriptions, parameter help, and return text. The current Game loaders now
carry their public documentation in game.nomad. Type/property documentation,
Audio completion, Image-return migration, and Game lifecycle simplification
remain separate increments.

Focused coverage verifies Markdown paragraphs, section boundaries, whitespace,
parameterless callables, source/native members, generic specialization
metadata, diagnostics, editor help, and unchanged script execution.

Validation completed with GCC only:

- The language, nomad_test, CLI, runtime, and LSP targets built successfully.
  The initial configure stopped on the changed game source fingerprint;
  regenerating its binding inventory resolved that check before compilation.
- Five focused cases and 172 assertions passed, covering Markdown and named
  sections, parameterless callables, source/native members and constructors,
  generic specialization metadata, diagnostics, editor help, and unchanged
  script execution.
- The language, binding, tooling, and game startup/text CTest shards passed
  together. The ordinary Nomad suite passed 136 cases and 619 expectations.
- The package-smoke project passed normal module loading. Refreshed generated
  API documentation contains the source Game loader descriptions and parameter
  help, and strict MkDocs passed.
- Game binding freshness and whitespace checks passed. Regenerated TextMate
  grammar is unchanged.
- No MSVC build, other-platform execution, or gameplay run was performed.

Stop after this increment for review. Next source-declare AudioCompletion and
Audio.playOnceThen while preserving the previously agreed Game-context capture
and completion/cancellation contract.

##### Documentation list refinement

The user approved replacing the initial two-separator layout with one ---
separator after the callable description. Parameter documentation is a leading
dashed list using - name: labels. Indented lines continue the current
parameter, and blank lines may occur between entries or before return text.
The first non-blank, unindented non-parameter line starts the return description.
Once it starts, remaining text is ordinary Markdown, including lists.

Parameterless callables treat everything after the separator as return
documentation. A callable with parameters may also omit its parameter list.
Extra separators, duplicate entries, and unknown leading parameter names
produce explicit diagnostics.

Only source parsing, examples, and tests change. Callable metadata, API
generation, hover, and signature-help output retain their existing shapes.
The Game loader documentation uses the refined format.

The parser is built before migrating the Game source, then its retained
binding fingerprint is regenerated before building consumers. This avoids
using the old parser for the new format or bypassing CMake freshness checks.

Focused coverage includes immediate and blank-separated return text, blank
lines within parameter lists, indented nested lists, parameterless and
return-only documentation, and return lists that must not become parameter
entries. Existing native/generic and editor tests use the new format.

Validation completed with GCC only:

- The language/parser target built before the source migration. After
  regenerating the Game inventory, the nomad_test, CLI, and runtime targets built.
- Five focused cases and 176 assertions passed, including blank lines, immediate
  return text, nested parameter lists, return-only and parameterless
  documentation, diagnostics, and unchanged native/generic/editor metadata.
- The language, binding, tooling, and game startup/text CTest shards passed
  together. The ordinary Nomad suite passed 136 cases and 619 expectations.
- The package-smoke project passed normal module loading. Generated Game API
  documentation preserves separate parameter help and return descriptions;
  refreshed strict MkDocs passed.
- Game binding freshness and whitespace passed. Regenerated grammar is
  unchanged. No signature-help or callable metadata code was modified.
- No MSVC build, other-platform execution, or gameplay run was performed.

Stop after this refinement for review. Next resume the AudioCompletion and
Audio.playOnceThen source migration without changing Game-context capture or
cancellation.

##### Source Audio completion

The approved AudioCompletion signature is now declared in the Audio module
source: no parameters and a void result. Audio.playOnceThen is an ordinary
foreign method with source-owned description and parameter help. Generated
native bindings delegate to AudioObject's caller-VM method, without new compiler
rules or instructions.

The native method resolves the existing hub-owned Game from the caller Runtime.
Game's previous completion factory is shared by Audio and music and retains
only the closure and scene/entity IDs, not a VM. Dispatch still uses Game's
host VM, and missing scenes/entities still skip callbacks with warnings.
Playback, cancellation, and track shutdown are unchanged.

The obsolete Game::registerAudioFunctions API and its handwritten method
registration are removed, along with all direct callers. Existing generated
Audio binding handles registration during the normal Parse phase or standalone
binding setup. No second Game owner or lifetime record is introduced.

Focused coverage invokes the generated handle from a short-lived caller VM,
checks closure release after stop/restart/shutdown and detached-resource faults,
and runs ordinary Nomad callbacks with live and removed scene/entity contexts.
Existing native completion and music tests remain in place.

Validation completed with GCC only:

- The nomad_test, CLI, and runtime targets built successfully.
- Six focused cases and 79 assertions passed, including the generated handle
  after caller-VM destruction, natural completion, live/removed scene and entity
  contexts, closure release, cancellation, shutdown, and existing music behavior.
  Two fixture assertions were corrected to use an explicit host-call argument
  vector and the existing formatted LogEntry contract.
- All eight selected Audio, binding, tooling, remaining-runtime, game state,
  storage, callback, and startup/text CTest shards passed. The callback shard
  was rerun after replacing its stale game.audio.load assertion with the
  approved game.loadAudio API and absence of the old alias.
- The ordinary Nomad suite passed 136 cases and 619 expectations. The
  package-smoke project passed normal module loading.
- Refreshed generated API documentation contains the source method description
  and AudioCompletion parameter help; strict MkDocs passed. Game bindings are
  current, regenerated grammar exports AudioCompletion, and whitespace passed.
- No MSVC build, other-platform execution, or gameplay run was performed.

Stop after this increment for review. Next review the Image object and
Texture/resource boundary before changing game.loadImage's return type;
module-startup simplification remains a separate reviewed change.

##### Inline foreign property setters

The user approved replacing the multiline foreign setter spelling with
foreign prop name:Type set and foreign prop name:Type private set.
A declaration without a suffix remains read-only. The parser uses the existing
getter/setter metadata, visibility rules, native registration, and execution
paths; no new instructions or setter behavior are introduced.

Ordinary property setter bodies are unchanged, and foreign indexers remain
read-only. Obsolete next-line setters are rejected rather than retained as
another spelling. The Game Audio interface, retained foreign fixture, native
build-contract source, language/editor examples, and affected tests are migrated.
The generated grammar ends foreign properties at their header and highlights
inline setter suffixes.

The parser is built before changing retained module sources; their binding
inventories are regenerated before building consumers. Focused tests exercise
public assignment, private setter access through class methods, struct access,
hub setter privacy, malformed suffixes, obsolete syntax, and read-only indexers.

Validation completed with GCC only:

- The language/parser, nomad_test, CLI, and runtime targets built successfully.
- Eight focused cases and 120 assertions passed, covering public/private native
  setters, struct execution, hub privacy, invalid and obsolete syntax,
  read-only indexers, generated bindings, highlighting, and Audio controls.
- The native build-contract integration passed its runtime delegation and
  negative compilation/linking cases and cleaned its scratch workspace.
- The language, binding, tooling, remaining-runtime, and Audio CTest shards
  passed together. The ordinary Nomad suite passed 136 cases and 619 expectations.
- The package-smoke project passed normal module loading. Both migrated binding
  inventories are current; regenerated grammar uses single-line foreign
  properties and inline setter highlighting. Refreshed strict MkDocs and
  whitespace checks passed.
- No MSVC build, other-platform execution, or gameplay run was performed.

Stop after this syntax increment for review. Next finish class/property
documentation collection and transfer remaining descriptions for
source-declared APIs from C++, preserving generated API output and editor hover.

##### Source class and property documentation

The next approved increment collects adjacent ## Markdown on ordinary and
foreign classes, structs, and properties, including hub properties and foreign
indexers. It reuses the existing comment extraction and paragraph preservation.
Types/properties treat the entire block as plain Markdown; callable
description/parameter/return sections are unchanged.

TypeManager retains descriptor ownership. Source documentation replaces native
type defaults only when a comment block is present; undocumented declarations
leave existing metadata intact. The metadata setters do not change descriptor
identity, storage layout, visibility, or execution.

The remaining Audio and Font native class descriptions move from their C++
descriptors into Nomad declarations. The core string, Game native resources,
and system metadata interfaces carry their type/property/method descriptions
in source. APIs still declared only in C++ retain their existing documentation;
no new native API migration is hidden in this increment.

Existing API output and editor hover consume the populated metadata. Hub
property API output now includes its description. Focused coverage checks
ordinary class/struct/hub documentation with unchanged execution, native
factory defaults versus source-only analysis, foreign properties/indexers,
private documentation exclusion, and source/native type/property hover.

Validation completed with GCC only:

- The language/parser, nomad_test, CLI, runtime, and LSP targets built. A missing
  StructType include in the new test was corrected before the successful build.
- Seven focused cases and 191 assertions passed, covering Markdown metadata,
  ordinary class/struct/hub execution, native defaults and source-only analysis,
  foreign properties/indexers, private documentation exclusion, editor hover,
  real core string documentation, and preserved Audio/Font descriptions.
- The language, binding, tooling, remaining-runtime, Audio, and game startup/text
  CTest shards passed together. The ordinary Nomad suite passed 136 cases and
  619 expectations.
- The package-smoke project passed normal module loading. Generated API output
  contains the source-owned class, property, and method descriptions, including
  system hub properties. Refreshed strict MkDocs passed.
- All six retained binding inventories passed freshness checks. Regenerated
  grammar is unchanged, and whitespace checks passed.
- No MSVC build, other-platform execution, or gameplay run was performed.

Stop after this increment for review. Next review the Image/Texture contract
before changing game.loadImage's return type; Game module-startup simplification
remains a separate reviewed change.

##### Native-backed Image return

The user approved reusing the existing native Texture as Nomad Image rather
than adding a second wrapper or copying resource state. The source type is
renamed from Texture to Image, including Sprite's texture parameter; the native
Texture implementation and Sprite's texture member name are unchanged.

Image keeps the existing read-only name, width, height, and valid properties
and declares no constructor. game.loadImage now returns an Image. The native
TextureManager registration returns a strong reference to the resource held in
its existing catalog instead of exposing an integer ID.

The loader still appends .png, creates a separate resource for every call, and
reports missing-file errors without partial catalog registration. Script and
generated host handles reference the same native Texture. Game shutdown
invalidates GPU access while retained name/dimension metadata remains readable;
no handle retains Game or its renderer.

Generated registrations and directly dependent native/host consumers use Image.
Selective source fixtures include the Image declaration needed by the Game hub.
Source tests cover metadata and alias return, repeated loads, failure recovery,
and post-shutdown faults; generated host invocation and existing Sprite/resource
ownership tests verify native identity and compatible bindings.

Validation completed with GCC only after resolving the build-input blocker:

- The previously missing Boost sources were present when work resumed. System
  CMake reconfigured the existing GCC/Ninja tree successfully using its cached
  dependencies with updates and population disabled. Dependency versions and
  vendored sources were not changed.
- The nomad_test, CLI, and runtime targets built successfully.
- Three dependent fixtures were completed: construction rejection now names
  Image, the Sprite mutation script accepts Image, and resource compilation
  skips the Image declaration when an earlier fixture already compiled it.
- Eight focused cases and 190 assertions passed, covering actual PNG loading,
  shared native identity, distinct repeated loads, failure recovery, read-only
  metadata, constructor rejection, Sprite use, and shutdown invalidation.
- All eight selected Audio, binding, tooling, remaining-runtime, game state,
  storage, callback, and startup/text CTest shards passed. The ordinary Nomad
  suite passed 136 cases and 619 expectations.
- The package-smoke project passed normal module loading. All six retained
  binding inventories are current. Generated API output returns Image, and
  regenerated grammar exports Image rather than Texture.
- Refreshed strict MkDocs and whitespace checks passed. No MSVC build,
  other-platform execution, or gameplay run was performed.

Stop after this increment for review. Next review Game module loading and
ordinary host compilation before removing special compilation hooks; do not
redesign that lifecycle in this Image increment.

##### Host-owned module pre-run POC

The user approved a host-first lifecycle: load/configure modules, compile
normally, invoke module pre-run, initialize Nomad scripts, run the main module,
then shut modules down before process exit.

ModuleCallbacks gains one optional preRun callback. The host invokes callbacks
once in dependency order before script initializers. A failed pre-run cannot
be restarted on the same host, and failure or a shutdown request prevents script
initialization and the main run callback. Analysis and documentation compilation
do not perform execution preparation. Shutdown ordering is preserved.

ModuleContext::compileScripts, ModuleCallbacks::prepareCompilation, the host
coordinator/trampoline, and Game::prepareScripts are removed. Compilation is
an ordinary host call; Game no longer runs it on a worker thread.
Game::loadSprites performs explicit staged resource loading/publication.

The Game module attaches its host VM in pre-run and loads application sprites
there. The existing shared module binding entry handles its source/native
binding instead of separate Game Parse/Completed callbacks. Ordinary compiler
extension hooks and existing exit/package/resource-check services remain
unchanged in this POC.

Resource publication remains atomic and precedes application initializers.
Compilation errors now stop before sprite loading, and resource errors occur
during pre-run rather than being combined with compiler failures. Direct native
fixtures compile, bind, and load sprites explicitly in that order.

Focused coverage checks ordering, once-only execution, pre-run failure/exit,
analysis and compiler-failure skipping, main-thread source Sprite construction,
and resources being available to application initializers.

Validation completed with GCC only:

- The nomad_test, CLI, runtime, and native modules built. The first test build
  exposed two incorrect native test registrations; their explicit integer
  return types and the affected ModuleContext aggregates were corrected before
  the successful build.
- Eight focused cases and 81 assertions passed, covering pre-run ordering,
  once-only execution, failure/exit guards, analysis/compiler-failure skipping,
  VM attachment, atomic Sprite publication, and resources before initializers.
- All ten selected CTests passed: eight affected unit shards plus the module/
  runtime integration and packaged graphical smoke tests.
- The ordinary Nomad suite passed 136 cases and 619 expectations. The
  package-smoke project also passed normal analysis compilation.
- Game binding freshness, refreshed strict MkDocs, and whitespace passed.
  Regenerated grammar is unchanged.
- No MSVC build, other-platform execution, or manual gameplay was performed.

Stop after the POC for review. Next review the remaining compiler-participation
API separately; do not broaden this increment into removing general compiler
extensions or splitting module/application compilation.

##### Unified configuration export refinement

The user selected a single configureModule export that configures the host
and supplies the preRun, run, and shutdown callbacks. The current separate
registerModule/getModuleBindings exports are to be consolidated; generated
binding registration belongs to configuration, not another module entry point.

The host creates, owns, and supplies the execution VM. The current POC already
uses the host-owned VM, but execution callbacks should receive it explicitly
rather than selecting it through a captured configuration context. Game borrows
that VM; it does not provide or own it.

The agreed lifecycle surface is Configure(host context), Pre-run(host VM),
Run(host VM, main module only), and Shutdown. Compiler extensions and optional
tooling capabilities are configuration concerns, not additional lifecycle
stages. The next implementation should consolidate the entry points and make
the host VM handoff explicit, updating generated bindings and native module
consumers together rather than retaining compatibility exports.

The refinement is implemented with one configureModule export and three
preRun/run/shutdown callbacks. Configuration supplies binding setup, optional
exit/resource/package services, and direct compiler-extension hooks.
The host invokes execution callbacks with its own VM explicitly; configuration
no longer exposes a VM pointer.

Generated module sources supply namespaced configureBindings helpers instead of
another export. Required native implementations, declaration-time binding,
post-compilation contract validation, and borrowed binding release remain
available through configuration. All native modules and affected fixtures use
the new ABI; no compatibility exports are retained.

Focused tests verify the absence of old exports, generated helper collision
checking, configured binding validation, explicit host-VM calls in pre-run and
run, existing compiler hooks, and the established lifecycle order.

Binding function pointers use the requested ModuleRegisterCallback,
ModuleReleaseCallback, and ModuleBindCallback aliases; release retains its
noexcept contract.

Validation completed with GCC only:

- The language/generator, native modules, nomad_test, CLI, and runtime targets
  built successfully. A later rebuild waited for an IDE test run to release the
  Windows test DLL rather than terminating that run.
- Nine focused cases and 136 assertions passed, including callback retrieval
  through configureModule, absence of old exports, binding state/release,
  explicit host-VM execution, configuration failures, and resource ordering.
- All eleven selected CTests passed: eight affected unit shards, native binding
  build contracts, module/runtime integration, and packaged graphical smoke.
  The tooling shard was rerun after updating its expected missing-system-hub
  diagnostic for the directly registered compiler hook.
- The ordinary Nomad suite passed 136 cases and 619 expectations. The
  package-smoke project passed normal module loading.
- All six binding inventories are current; regenerated grammar is unchanged.
  Refreshed strict MkDocs and whitespace checks passed. The native binding
  contract cleaned its scratch workspace.
- No MSVC build, other-platform execution, or manual gameplay was performed.

Stop after this increment for review before changing additional module or
compiler behavior. Next review the consolidated lifecycle and configuration
surface, then select the next remaining source Game API migration.

##### Module context and tool interfaces

The user approved separate C++ host/package tool interfaces and data contexts,
with the context/tool split implemented first. Binding support will become a
ModuleBindings interface in a separate reviewable increment.

The first increment is implemented:

- Module.hpp focuses on the configureModule export and the three returned
  preRun, run, and shutdown lifecycle callbacks. Context data, execution mode,
  tool interfaces, and binding callback definitions have focused headers.
- ModuleContext contains configuration, paths, arguments, and project metadata
  plus a borrowed ModuleHostTools reference. Host-owned tools provide borrowed
  Runtime/Compiler/Logger access, exit operations, and configuration of bindings,
  exit notifications, resource checks, and package handlers.
- ModulePackageContext contains package data plus a borrowed ModulePackageTools
  reference. Existing copying, writing, reservation, and exclusion operations
  are preserved through the interface; their implementations are not duplicated.
- LoadedModule no longer caches a pointer to its own binding table. Binding
  setup is owned by its tool implementation. Binding callback aliases remain
  isolated until the agreed binding-interface increment.
- Native modules, manual test contexts, package callers, and generated
  configureBindings helpers use the tools. Configuration still exposes no VM;
  the host supplies the execution VM explicitly to pre-run and run.
- Runtime/Compiler access in packaging and unavailable tool operations raise
  ModuleException. Tool operation failures propagate rather than becoming
  success-shaped results.
- Compiler binding/validation timing, once-only pre-run, failure/exit guards,
  reverse shutdown, callback destruction, and binding release before DLL unload
  retain their existing behavior.

Validation with GCC:

- Three relevant baseline CTests passed directly before building.
- The language/generator, native modules, nomad_test, CLI, and runtime targets
  built successfully. The first consumer build exposed one omitted tools
  argument in a package-context fixture; it was fixed and the rebuild passed.
- Focused binding state, explicit VM, pre-run ordering/failure, configured
  service/package, resource planning, and tool error cases passed.
- The ordinary Nomad suite passed 136 cases and 619 expectations.
- The real package-smoke project passed normal checking with sprite analysis.
- All six selected CTests passed: bindings, tooling, and remaining unit shards,
  native binding build contracts, module/runtime integration, and packaged
  graphical smoke.
- Documentation staging and strict MkDocs validation passed.
- All six binding inventories were regenerated and passed freshness checks.
- Changed-file whitespace checks passed.
- No MSVC build, other-platform execution, or manual gameplay was performed.

Stop for review after this increment. Next replace ModuleBindingCallbacks with
the approved ModuleBindings interface, keeping bind implementations, validate
generated contracts, and release borrowed binding state separate from lifecycle
callbacks and preserving their distinct timing.

##### Module binding interface

The user approved continuing with the binding-interface increment after review
of the context/tool split.

The increment replaces ModuleBindingCallbacks and its function-pointer aliases
with ModuleBindings, separate from the four lifecycle stages:

- Modules supply a module-owned implementation through
  ModuleHostTools::setBindings(ModuleBindings&). The host borrows it through
  binding release before library unload. Modules without binding support do not
  supply an instance.
- bindImplementations(Runtime&) remains a Parse-phase operation, after source
  declarations and before parsing bodies. registerBindings(Runtime&) validates
  generated contracts after successful compilation, including VM-less analysis.
- releaseBindings() remains noexcept and runs once following successful
  registration, after Runtime and callback teardown and before DLL unload.
  Binding implementations must not access the destroyed Runtime during release.
- Generated configureBindings helpers provide the interface automatically.
  Game supplies a dedicated implementation using its existing native resource
  member binding and generated contract registration/release operations.
- Pure virtual operations replace nullable callback validation. The obsolete
  callback table/header and aliases are removed rather than retained as shims.
- Focused native fixture cases exercise real source-declared foreign function
  binding, application/analysis ordering, post-callback release, and binding or
  validation failures preventing execution without releasing unregistered state.
- The host still supplies the execution VM to pre-run/run; no execution,
  compiler-sealing, package, or source-language behavior is added.

Validation completed with GCC only:

- The existing bindings and tooling CTests passed directly before changes.
- The language/generator, native modules, nomad_test, CLI, and runtime targets
  built successfully.
- Seven focused cases and 58 assertions passed, covering application/analysis
  interface dispatch and ordering, real foreign function execution, failure
  diagnostics, post-callback release, generated binding state between sessions,
  unchanged lifecycle order, and explicit host-VM execution.
- All five selected CTests passed: bindings and tooling unit shards, native
  binding build contracts, module/runtime integration, and packaged graphical
  smoke.
- The ordinary Nomad suite passed 136 cases and 619 expectations.
- The package-smoke consuming project passed normal checking and sprite
  resource analysis.
- All six regenerated binding inventories passed freshness checks. The removed
  callback table and aliases have no remaining code or public guide references.
- Refreshed documentation staging, strict MkDocs validation, and changed-file
  whitespace checks passed. Temporary build output was removed.
- No MSVC build, other-platform execution, or manual gameplay was performed.

Stop after this increment for review. The requested module-interface cleanup is
then complete within its approved scope. Next review the remaining dotted and
dynamic Game APIs and agree a small source class/hub migration, preferring Nomad
implementations and retaining native code only where host services or resource
ownership require it.

##### Source game master-volume property

After the module-interface cleanup, the remaining native APIs were reviewed.
Window APIs already use real object members, while the old input registrations
are commented out and are not an active migration family. Game scalar settings,
audio/music/debug services, and scene/entity-selection APIs still include active
dynamic registrations. Scene and selection semantics remain separate design
work.

The user approved migrating only game.volume in the next increment:

- Declare a documented writable foreign float property in the existing source
  game hub, retaining the spelling game.volume.
- Reuse the generated native-hub property binding and its existing VM-taking
  accessor convention. Game's typed accessors delegate directly to the existing
  AudioManager master-volume operations.
- Remove the replaced dynamic registration. Do not retain a compatibility
  alias, mirror state in Nomad, or add compiler/generator/VM functionality.
- Preserve the existing master-volume clamping, logging, and AudioException
  translation. The existing audio-action execution path is reused.
- Update the hub metadata regression from DynamicVariableId to PropertyId.
  Add focused coverage for compiled initializers/read/write/clamping, shared
  native/interpreter state, and access after native Game shutdown.
- Other settings, audio/music/debug families, ownership, module lifecycle, and
  scene/entity-selection APIs are unchanged.

Validation completed with GCC only:

- The existing audio and bindings CTests passed directly before implementation.
- Game bindings were regenerated; native modules, nomad_test, CLI, and runtime
  consumers built successfully.
- Six focused cases and 115 assertions passed, covering source master-volume
  initialization/read/write/clamping, shared native/interpreter state, shutdown
  failure, genuine PropertyId membership without a dynamic alias, and unchanged
  audio completion and source resource loading.
- All four selected CTests passed: audio, bindings, game startup, and packaged
  graphical smoke.
- The real package-smoke project passed normal checking and sprite analysis,
  exercising the source game declarations in VM-less analysis.
- The game binding inventory passed its freshness check. Editor grammar was
  regenerated from the updated source API.
- Refreshed API documentation and strict MkDocs validation passed. Changed-file
  whitespace checks passed; temporary build output was removed.
- No MSVC build, other-platform execution, or manual gameplay was performed.

Stop after this property for review. Next select another scalar setting such as
game.name/game.organization or game.clearColor, retaining its native consumers
without mirrored state. Nested service hubs and scene/selection remain later,
separately approved increments.

##### Source game identity properties

The user approved continuing with game.name and game.organization after the
master-volume property increment.

- Both are documented writable foreign string properties in the source game
  hub. The replaced dynamic registrations are removed without aliases.
- VM-taking Game accessors use the established native hub convention and
  delegate to the existing native accessors/state. There is no mirrored Nomad
  state, new identity validation, or change to state/save/debug path behavior.
- Focused coverage exercises source initialization, compiled reads/writes,
  string snapshots, live native/interpreter state, empty and embedded-null
  strings, genuine property membership, and failure after native Game shutdown.
- Direct-entry sprite fixtures use the existing owning game hub, as source hub
  property calls require that owner. They still execute through the ordinary
  Runtime and host-supplied VM; no separate test runtime is added.
- Clear color, audio/music/debug families, ownership, module lifecycle, and
  scene/entity-selection APIs are unchanged.

Validation completed with GCC only:

- Existing bindings and game-startup CTests passed directly before changes.
- Game bindings were regenerated; native modules, nomad_test, CLI, and runtime
  consumers built successfully. The first build found a const test wrapper used
  for setter calls; the wrapper was corrected and the rebuild passed.
- Eight focused cases and 100 assertions passed, covering source identity
  initialization, compiled/native/interpreter state, empty and embedded-null
  strings, snapshots, shutdown failures, property membership without dynamic
  aliases, direct-entry sprite preparation, queued-capture cleanup, and the
  previously migrated master-volume property.
- All three selected CTests passed: bindings, game startup, and packaged
  graphical smoke.
- The package-smoke consuming project passed normal checking and sprite
  analysis with the updated source properties.
- The game binding inventory passed its freshness check, and editor grammar
  was regenerated from the source API.
- Refreshed API documentation and strict MkDocs validation passed. Temporary
  build output was removed.
- No MSVC build, other-platform execution, or manual gameplay was performed.

Stop after this increment for review. Next migrate game.clearColor using its
existing native color state, then separately select the next nested service
family or scene/selection increment.

##### Source game clear-color property

The user approved continuing with game.clearColor after the identity-property
increment.

- Declare a documented writable foreign int property in the source game hub.
  Remove the replaced dynamic registration without a compatibility alias.
- VM-taking Game accessors reuse the existing Color state and native accessors.
  Preserve conversion to the low 32 bits of Rgba and non-negative packed RGBA
  reads, including negative and wider integer inputs.
- Focused coverage exercises source initialization, compiled conversion and
  snapshots, live native/interpreter state, generated access, transparent zero,
  genuine property membership, and failure after native Game shutdown.
- The native renderer still consumes the same clear-color state. No new color
  type, syntax, generator capability, VM instruction, or ownership is introduced.
- Audio/music/debug services and scene/entity-selection APIs are unchanged.

Validation completed with GCC only:

- Existing bindings and game-startup CTests passed directly before changes.
- Game bindings were regenerated; native modules, nomad_test, CLI, and runtime
  consumers built successfully.
- Six focused cases and 128 assertions passed, covering packed RGBA source
  initialization, negative and wider integer conversion, snapshots, live
  native/interpreter state, generated access, transparent zero, shutdown
  failures, property membership without a dynamic alias, and prior identity,
  master-volume, image-loading, and configured-entry behavior.
- All three selected CTests passed: bindings, game startup, and packaged
  graphical smoke.
- The package-smoke consuming project passed normal checking and sprite
  analysis with the source clear-color property.
- The game binding inventory passed its freshness check, and editor grammar
  was regenerated from the source API.
- Refreshed API documentation and strict MkDocs validation passed. Temporary
  build output was removed.
- No MSVC build, other-platform execution, or manual gameplay was performed.

Stop after this property for review. Next agree a bounded service-family slice,
starting with sound-effect volume and automatic-pause settings. Discuss how that
source hub binds its existing native owner before migrating the family; do not
introduce duplicated audio state or another Game.

##### Source sound-effect settings

After review, the user approved migrating only game.audio.volume and
game.audio.pauseAutomatically:

- Extend the existing game.audio namespace with two documented writable foreign
  properties in the game module source. Remove their dynamic registrations.
- Bind existing source property callable IDs through the Runtime's native
  callback API. Every call resolves the existing active Game through the caller
  VM and delegates to its existing AudioManager.
- Reuse existing volume clamping, AudioException-to-runtime-error translation,
  and automatic-pause behavior. No new Game, service instance, stored VM,
  ownership layer, duplicated audio state, or generator capability is added.
- Shared host binding paths and directly dependent fixtures use
  bindGameAudioSettings(Runtime&); source-only analysis still uses the normal
  module declarations and contracts.
- Focused coverage exercises source initialization, clamping, native/interpreter
  state, a short-lived caller VM, master/music independence, generated access,
  property metadata without dynamic aliases, and shutdown failures.
- Existing pauseAll/resumeAll/stopAll functions and music/debug services remain
  unchanged in this increment.

Validation completed with GCC only:

- Existing audio and bindings CTests passed directly before changes.
- Game bindings were regenerated; native modules, nomad_test, CLI, and runtime
  consumers built successfully.
- Eight focused cases and 133 assertions passed, covering source initialization,
  clamping, live native/interpreter state, a short-lived caller VM, master/music
  independence, generated access, shutdown failures, property membership without
  dynamic aliases, automatic pause, and existing sound/music behavior.
- All four selected CTests passed: audio, bindings, game startup, and packaged
  graphical smoke.
- The package-smoke consuming project passed normal checking and sprite
  analysis with the source sound-effect properties.
- The game binding inventory passed its freshness check, and editor grammar
  was regenerated from the source API.
- Refreshed API documentation and strict MkDocs validation passed. Temporary
  build output was removed.
- No MSVC build, other-platform execution, or manual gameplay was performed.

Stop after these two properties for review. Next move the existing three
sound-effect control function declarations and documentation into the same
source hub, preserving their native behavior. Music/debug remain separate
reviewed slices.

##### Source sound-effect controls

The user approved continuing with the existing pauseAll, resumeAll, and stopAll
declarations and documentation after the sound-effect settings increment.

- Declare the three parameterless void foreign functions and their documentation
  in the existing source game.audio hub. Remove the handwritten native
  declarations and documentation without compatibility aliases.
- Expand the shared binder to include controls and rename it bindGameAudioHub,
  updating native host paths, fixtures, and the embedding contract together.
- Bind the source callable IDs through the existing native callback API.
  Each call resolves the existing Game/AudioManager from its caller VM and uses
  the existing audio action/error-translation path.
- Preserve operation on all current sound-effect instances, music isolation,
  and explicit failure after native Game shutdown. Do not retain the caller VM
  or add an owner/service instance, generator feature, or language behavior.
- Focused coverage exercises source-only availability after declarations,
  compiled initializer calls, multiple looping tracks, interpreter calls through
  a short-lived caller, generated calls after caller teardown, and shutdown.
- Music declarations/state and debug services remain unchanged.

Validation completed with GCC only:

- Existing audio and bindings CTests passed directly before changes.
- Game bindings were regenerated; native modules, nomad_test, CLI, and runtime
  consumers built successfully.
- Eight focused cases and 168 assertions passed, covering declaration-time
  availability, compiled initializer calls on multiple looping tracks, music
  isolation, interpreter calls from a short-lived VM, generated calls after
  caller teardown, shutdown failures, and existing settings/completion behavior.
- All four selected CTests passed: audio, bindings, game startup, and packaged
  graphical smoke.
- The package-smoke consuming project passed normal checking and sprite
  analysis with the source control declarations.
- The game binding inventory passed its freshness check, editor grammar was
  regenerated, and no code references to the obsolete settings-only binder
  remain.
- Refreshed API documentation and strict MkDocs validation passed. Temporary
  build output was removed.
- No MSVC build, other-platform execution, or manual gameplay was performed.

Stop after this increment for review. The sound-effect settings and controls are
then source-declared. Next review the music settings/state properties as a
bounded slice using the same existing AudioManager; streaming/completion
function declarations and debug services remain separate reviewed steps.

##### Hub documentation and single documented declaration

The user paused music migration to request hub documentation. Hub descriptions
were not previously stored or exported; existing namespace completion help was
generic. The existing declaration documentation extractor is reused.

The user requires documentation in one declaration only, even when repeated
text is identical. Regular # comments remain unrestricted.

- Hub metadata retains its Markdown description and the source declaration
  identity/line that supplied it. Documentation from a distinct declaration is
  a compile-time error; revisiting the same declaration is idempotent.
- Undocumented open-hub extensions preserve the existing description, and even
  an empty ## block counts as the one documentation block.
- Classes already reject duplicate declarations, including open classes.
  Preserve that rule and add documentation-focused regression coverage; do not
  introduce class reopening or redundant class registration rules.
- The API reference lists hubs and their descriptions. Existing namespace
  completion entries and hover use hub descriptions, including empty and
  independently documented dotted hubs, without a parallel symbol model.
- Canonical source declarations document game, game.audio, math, system, log,
  and test. Open-hub extension blocks do not repeat documentation.
- No VM, ownership, runtime execution, callable documentation syntax, or music
  behavior changes are included.

Validation completed with GCC only:

- The existing tooling CTest passed directly before changes.
- Compiler/language, native modules, nomad_test, CLI, runtime, compiler CLI, and
  LSP targets built successfully.
- Eight focused cases and 310 assertions passed, covering Markdown metadata,
  API reference output, unchanged execution, ordinary-comment extensions,
  identical/different duplicate documentation in one or multiple sources,
  declaration ownership across compiler instances, empty documentation blocks,
  existing class rejection, and empty/dotted namespace hover/completion.
- All six selected CTests passed: bindings, language, tooling, compiler exports,
  the LSP process, and packaged graphical smoke.
- The package-smoke consuming project passed normal checking and sprite
  analysis with the documented module hubs.
- All six binding inventories passed freshness checks. Source fingerprints for
  game, system, and log were regenerated; exported editor grammar was refreshed.
- Refreshed API documentation and strict MkDocs validation passed. Temporary
  build output was removed.
- No MSVC build, other-platform execution, or manual editor/gameplay validation
  was performed.

Stop after this increment for review, then return to the pending music
settings/state-property migration.

##### Source music settings and playback state

After review of hub documentation, the user approved resuming the bounded music
property increment.

- Declare volume and pauseAutomatically as writable source properties, and
  playing, paused, and looping as read-only source properties in game.music.
  Supply one canonical hub description and retain blank lines between members.
- Remove the five replaced dynamic registrations. Bind existing source callable
  IDs through bindGameMusicHub(Runtime&) using the established per-call
  Game/AudioManager lookup and the current native operations.
- Preserve music-volume clamping/logging, automatic pause, and live playback
  state. There is no new owner, stored VM, duplicated state, generator feature,
  language rule, or additional runtime error translation.
- Shared host paths and directly dependent fixtures bind the music properties
  after declarations. Focused coverage exercises initialization, clamping,
  playback transitions, native/interpreter state, caller teardown, category
  independence, read-only diagnostics, metadata, and shutdown.
- Streaming/completion function declarations and debug services remain unchanged.

Validation completed with GCC only:

- Existing audio and bindings CTests passed directly before changes.
- Game bindings were regenerated; native modules, nomad_test, CLI, and runtime
  consumers built successfully.
- Eight focused cases and 210 assertions passed, covering source initialization,
  clamping, playback-state transitions, native/interpreter state, a short-lived
  caller VM, category independence, read-only diagnostics, metadata without
  dynamic aliases, shutdown failures, and existing sound-effect/music behavior.
- All four selected CTests passed: audio, bindings, game startup, and packaged
  graphical smoke.
- The package-smoke consuming project passed normal checking and sprite
  analysis with the source music properties.
- The game binding inventory passed its freshness check, and editor grammar
  was regenerated from the source API.
- Refreshed API documentation and strict MkDocs validation passed. Changed-file
  whitespace checks passed; temporary build output was removed.
- No MSVC build, other-platform execution, or manual gameplay was performed.

Stop after this increment for review. Next move the existing music control
function declarations/documentation into source, reviewing the completion
callback contract before including playThen; debug services remain separate.

##### Source music control declarations

The user chose to keep all volume names unchanged and continue with music
controls. After reviewing playThen, the user approved including all six functions
and reusing the existing zero-argument, void AudioCompletion signature.

- Declare play, playOnce, playThen, pause, resume, and stop with their descriptions
  and parameter documentation in the existing source game.music hub.
- Expand bindGameMusicHub to bind their source callable IDs through the existing
  native callback API and per-call active Game/AudioManager resolution.
- Preserve resource-name/path handling, streaming/loop flags, native failure
  logging, automatic pause, and sound-effect isolation.
- playThen reuses Game::createAudioCompletionCallback and existing music
  completion/cancellation. Capture still retains the closure and scene/entity
  identities, not the caller VM; natural completion dispatches on Game's host VM.
  No new callback type, service object, state mirror, owner, or VM path is added.
- Remove the replaced native declarations/documentation and the now-unused
  initAudioFunctions method and call, without compatibility shims.
- Focused coverage exercises source declaration availability, typed callback
  metadata, compiled streaming transitions, natural completion after caller
  teardown, replacement/stop/shutdown cancellation, closure release, and music/
  sound-effect independence.
- Master, sound-effect, and music volume paths remain unchanged. Debug services
  and scene/selection APIs remain separate reviewed work.

Validation completed with GCC only:

- Existing audio and bindings CTests passed directly before changes.
- Game bindings were regenerated; native modules, nomad_test, CLI, and runtime
  consumers built successfully.
- Nine focused cases and 274 assertions passed, covering source declaration
  availability, the shared completion signature, compiled streaming transitions,
  natural completion after caller teardown, replacement/stop/shutdown
  cancellation and closure release, music/sound-effect independence, and prior
  settings/completion behavior.
- All four selected CTests passed: audio, bindings, game startup, and packaged
  graphical smoke.
- The package-smoke consuming project passed normal checking and sprite
  analysis with all six source music controls.
- The game binding inventory passed its freshness check, editor grammar was
  regenerated, and no code references to initAudioFunctions remain.
- Refreshed API documentation and strict MkDocs validation passed. Temporary
  build output was removed.
- No MSVC build, other-platform execution, or manual gameplay was performed.

Stop after this increment for review. Music settings and control declarations
are then source-owned; next review a bounded debug-service migration, preserving
its existing persisted settings and native owner.

##### Source persisted debug settings

The user approved continuing with a bounded debug-service migration after the
music controls.

- Declare one documented game.debug namespace and its console/draw hubs, with
  writable console visible/scale and draw visible source properties.
- Bind source callable IDs through bindGameDebugHubs using the existing per-call
  Game lookup. VM-taking binding getters preserve lazy debug.json loading;
  existing raw native getters remain cached and existing setters/save logic
  remain unchanged.
- Preserve existing JSON keys, loading after identity becomes available, saving
  on changes, scale clamping/non-finite logging, and debug-mode visual effects.
  No new store, state mirror, native owner, or VM retention is introduced.
- Remove the three dynamic registrations and their now-unused registration
  method/file/CMake entry. Update shared binding paths and the directly dependent
  metadata regression.
- Focused coverage exercises source initializers before identity, lazy loading
  through a short-lived caller, compiled/native/interpreter state, exact saved
  keys, scale behavior, generated access and shutdown. Persistence tests use a
  unique test identity and remove only its named debug files and empty folders.
- Audio/music, renderer behavior, module lifecycle, and scene/selection semantics
  remain unchanged.

Validation completed with GCC only:

- Existing bindings, tooling, and startup CTests passed directly before building
  the changed code.
- Game bindings were regenerated; native modules, nomad_test, CLI, and runtime
  consumers built successfully.
- Eight focused cases and 306 assertions passed, covering source initialization
  before identity, lazy persisted loading, unchanged raw getters, live native/
  interpreter state, exact saved keys, scale clamping/non-finite behavior,
  generated access, property metadata, and shutdown.
- The first persistence regression assumed JSON would retain 2.0 as a floating
  value. Its assertion was corrected to accept either numeric representation;
  no persistence behavior was changed.
- All five selected CTests passed: bindings, audio, tooling, game startup, and
  packaged graphical smoke.
- The package-smoke consuming project passed normal checking and sprite
  analysis with the source debug hubs.
- The game binding inventory passed its freshness check, and editor grammar was
  regenerated from the source API. No code references to the removed Game
  dynamic-registration method/file remain.
- Refreshed API documentation and strict MkDocs validation passed. Isolated
  persistence-test files/folders and temporary build output were cleaned.
- No MSVC build, other-platform execution, or manual editor/gameplay validation
  was performed.

Stop after this increment for review. Next review the remaining native game hub
functions or one scene/context API slice, without changing scene/selection
semantics or architecture implicitly.

##### Closed debug hubs and parent drawing property

The user requested closing the debug hubs and moving the drawing flag to the
parent hub, confirming the final property spelling game.debug.draw.

- Declare game.debug and game.debug.console as closed source hubs.
- Replace the drawing child hub/visible property with writable bool draw on
  game.debug, with no script compatibility alias.
- Remove the three native open-hub predeclarations so the closed source
  declarations are authoritative and do not conflict during compilation.
- Bind game.debug.draw to the existing native flag/getters/setters. Preserve
  the on-disk game.debug.draw.visible key so existing debug.json files continue
  to load and save without migration or duplicate keys.
- Update metadata, generated-wrapper and persisted-state regressions to the
  new path. Verify closed-hub extensions fail while existing writable settings
  remain usable in compiled code and the interpreter.
- No debug rendering, ownership, scale, lazy-loading, audio/music, or
  scene/selection behavior changes are included.

Validation completed with GCC only:

- Existing bindings, tooling, and startup CTests passed directly before changes.
- Game bindings were regenerated; native modules, nomad_test, CLI, and runtime
  consumers built successfully.
- Eight focused cases and 306 assertions passed, covering source-only closed
  hub declarations, reopening rejection, compiled/interpreter writes to the
  parent drawing property, removed old hub/property metadata, existing saved
  preferences and keys, shutdown, and prior services.
- All five selected CTests passed: bindings, audio, tooling, game startup, and
  packaged graphical smoke.
- The package-smoke consuming project passed normal checking and sprite
  analysis with the closed debug layout.
- The game binding inventory passed its freshness check, and editor grammar
  was regenerated from the source API.
- Refreshed API documentation and strict MkDocs validation passed. Isolated
  persistence-test files/folders and temporary build output were cleaned.
- No MSVC build, other-platform execution, or manual editor/gameplay validation
  was performed.

Stop after this requested layout change for review, then return to the pending
review of remaining native game-hub functions.

##### Source scene-context query

The remaining native game-hub functions were reviewed after the debug layout
change. The user approved migrating only game.isInScene in this increment.

- Declare/document the parameterless bool foreign function in the source game
  hub. Move the existing context check to Game's VM-taking method and use the
  existing generated game-hub member binding.
- Remove the replaced native declaration and its registration check, without
  an alias or parallel implementation.
- Preserve the current Game context semantics. The query does not select or
  restore context, retain a VM, or change scene creation, ownership, or events.
- Focused coverage exercises source-only availability, global initialization,
  nested compiled calls, an active scene and explicit return to global context,
  a short-lived interpreter caller, existing scene-destruction cleanup, and
  shutdown through the ordinary ModuleHost/Game path.
- Scene references/creation callbacks, delegate dispatch, debug, and audio/music
  remain unchanged.

Validation completed with GCC only:

- Existing bindings and startup CTests passed directly before changes.
- Game bindings were regenerated; native modules, nomad_test, CLI, and runtime
  consumers built successfully.
- Eight focused cases and 286 assertions passed, covering source declaration
  availability, global/nested/scene calls, a short-lived interpreter caller,
  explicit context clearing and existing scene-destruction cleanup, shutdown,
  and prior scene-reference/property behavior.
- All four selected CTests passed: bindings, audio, game startup, and packaged
  graphical smoke.
- The package-smoke consuming project passed normal checking and sprite
  analysis with the source scene query.
- The game binding inventory passed its freshness check, and editor grammar
  was regenerated from the source API.
- Refreshed API documentation and strict MkDocs validation passed. Temporary
  build output was removed.
- No MSVC build, other-platform execution, or manual gameplay was performed.

Stop after this function for review. Next agree the callback/signature slice
for source-declared scene creation, or review the source interface needed for
the current native game.Scene reference; neither is implicitly redesigned.

##### Source typed scene creation

The user approved one game.SceneCallback signature shared by initializer and
post-create roles, and migration of only createScene/createSceneThen. The existing
shape is zero arguments and void; IDs are returned by creation, not callbacks.

- Declare/document the two foreign functions and shared signature in the
  existing source game hub. Preserve function/postCreateFunction parameter names
  and int results.
- Exact VM-taking Game bridges use the existing generated Game adapter and
  forward retained ClosureRefs to the existing native queue API. Preserve
  qualified initializer names, immediate IDs/deferred creation, callback order,
  active scene context, and host VM execution.
- Preserve the unbound-initializer runtime error and allow an empty post-create
  callback. No new runtime, owner, queue, compiler rule, or callback mechanism is
  introduced.
- Remove the two replaced native declarations/checks. Keep both name-based
  functions and the native C++ queue API unchanged for a later reviewed slice.
- Only source-API callback fixtures adopt the existing runtime-owned Game hub;
  unrelated native-owned Game fixtures and callback bodies remain unchanged
  except focused scene-context assertions.
- Coverage includes source declaration/type metadata, existing captured-value/
  entity-context cases, short-lived caller VMs, retained closure references,
  empty callbacks, allocated IDs/deferred execution, queue release/cancellation,
  and shutdown.

Validation completed with GCC only:

- Existing bindings, game-callbacks, and startup CTests passed directly before
  changes.
- Game bindings were regenerated; native modules, nomad_test, CLI, and runtime
  consumers built successfully.
- Eight focused cases and 244 assertions passed, covering source declaration
  availability and typed callback metadata, immediate IDs/deferred creation,
  captured values, initializer/post-create order and scene context, a short-lived
  caller VM, host-VM execution, empty callbacks, closure release/cancellation,
  scene references, and shutdown.
- All five selected CTests passed: bindings, tooling, game callbacks, game
  startup, and packaged graphical smoke.
- The package-smoke consuming project passed normal checking and sprite
  analysis with the source scene-creation signatures.
- The game binding inventory passed its freshness check, and editor grammar
  was regenerated from the source API.
- Refreshed API documentation and strict MkDocs validation passed. Temporary
  build output was removed.
- No MSVC build, other-platform execution, or manual gameplay was performed.

Stop after these two functions for review. Next investigate implementing the
name-based creation wrappers in Nomad using existing function-discovery APIs,
first verifying exact lookup, visibility and error behavior; do not duplicate
lookup or change semantics implicitly.

##### Source-only color hub

The user paused scene creation follow-ups and approved an open root color hub
implemented entirely in Nomad. The selected palette is the classic VGA 16,
not the web/terminal palette.

- Provide the 16 opaque VGA constants and rgb/rgba constructors using existing
  integer masking, arithmetic, and ordinary calls only.
- Integer components keep their low 8 bits. Float overloads use normalized
  components, clamp to 0–1, and round to the nearest byte, with 0.5 becoming 128.
- Integer channel getters extract bytes from packed 0xRRGGBBAA values.
  Corresponding Float-suffixed getters normalize each stored byte by 255.0.
  High bits and signed input do not change the low-32-bit interpretation.
- Infinities clamp normally. The user explicitly chose printing a warning and
  treating NaN as zero, avoiding an unchecked NaN-to-integer conversion or new
  native error API.
- Remove the old global native rgb/rgba registrations and their now-unused
  initSystemFunctions method/file/CMake entry. Update directly dependent
  startup and packaged-game callers rather than retaining duplicate APIs.
- All new color behavior and behavioral tests are Nomad. Cases use the regular
  test module in the existing package-smoke project, including open extension,
  masked integer extremes, VGA round-trips, normalized clipping/quantization,
  every byte round-tripping through floats, and non-finite inputs.
- Preserve unrelated pending scene-creation changes and native Color resource/
  rendering state. No native color implementation, VM instruction, ownership
  change, or language feature is added.
- Source-only generation initially could not resolve the existing toInt/toFloat
  primitives. The user separately approved sharing their existing registration
  with binding analysis instead of duplicating conversions or implementing a
  custom byte-conversion algorithm in color.
- The existing primitive registration code is moved into the language library,
  retaining the same system-module runtime setup. The generator uses that same
  code only when system is selected or a declared dependency. A focused
  regression covers the dependency and the absence of implicit primitives
  without it.
- The new color source was temporarily staged outside the module while building
  the updated generator, then restored before regeneration. No generated
  fingerprint file was edited manually.

Validation completed with GCC only:

- Existing bindings and startup CTests passed directly before changes.
- The language/generator, native modules, nomad_test, CLI, runtime, and compiler
  CLI targets built successfully. Build checks caught and corrected a copied
  conversion result setter and a retained math-helper include during the
  primitive-registration move; conversion behavior remains unchanged.
- Five entirely Nomad color cases passed 319 expectations, both normally and
  with assertion compilation disabled. They cover masking/extremes, palette
  channel round-trips, normalized clipping/rounding, all 256 byte values
  round-tripping through floats, infinities, and printed NaN warnings.
- The ordinary Nomad suite passed 136 cases and 619 expectations.
- Two focused native cases and 18 assertions passed for dependency-scoped
  generator primitive availability and existing clear-color integration.
- All six selected CTests passed: bindings, tooling, remaining units, game
  startup, native binding build contracts, and packaged graphical smoke.
- The package-smoke consuming project passed normal checking and sprite
  analysis after its old global color calls were migrated.
- All six binding inventories passed freshness checks. Game bindings and
  exported editor grammar were regenerated from the new source API.
- Refreshed API documentation and strict MkDocs validation passed.
- No MSVC build, other-platform execution, or manual gameplay was performed.

Stop after this feature for review. Then return to the pending name-based
scene-creation review unless the user selects another slice.

##### Constant and enum documentation

The user requested documentation support for constants and enums after adding
the source-only color hub. Existing enum types already accepted native
descriptions, but source ## blocks were ignored; constants and enum values had
no description metadata.

- Reuse adjacent plain-Markdown ## extraction for global/hub constants, enum
  types, and enum values. Preserve current values, declaration/visibility rules,
  numeric mappings, and execution.
- Retain optional descriptions with existing constant registrations and enum
  value definitions. Runtime constant and hub-constant registration accepts
  optional documentation; enum values publish their help through the same
  existing constant catalog.
- Render constant descriptions and enum type/value descriptions in the API
  reference and existing editor hover/completion. Keep enum-valued named
  constants distinct from enum member entries, so their own documentation is
  not discarded. Render enum type help once in the enum section.
- Document the VGA constants and representative physics enums in the game
  module sources. Keep one canonical documentation location per declaration.
- No new syntax, ownership, runtime instructions, registration phases, or
  language restrictions are introduced. Preserve pending unrelated worktree
  changes and the paused name-based scene creation follow-up.

Validation completed with GCC only:

- Existing language and tooling CTests passed directly before changes.
- Language/compiler, native modules, nomad_test, CLI, runtime, compiler CLI,
  and LSP targets built successfully.
- Six focused cases and 309 assertions passed, covering source/native
  descriptions, Markdown paragraphs, comment adjacency, private constant
  filtering, enum-valued named constants, enum type/member help, hover and
  completion, unchanged execution, and constant ID/catalog growth.
- All seven selected CTests passed: bindings, language, tooling, compiler
  exports, LSP process, native binding build contracts, and packaged graphical
  smoke.
- The color suite passed five Nomad cases and 319 expectations; the ordinary
  Nomad suite passed 136 cases and 619 expectations.
- All six binding inventories passed freshness checks. Game source fingerprints
  and exported editor grammar were regenerated.
- Refreshed API documentation and strict MkDocs validation passed.
- No MSVC build, other-platform execution, or manual editor/gameplay validation
  was performed.

Stop after this feature for review before returning to another migration slice.

##### Source name-based scene declarations

The user resumed the pending name-based creation review after the color and
documentation work. Existing system.getFunctions discovery was not equivalent
to native exact lookup: it filters signatures/captures, while displayed private
names differ from exact runtime keys.

The user chose source declarations with unchanged native exact lookup. The user
also explicitly approved preserving the missing-name error log/message and
raising a runtime fault rather than returning an unset result or a manufactured
scene ID.

- Declare/document createSceneByName and createSceneByNameThen in the source game
  hub. Reuse game.SceneCallback for the post-create callback.
- Exact VM-taking Game methods delegate to the existing getFunctionId,
  createClosure, and scene queue paths. Preserve existing lookup keys,
  overload selection, supplied scene names, IDs, capture, and queue/context
  behavior; do not replace lookup with a discovery scan or introduce a registry.
- Remove the two native declarations and registration checks. Missing names now
  log and fault as approved, without queuing a scene.
- Focused coverage exercises source-only availability, public/file-entry and
  exact private keys, missing-name faults, deferred callbacks/captures after a
  short-lived caller, host VM execution, names/state/order, optional empty
  post-create callbacks, no added signature filtering, and shutdown.
- Source discovery APIs, Scene ownership, event dispatch, audio/music/debug, and
  the rest of the language are unchanged.

Validation completed with GCC only:

- Existing bindings, game-callbacks, and startup CTests passed directly before
  changes.
- Game bindings were regenerated; native modules, nomad_test, CLI, and runtime
  consumers built successfully.
- Eight focused cases and 270 assertions passed, covering source declaration
  availability, typed post-create metadata, exact public/file-entry/private
  lookup keys, approved missing-name faults, deferred captured callbacks after
  caller teardown, host VM execution, names/IDs/state/order, optional empty
  post-create callbacks, no added signature filtering, and shutdown.
- All five selected CTests passed: bindings, tooling, game callbacks, game
  startup, and packaged graphical smoke.
- The package-smoke consuming project passed normal checking and sprite
  analysis with the source name-based creation declarations.
- The game binding inventory passed its freshness check, and editor grammar
  was regenerated from the source API.
- Refreshed API documentation and strict MkDocs validation passed. Temporary
  build output was removed.
- No MSVC build, other-platform execution, or manual gameplay was performed.

Stop after this increment for review. Remaining native root game-hub declarations
are the current Scene accessor and global delegate dispatch; review the Scene
source interface next rather than introducing special compiler/VM behavior.

##### Source Scene reference interface

The user approved moving the existing Scene interface and current-scene accessor
into source together, without starting the larger Scene-state migration.

- Declare ordinary closed game.Scene with a private constructor and its 13
  existing foreign method signatures/documentation. Existing entity callbacks
  use game.EntityCallback; its one existing declaration moves to a small shared
  source so Scene can use it without importing Entity's implementation.
- Declare/document game.scene and bind it through the generated Game adapter,
  returning the same stable SceneObject reference. Preserve the missing-scene
  error, current Game context, and active-owner requirement of source hub calls.
- Remove native Scene class/accessor/method declarations. The shared
  bindGameSceneMembers entry binds the existing native method bodies after
  source declarations, using the normal Game/module host binding paths.
- Native Scene/SceneObject state, object-script storage, field snapshots,
  initialization/creation/removal queues, reference invalidation and ownership
  remain unchanged. No second Scene, foreign state facade, VM instruction,
  compiler rule, or allocation path is introduced.
- Directly dependent selective source fixtures load Scene and the shared
  callback declaration as needed. Tests invoking game.scene use the existing
  runtime-owned Game hub; unrelated native-owned fixtures remain native-owned.
- Focused coverage checks source-only class/accessor availability, inaccessible
  direct construction, callback metadata, generated/compiled receiver targeting,
  stable aliases, stored fields/layout, queued callbacks, removal and shutdown.
- The native global delegate-dispatch declaration remains separate.

Validation completed with GCC only:

- Existing bindings, game-callbacks, and startup CTests passed directly before
  changes.
- Game bindings were regenerated; native modules, nomad_test, CLI, and runtime
  consumers built successfully. The first build found a const generated receiver
  in the new mutating-method test; the test was corrected and the rebuild passed.
- Sixteen focused cases and 438 assertions passed, covering source-only
  class/accessor availability, inaccessible direct construction, callback
  metadata, stable aliases and receiver targeting, stored fields/layout
  snapshots, captured queued callbacks, removal invalidation and shutdown.
- All six selected CTests passed: bindings, tooling, game storage, game
  callbacks, game startup, and packaged graphical smoke.
- The package-smoke consuming project passed normal checking and sprite
  analysis. Its ordinary test-mode suite passed five cases and 319 expectations.
- The game binding inventory passed its freshness check. Exported editor
  grammar was regenerated and remained unchanged.
- Refreshed API documentation and strict MkDocs validation passed, including
  the actual source Scene description and method documentation. Changed-file
  whitespace checks passed; temporary build output was removed.
- No MSVC build, other-platform execution, or manual editor/gameplay validation
  was performed.

Stop after this interface migration for review. Next review the remaining Scene
state/camera APIs or global delegate dispatch, discussing their semantics before
implementing another slice.

##### Source Scene scalar properties

The user approved migrating name, z-order, and tint as a bounded receiver-property
increment after the source Scene interface.

- Declare documented writable name:string, z:int, and tint:int properties on
  game.Scene. Extend the existing shared Scene binder with native getter/setter
  callbacks that reuse the current Scene state/accessors.
- Preserve string snapshots, native scene-name lookup, int64 z-order values, and
  the existing low-32-bit packed RGBA tint conversion. There is no mirrored
  state, new owner, or change to rendering/scene queues.
- Remove the three built-in scene.name/z/tint dynamic registrations without
  aliases and migrate their callers to game.scene.* or explicit references.
  Generic custom scene.* context variables remain supported, but those old
  spellings no longer change engine state.
- References target their own scene independently of ambient context. The
  current-scene accessor retains its missing-scene fault, and detached references
  retain existing invalidation errors.
- Focused coverage checks compiled/generated/interpreter/native state,
  independent receivers, snapshots, tint and z integer extremes, custom context
  independence, actual native name lookup, and removal/shutdown.
- Camera, tile-map, selection, event, audio/music, and debug APIs remain
  unchanged.

Validation:

- Existing bindings, game-callbacks, and startup CTests passed directly before
  implementation.
- Regenerated game bindings and built the GCC test, CLI, and runtime consumers.
  Ten focused cases passed with 347 assertions.
- Six selected CTest groups passed: bindings, tooling, game-state, game-storage,
  game-callbacks, and game-startup. The additional game-state run exposed an
  Entity-construction fixture missing the source Scene declaration; the fixture
  now loads and binds that declaration, with its existing behavioral assertions
  unchanged.
- Game binding freshness, the package-smoke consumer check, exported grammar
  regeneration, documentation staging, strict MkDocs, and whitespace checks
  passed.

No manual gameplay validation was performed.

Stop after these properties for review. Next agree the Scene camera API shape,
keeping live receiver state and existing follow/position behavior without
duplicated camera storage or a new ownership model.

##### Source Scene camera members

The user approved the minimal flat Scene API after reviewing the camera surface:
two writable dynamic variables, scene.camera.x/y, and two native functions,
scene.camera.setPosition/follow.
There is no separate native Camera class: Scene owns the position and followed
entity ID, and its existing update/render paths consume that state directly.

- Writing either coordinate or setting both stops following and preserves the
  other coordinate when only one is assigned.
- Following takes an integer entity ID and updates the position during scene
  updates. If the target is missing or removed, the existing update stops
  following without resetting the position.
- Keep native camera state, follow timing, view-entry/view-exit notifications,
  renderer offsets, and ownership unchanged.

Approved bounded increment:

- Add documented writable cameraX:float and cameraY:float properties to
  game.Scene, bound to its existing native accessors.
- Add setCameraPosition(x:float, y:float), implemented in Nomad by assigning
  those properties. Both native setters already stop following, so this retains
  the existing positioning behavior without a second native scripting bridge.
- Add cameraFollow(entityId:int), bound to the existing follow operation.
- Remove the four old camera built-ins without aliases and migrate the
  package-smoke scene's positioning call. Explicit references target their own
  Scene; game.scene retains its missing-scene fault, and detached references
  retain their invalidation fault. Generic custom context support is unchanged.

No Camera view, additional object, or ownership model is introduced. Focused
coverage checks independent receivers, axis preservation, following and
cancellation, missing/removed targets, and removal/shutdown through the existing
source Scene bindings and normal runtime. Tile-map, selection, events, scheduling,
and new camera features are outside this step.

Validation:

- Existing bindings, game-callbacks, and game-startup CTests passed directly
  before implementation.
- Regenerated game bindings and built the GCC test, CLI, and runtime consumers.
  Seven focused cases passed with 325 assertions.
- Six selected CTest groups passed: bindings, tooling, game-state, game-storage,
  game-callbacks, and game-startup.
- The migrated package-smoke consumer check, game binding freshness, exported
  grammar regeneration, documentation staging, strict MkDocs, and whitespace
  checks passed. No old camera calls remain in the module, test, or template
  Nomad sources.

No manual gameplay validation was performed.

Stop after the camera increment for review. Next review the Scene tile-map
dimension APIs and agree their receiver/member shape before migrating them.

##### Source-owned Scene camera state

The user approved implementing the source-ownership review, starting with camera
state before migrating IDs or other properties. The prior source-interface
increment retained native storage; this increment replaces it rather than
mirroring it.

- Store coordinates and the followed entity ID in ordinary private Nomad fields.
  Implement cameraX/cameraY and cameraFollow in Nomad; retain the existing
  setCameraPosition source method. Axis writes preserve the other coordinate
  and cancel following. Preserve the signed 32-bit engine ID conversion.
- Remove the C++ camera position/follow fields and their native scripting
  accessor/method bridges. Native accessors, update, and rendering use the
  generated Scene interface and its single shared source state.
- Preserve native entity lookup, follow timing, last-position behavior for
  missing/removed targets, visibility notifications, and renderer offsets.
  The native PointF positioning overload writes coordinates without cancelling
  following; the scalar overload and script positioning continue to cancel.
- Construct Game-backed Scene field storage through the ordinary Nomad
  constructor path already used by Entity. Source defaults and the private
  constructor run before queued initializers; object-script extension fields
  still start at type defaults and their file bodies remain explicitly invoked.
- Retained references still fault after removal/shutdown. Source camera members
  use ordinary unavailable-field-storage errors rather than native Scene
  accessor errors. No new VM checks, opcode, Camera object, or owner is added.
- Focused coverage exercises source-only camera objects, source defaults/private
  construction and failure cleanup, cross-frame following and the native
  non-cancelling overload. Existing receiver, axis, removal, target-disappearance,
  native/interpreter, queued creation, and field-storage regressions remain.

Validation:

- Existing game-storage, game-callbacks, and game-startup CTests passed directly
  before implementation.
- Regenerated game bindings and built the GCC test, CLI, and runtime consumers.
  Ten focused cases passed with 222 assertions, including source-only camera
  execution and source-construction failure cleanup.
- Six selected CTest groups passed: bindings, tooling, game-state, game-storage,
  game-callbacks, and game-startup.
- The package-smoke consumer check, game binding freshness, exported grammar
  regeneration, documentation staging, strict MkDocs, and whitespace checks
  passed.

No manual gameplay validation was performed.

Stop after this increment for review. Next migrate Scene name/z/tint to ordinary
Nomad state, then address IDs and the reviewed convenience wrappers in separately
validated increments. Tile-map APIs and resource/service policy remain later work.

##### Source-owned Scene scalars and a Nomad Color value

The user approved the next source-ownership increment for Scene name, ordering,
and tint. During the native tint-return discussion, the user proposed a Nomad
color struct and selected a root Color type plus Scene tint integration with
explicit packed-integer conversions.

- Store name:string and z:int as ordinary Nomad fields with their existing
  defaults. Native lookup and ordering read the shared source state. Remove the
  corresponding C++ fields and native script-accessor bindings.
- Add an ordinary root Color struct, distinct from the existing color hub.
  Keep its packed value and integer/normalized-float RGBA properties entirely in
  Nomad. Reuse the current color helpers instead of duplicating packing,
  extraction, clamping, rounding, infinity, or NaN policy.
- Store Scene.tint as a Color field, initially transparent black. Stored
  component writes persist; assignment, arguments, returns, and snapshots use
  ordinary struct-copy semantics. The value property retains only the low 32
  bits, and integer component writes retain only the low 8 bits.
- Existing color palette constants and builders remain integers. Scene tint
  assignments explicitly construct Color values; callers of other packed-int
  color APIs use the value property. No struct constants, implicit conversions,
  replacement hub, new opcode, or compiler special case is introduced.
- Remove native tint storage and accessor bridges. Native rendering consumes a
  Color snapshot from source state; Scene::getTint now returns that value rather
  than a borrowed reference. Generated hosts get/set the typed Color value.
- Preserve string snapshots, int64 ordering, queued initialization, receiver
  independence, field cleanup, and Game ownership. Removed source state faults
  through the existing unavailable-field-storage path, as camera state does.
- Focused source tests exercise integer/float component edits, all 256 byte
  round trips, normalization and copies. Native integration covers source-only
  Scene state, interpreter/generated access, lookup, typed tint edits, bounds,
  constructor cleanup, and removal/shutdown. Selective fixtures include the
  canonical Color declaration rather than defining another color type.
- The user also approved wiring stored-field documentation after the API check
  exposed missing descriptions. Adjacent ## comments on class/struct fields now
  populate the existing field metadata, preserving reference and hover help
  without new syntax or execution behavior. Coverage checks Markdown, private
  fields, detached comments, and unchanged execution.

Validation:

- Existing game-storage, game-callbacks, and game-startup CTests passed directly
  before implementation.
- Regenerated game bindings and built the GCC test, CLI, runtime, compiler, and
  language-server targets.
- Thirteen focused C++ cases passed with 466 assertions. Eight regular-runtime
  Nomad color cases passed with 591 expectations, both with assertions enabled
  and disabled, including all 256 byte round trips.
- Eight selected CTests passed: bindings, tooling, game-state, game-storage,
  game-callbacks, game-startup, compiler exports, and the LSP process.
- The ordinary Nomad language suite passed 136 cases with 619 expectations.
- The real package-smoke project check, binding freshness, grammar regeneration,
  documentation staging, and strict MkDocs passed. The generated reference
  includes the restored name/tint/z field descriptions.

No manual gameplay validation was performed.

Stop after this increment for review. Next discuss moving Scene/Entity ID values
into Nomad state while preserving native allocation, lookup, queues, and ID
conversion. Broader typed-color APIs and the reviewed convenience wrappers remain
separate increments.

##### Source-owned Entity IDs

The user approved moving Entity IDs first, using a public read-only id:int
property backed by private Nomad state. Scene ID migration remains separate:
Scene still supports a native-only tools/test constructor without a Game or VM.

- Initialize private Entity ID storage with system.INVALID_ID and assign the
  host-allocated ID in the existing private constructor. Expose it through an
  ordinary source getter. Do not add a public setter, new compiler checks,
  allocation scheme, ID conversion policy, or identity owner.
- Pass the native construction ID directly into EntityObject's construction
  arguments, rather than calling Entity::getId before source storage exists.
  Remove Entity's duplicate C++ ID field and have native getId and direct event
  filtering read the source state through generated bindings.
- Preserve native signed 32-bit allocation, scene-local lookup, queued ID
  snapshots, audio/event callback context, removal, and constructor cleanup.
  Reading an explicit reference does not change ambient execution context.
  Integer snapshots remain numbers after removal; retained source getters fail
  through the existing unavailable-field-storage path.
- Focused coverage exercises source-only Entity IDs, initialization/defaults,
  native/generated/interpreter/legacy agreement, independent receivers, boundary
  IDs, directed event filtering, queued creation, read-only assignment errors,
  and removal. Existing queue, callback, and storage regressions remain.

Validation:

- Existing game-state, game-storage, and game-callback CTests passed directly
  before implementation.
- Regenerated game bindings and built the GCC test, CLI, and runtime consumers.
  Four focused cases passed with 144 assertions.
- Seven selected CTest groups passed: audio, bindings, tooling, game-state,
  game-storage, game-callbacks, and game-startup.
- The real package-smoke project check, game binding freshness, exported grammar
  regeneration, documentation staging, and strict MkDocs passed. The generated
  reference exposes id as a documented read-only property.

No manual gameplay validation was performed.

Stop after this increment for review. Next agree how to migrate Scene IDs while
handling its native-only constructor without duplicate identity state. The
reviewed creation convenience wrappers and broader service APIs remain later
increments.

##### Source-owned Scene IDs

The user approved removing the game-less Scene overload after review found
only two repository callers, both tests, and using the same read-only source
identity pattern as Entity.

- Store the host-assigned ID in a private Nomad field initialized with
  system.INVALID_ID, assigned by the private constructor, and exposed by an
  ordinary read-only id:int getter. Pass the native construction ID directly
  into SceneObject and the source constructor before any getter is used.
- Remove Scene's duplicate C++ ID field. Native getId and direct event filtering
  read the source state through generated bindings. Preserve native signed
  32-bit allocation, Game lookup, queues, callback context, and ownership.
- Remove Scene(sceneId, VariableMap*) rather than introducing fallback identity
  storage or a separate runtime. Keep Scene(Game*, sceneId); reject null Game
  explicitly before field storage or Game-dependent members are initialized.
  Move the animated-tile range regression to the existing Game fixture and
  replace the game-less Entity test with Scene null-Game rejection coverage.
- Preserve ordinary source initialization, private constructor failure cleanup,
  explicit receiver independence, and removal/shutdown errors. Internal source
  construction cases supply IDs; public direct construction remains private.
- Focused coverage exercises source-only Scene IDs, native boundary values,
  read-only assignment rejection, actual queued allocation/lookup/removal,
  generated/interpreter reads, missing-scene behavior, and detached references.

Validation:

- Existing game-storage, game-callbacks, and game-startup CTests passed directly
  before implementation.
- Regenerated game bindings and built the GCC test, CLI, and runtime consumers.
  Eleven focused cases passed with 175 assertions.
- Seven selected CTest groups passed: audio, bindings, tooling, game-state,
  game-storage, game-callbacks, and game-startup.
- The real package-smoke project check, game binding freshness, exported grammar
  regeneration, documentation staging, and strict MkDocs passed.

No manual gameplay validation was performed.

Stop after this increment for review. Next migrate the reviewed scene/entity
creation convenience functions into Nomad wrappers over the existing callback-
capable primitives, preserving exact name lookup and deferred execution. Broader
typed-color APIs, tile-map interfaces, and service policy remain separate work.

##### Present stored fields and ID naming

The user paused creation-wrapper work to discuss the separate ID backing fields
and selected present as a general stored-field modifier. Its agreed meaning is
public reading with assignment restricted to the declaring type's private
access scope, not deep immutability.

- Support present on ordinary stored class/struct fields, preserving field
  initializers and layouts. Reuse shared read/write visibility metadata and
  access checks for compiler and interpreter source expressions. No new opcode,
  runtime storage path, automatic property, or ID-specific compiler behavior.
- Declaring-type constructors, methods, accessors, object scripts, and lexical
  callbacks can assign the field, including on another same-type instance.
  External functions and other types cannot replace it.
- Keep shallow mutation: referenced objects, nested fields, and methods
  borrowing stored struct receivers retain ordinary behavior. Struct copies
  remain copies; present fields do not introduce property snapshots.
- Reject present on callables, computed properties, foreign declarations, hub
  variables, and other unsupported declarations with normal diagnostics.
- The user selected global keyword reservation rather than contextual parsing.
  Two existing map-test scripts renamed their local present variable without
  altering their behavior or assertions; identifier-rejection coverage was added.
- Describe public field assignment access in generated references and mark
  present fields in editor details. Trusted host metadata/member APIs retain
  their existing access to private members and setters.
- Replace both Scene and Entity idValue fields and forwarding getters with
  documented present id fields, assigned through this.id in their source
  constructors. Preserve native allocation, queues, lookup, conversions, and
  reference invalidation.
- Use ordinary Nomad tests for owner assignment and shallow mutation, with
  focused host tests for rejected assignments, interpreter frames, callbacks,
  object scripts, documentation, editor help, and source-owned ID integration.

Validation:

- Existing language, bindings, tooling, and game-storage CTests passed directly
  before implementation.
- Built the GCC language library, test, CLI, runtime, compiler, and language
  server targets. Compiler support was tested before migrating module sources,
  then game bindings were regenerated before rebuilding consumers.
- Eighteen focused cases passed with 952 assertions. The ordinary Nomad suite
  passed 138 cases with 631 expectations, both with assertions enabled and
  disabled, including declaring-type assignment and shallow mutation cases.
- All 12 selected unit/lifecycle/compiler/editor CTest targets passed after
  rerunning the tooling group with the approved reserved-identifier renames.
  The map behavior and assertions remain unchanged.
- The real package-smoke project check, game binding freshness, exported grammar
  regeneration, staged strict MkDocs, and whitespace checks passed. Generated
  references expose the IDs as documented read-only variables, not properties.
- The test-only language harness was validated through nomad test. Plain check
  does not add its test framework or test-root declarations and is not an
  application check for that harness; its manifest and consuming scripts were
  not changed to conceal those errors.

No manual gameplay validation was performed.

Stop after this language and ID increment for review. The reviewed creation
convenience wrappers remain paused until then.

##### Source creation convenience wrappers

The user approved resuming the five reviewed creation conveniences after the
present-field increment.

- Implement game.createScene and game.createSceneByName in ordinary Nomad by
  calling their existing callback-capable forms with game.SceneCallback.empty.
  Preserve their inferred int result, immediate allocated ID, native exact-name
  lookup and existing missing-name/unbound-initializer errors.
- Implement Scene.createEntity, Scene.createEntityByName, and
  Scene.createTextByNameEntity as ordinary receiver methods over
  createEntityThen, createEntityByNameThen, and createTextEntityAndThen,
  respectively, using game.EntityCallback.empty for the omitted post-create
  callback.
- Remove only the two VM-taking Game convenience methods and three native
  Scene convenience bindings. Preserve native core creation/queue APIs,
  callback-capable bindings, resource ownership, receiver selection, and
  initializer/post-create timing. Do not add a lookup/discovery API or duplicate
  callback/queue behavior.
- Preserve public script names, signatures, descriptions, argument evaluation,
  captures, exact private lookup keys, error logging, and detached-reference
  behavior. Native hosts can use existing core creation APIs or generated
  convenience invocations; no compatibility bridge is retained.
- Treat a source empty delegate as an omitted post-create callback at the two
  shared native queue entry points. Previously those paths recognized only
  null references and would try to invoke the empty delegate object passed by
  the new wrappers. Empty scene initializers retain the documented unbound
  initializer fault, rather than being accepted as optional callbacks.
- Exercise the source wrappers through the existing queued creation, exact-name,
  native/generated host, and failure regressions. Extend argument-order
  coverage to the no-post-create source receiver wrapper.

Validation:

- Existing bindings, game-callbacks, and game-startup CTests passed directly
  before implementation.
- Regenerated game bindings and built the GCC test, CLI, and runtime consumers.
  Nine focused cases passed with 243 assertions, including direct calls through
  all three Scene convenience wrappers after receiver removal.
- Seven selected CTest groups passed: audio, bindings, tooling, game-state,
  game-storage, game-callbacks, and game-startup.
- The real package-smoke project check, game binding freshness, exported grammar
  regeneration, documentation staging, and strict MkDocs passed. The generated
  reference retains the public signatures and descriptions.

No manual gameplay validation was performed.

Stop after these wrappers for review. Next review the remaining Scene tile-map
metadata and operations, agreeing their source/member shape before migration.
Broader typed-color APIs and service policy remain separate work.

##### Source-owned Scene tile-map dimensions

The remaining tile-map dynamic variables are scene.tilemap.width/height and
scene.tilemap.width.pixel/height.pixel. The first pair reports map dimensions in
tiles; the second multiplies them by the tileset's cell size. All four are
read-only and initially zero.

The current native Scene owns map and cell dimensions alongside texture, tile
definitions, layer cells, animation registrations, and physics. The source
Scene already declares loadMap and addAnimatedTile; those operations use the
existing native loader, resource, validation, and animation paths.

The user approved the flat-source metadata increment:

- Move map width/height into documented present tileMapWidth/tileMapHeight int
  fields on Scene. Keep tileWidth/tileHeight as private ordinary Nomad fields
  for the tileset cell size, avoiding new public cell-size APIs.
- Implement read-only tileMapWidthInPixels/tileMapHeightInPixels as ordinary
  Nomad computed properties. Preserve zero defaults and existing int arithmetic.
- Remove the four duplicate native dimension fields and have native
  initialization, resizing, tile addressing, rendering, collision queries, and
  physics consume the same source state through generated bindings.
  Snapshot dimensions within native traversals rather than adding persistent
  caches or repeated source access for every tile.
- Keep resizing tile arrays in the native operation and preserve its previous-
  dimension copy behavior. Keep loader publication order and existing failure
  handling; do not introduce a new transactional loading contract.
- Remove only the four old tile-map dynamic registrations without aliases.
  Explicit references target their own Scene; game.scene retains its missing-
  scene fault and removed references fail through ordinary unavailable storage.
  Generic custom scene context remains supported, but old custom spellings no
  longer read engine dimensions. Leave select.count untouched in this step.
- Leave native map loading, source loadMap/addAnimatedTile signatures, texture
  ownership, tile IDs/masks, animation state, and physics algorithms unchanged.
  Do not add a TileMap view/type, a second owner, new public mutation APIs,
  opcodes, or language special cases.

Focused coverage checks rectangular maps, zero defaults, reload/early-load
failure behavior, native resize/cell preservation, tile/mask queries, derived
integer pixel dimensions, receiver independence, assignment access, and removal.
Rendering checks actual output pixels after a rectangular map reload; physics
generation uses the same dimensions without per-cell source reads. Source-only
Scene coverage checks integer calculations beyond float's exact-integer range.
Tests reuse the normal runtime and existing Game-backed fixtures.

Validation:

- Existing bindings, remaining root tile tests, game-callbacks, and game-startup
  CTests passed directly before implementation.
- Regenerated game bindings and built the GCC test, CLI, and runtime consumers.
  Ten focused cases passed with 204 assertions, including actual rendered-pixel
  checks and source-only integer dimension arithmetic.
- Seven selected CTest groups passed: bindings, remaining root tests, tooling,
  game-state, game-storage, game-callbacks, and game-startup.
- The real package-smoke project check, game binding freshness, exported grammar
  regeneration, documentation staging, and strict MkDocs passed. The generated
  reference exposes only the four approved public dimension queries; cell sizes
  remain private.

No manual gameplay validation was performed.

Stop after the dimension increment for review. Next review the remaining
selection APIs and select.count separately before changing their source/member
shape or context semantics. Scene events/scheduling and broader service APIs
remain later work.

##### Selection API context review and superseded hub proposal

The initial game.selection hub proposal below was superseded before
implementation. The user instead approved explicit game.select/Scene.select
predicate queries returning entity arrays; see the following increment.

Selection is the borrowed native Entity pointer list in GameExecutionContext.
It is shared by the current Game execution, not owned independently by each
Scene or VM. Legacy other field/context writes and entity calls broadcast over
that list; the bare other ID and ordinary other field/context reads use its
first entity.

Existing behavior:

- select evaluates a zero-argument bool predicate for entities in the current
  this entity's layer, excluding this. It uses the layer entity traversal order.
- select.all evaluates the same kind of predicate across the current Scene's
  entity list, excluding this, including when there is no current this entity.
- During each predicate, other contains the candidate. On successful completion,
  the collected matches replace the selection. Predicates run on Game's host
  VM without resetting the Game context. Nested selection and predicate errors
  do not automatically restore the earlier other list.
- select.byName selects across all layers in Scene entity-list order and can
  include this. select.this replaces the selection with this.
- select.count and others.count duplicate the live selected-entity count.
  The former requires a Scene; the latter does not.
- The first three selectors are registered as returning int but never set a
  result. This must be resolved explicitly rather than carried into a source
  declaration as a reliable return contract.
- Missing-Scene operations log a mismatched input-mapping message and return
  without a result. select dereferences this without checking it, and
  select.this can put a null entity into the broadcast list. Define explicit
  context errors during migration instead of preserving these invalid states.

Recommended first bounded increment, pending approval:

- Introduce a documented open source game.selection hub with live count,
  byName, and self operations, using the existing native context and entity
  iteration. Do not copy selection into source fields or add a Selection object,
  owning entity collection, or another execution lifecycle.
- Replace both old count registrations with one read-only count query. Recommend
  making it valid without a current Scene, reading the actual list size rather
  than returning a fabricated fallback.
- Recommend byName and self return the resulting selected count. This deliberately
  defines byName's previously unset result and gives self a count result instead
  of void; approve this before implementation.
- Require a current Scene for byName and a current Scene/entity for self.
  Recommend explicit runtime faults before modifying selection on invalid
  context. Preserve valid matching, order, inclusion of this, context
  persistence, and legacy other broadcast behavior.
- Remove select.byName, select.this, select.count, and others.count without
  aliases. Keep select/select.all unchanged for the following predicate
  increment; they continue sharing the same selection state.

Following increment, requiring its own API/semantic approval:

- Move the remaining predicate selectors to source game.selection declarations,
  with proposed sameLayer/all names and one named zero-argument bool signature.
- Agree result counts, missing entity/Scene and empty-predicate errors, and
  nested/failing predicate behavior before implementation. Preserve host-VM
  execution, existing traversal order, candidate other visibility, and
  non-restoring Game context unless a behavioral change is explicitly approved.

The current script API exposes no general entity enumeration or native other-
context assignment primitive with which to reproduce these selectors entirely
in Nomad. Retain the genuine context/iteration boundary instead of inventing a
new collection or duplicating selection behavior solely for this migration.
Borrowed selection lifetime and broader other APIs are not redesigned by this
review.

Validate approved work through the normal runtime: live counts, empty/multiple
matches, self inclusion, layer/Scene order, ambient context, existing other
broadcasts, and defined errors/results. Add candidate/nested/exception/capture
coverage when migrating predicates. This review changed no runtime code and
required no C++ build.

After selection, review the remaining Scene event/scheduling APIs separately.

##### Explicit entity selection queries

The user replaced the ambient selection-hub proposal with explicit game.select
and Scene.select queries returning arrays. They approved game-wide versus
scene-local scope, removal of the old selector/count paths, and implementing
the existing explicit-callback API before considering expression shorthand.

- Declare one source game.SelectPredicate(entity:game.Entity) -> bool signature
  and both documented foreign query functions returning game.Entity[].
  Predicates receive the candidate explicitly; select, not its predicate,
  builds the result array.
- game.select visits every current Game-owned Scene; Scene.select visits only
  its receiver. Include all layers and the current entity when it matches.
  Preserve current scene traversal order followed by entity insertion order.
- Run ordinary delegate invocation synchronously on the caller VM. Do not
  implicitly change Game's scene/this/other context or introduce automatic
  context restoration. Explicit predicate side effects remain ordinary code.
- Snapshot retained Entity references before invoking predicates so structural
  callback changes cannot invalidate native traversal. Result arrays retain
  those references, not native Entity/Scene ownership. New entities do not
  join the current snapshot; removed references retain normal invalidation.
  Editing array entries does not change native scene membership.
- Use the existing Array1 reference storage and generated type/delegate
  interfaces. Reuse shared predicate/filter/result construction for both
  native enumeration scopes; no new container, owner, VM instruction,
  lifecycle, implicit receiver, or compiler-expression rule.
- Require available Game/Scene receivers and a nonempty predicate before
  predicate execution. Fault explicitly for unbound predicates, even on empty
  candidates. Propagate predicate failures without returning a partial array;
  release temporary references without rolling back predicate side effects.
- Remove select/select.all/select.byName/select.this, select.count, and
  others.count without aliases. Remove the now-empty Scene dynamic-registration
  path and obsolete host-VM-only predicate evaluator. Migrate the by-name
  consuming test to an explicit entity query; retain existing other context/
  broadcast behavior for host-supplied lists.
- Selective fixtures include the canonical Entity/SelectPredicate declarations
  needed by the new query signatures. Do not add a second Entity declaration
  or a source-only fallback type.
- Focused coverage exercises scope/order, layers/current-entity inclusion,
  captured predicates, normal loops and returned-array edits, nested queries,
  caller VM and ambient-context independence, empty/error predicates, candidate
  mutation, exception cleanup, removal/shutdown, and removed legacy paths.

Validation:

- Existing bindings, game-state, game-callbacks, and game-startup CTests passed
  directly before implementation.
- Regenerated game bindings and built the GCC test, CLI, and runtime consumers.
  Nine focused cases passed with 649 assertions, including callback-driven
  candidate removal/addition, snapshot references, and failure cleanup.
- Nine selected CTests passed: audio, bindings, tooling, game-state,
  game-storage, game-callbacks, game-startup, compiler exports, and the LSP
  process.
- The real package-smoke project check passed. Its nine regular-runtime Nomad
  cases passed with 593 expectations, both with assertions enabled and disabled,
  including the empty-game query case.
- Game binding freshness, exported grammar regeneration, staged strict MkDocs,
  and whitespace checks passed. The generated reference publishes the
  SelectPredicate argument and game.Entity[] return shape for both query scopes.

No manual gameplay validation was performed.

Stop after this increment for review. Next review the remaining Scene
event/scheduling APIs. General expression-predicate shorthand and migration of
the remaining other/entity APIs remain separate design work.

##### Source-owned Scene lifecycle callbacks

The remaining native ambient APIs are scene.on, scene.onUpdate,
scene.onPostUpdate, scene.queue, scene.trigger, and scene.trigger.layer.

- scene.on stores a Scene user-event callback by delegate name using the
  existing delegate/callback expansion contract. Non-void results warn when
  registered and are discarded during notification.
- scene.trigger and scene.trigger.layer copy a typed delegate payload into the
  existing Game event queue and route it to matching entities. Native Scene
  dispatch currently walks entity handlers, separately from Scene's named
  user-event callback storage.
- scene.queue schedules a string event name against the Scene frame counter.
  Due names are triggered during Scene update after physics/camera and before
  post-update. This named route invokes the Scene user-event handler and legacy
  entity notifications without a typed payload. Do not silently unify these
  paths while moving declarations.
- Equal-frame ordering, re-entrant scheduling, frame-count bounds, typed payload
  ownership, event routing, and missing-context behavior need their own reviewed
  contract before migrating those operations.

The clean first increment is the two lifecycle callback slots. The current
native implementation has a confirmed routing bug: getOnUpdateCallback reads
SystemEvent::PostUpdate rather than SystemEvent::Update. Consequently a pre-
update callback is skipped and a post-update callback can run at both stages.
Existing tests check registration availability but do not cover this ordering.

The user approved the bounded lifecycle increment and routing correction:

- Add source Scene.onUpdate and Scene.onPostUpdate registration methods using
  the existing zero-argument void game.SceneCallback signature.
- Store their callback values in ordinary private Nomad fields initialized with
  the signature's empty value; registration/replacement is ordinary Nomad
  assignment. Reuse the canonical signature, moving its declaration to a shared
  source file if needed by selective Scene fixtures.
- Remove the two native dotted registrations and Scene's duplicate native
  SystemEvent slots. Native host accessors read/write the same source fields;
  Scene update still invokes callbacks on Game's host VM in the Scene context
  with no current entity, through the existing execution path.
- Correct the pre/post routing as part of this increment: pre-update runs before
  entity updates, and post-update runs after physics/camera/scheduled events and
  layer ordering, before incrementing the frame number.
- Empty callbacks clear/disable the corresponding slot, recognizing both null
  native references and source empty delegates. Preserve captured values,
  active-callback retention during replacement, and existing non-restoring Game
  context rules. Do not retain a caller VM or create a separate lifecycle.
- Explicit Scene references target their own receiver without selecting it at
  registration. Missing current Scene and removed-reference errors follow the
  existing receiver APIs. Remove scene.onUpdate/onPostUpdate without aliases.
- Verify pre/entity/post order and frame timing, receiver independence,
  replacement/clearing from callbacks, captures after caller teardown, source-
  only registration state, and removal/shutdown cleanup through the normal
  runtime. Keep typed events, named scheduling, and Entity callbacks unchanged.

Validation:

- Existing game-state, game-storage, game-callbacks, and game-startup CTests
  passed directly before implementation.
- Regenerated game bindings and built the GCC test, CLI, and runtime consumers.
  Eleven focused cases passed with 368 assertions, including actual update
  phases/frame timing, registration on a different receiver/caller VM, captured
  values after caller teardown, self-replacement/clearing, fault propagation,
  ordinary source-only callback state, and self-capture cleanup after removal.
- Nine selected CTests passed: audio, bindings, tooling, game-state,
  game-storage, game-callbacks, game-startup, compiler exports, and the LSP
  process.
- The real package-smoke project check passed. Its nine ordinary Nomad cases
  passed with 593 expectations, both with assertions enabled and disabled.
- Game binding freshness, exported grammar regeneration, staged strict MkDocs,
  and whitespace checks passed. The generated reference publishes both source
  methods using the existing SceneCallback signature; unrelated Scene event/
  scheduling registrations remain present.

No manual gameplay validation was performed.

Stop after this increment for review. Next agree the typed Scene event
registration/dispatch contract, then address string-based scheduled
notifications separately.

##### Typed Scene event review: payload prerequisite and routing decision

The typed event review confirmed that a receiver migration is not merely a
source declaration move:

- scene.on stores a Scene user-event handler by delegate name. The typed
  Scene::dispatchEvent path used by scene.trigger/trigger.layer only traverses
  entity handlers; it does not invoke that Scene handler. Named triggering and
  scene.queue use a separate path. Decide whether future Scene triggering is
  local, broadcasts to entities, or does both before changing delivery.
- DelegateDispatch currently stores vector<RuntimeValue> arguments without
  type-aware ownership. Producers copy each declared parameter into one local
  RuntimeValue and enqueue those slots. RuntimeValue has a trivial destructor;
  neither the payload nor queued-dispatch completion performs type-driven
  release. This is not an adequate ownership/layout contract for reference-
  carrying or multi-slot struct payloads.
- Existing InterpreterValue storage already demonstrates complete, typed,
  owned snapshots with exception-safe cleanup. Reuse the current typed-value/
  storage mechanisms rather than inventing another lifetime system or retaining
  a producer VM. Determine the appropriate shared event representation during
  the approved payload increment.
- Ordinary foreign function templates currently support free/hub functions,
  not methods. A generic receiver declaration such as
  on(signature:delegate<T>, handler:T) would require general member-template
  support or another explicitly approved source/binding shape. Do not introduce
  a Scene-specific compiler rule or new opcode as part of this review.
- Return-valued notification handlers currently warn when registered and discard
  results normally. Preserve that existing contract while deciding routing;
  do not restrict signatures to void simply to simplify native storage.

Approved first prerequisite (user chose payload-first):

- Make queued typed arguments own complete value snapshots, including strings,
  references, nested structs, and empty structs.
- Preserve existing script syntax, queue-frame/FIFO behavior, recipient
  filtering, signature identity, host-VM delivery, and handler result/error
  semantics. Keep Scene handler routing and named scheduling unchanged.
- Update all producers of the shared typed dispatch payload so broadcast/copies
  have correct independent ownership and source temporaries may disappear before
  delivery. Release values on normal dispatch, failure, cancellation, no-handler
  delivery, and queue/Game shutdown.
- Reuse existing storage and callable ABI paths, with focused normal-runtime
  regressions for multi-slot/captured/reference values, delayed invocation,
  broadcast, handler failures, and cleanup. No new language syntax or separate
  event runtime.

The review itself changed no runtime code. The approved implementation and
validation follow below. Public Scene registration/dispatch routing and the
source/generic-member declaration strategy still require agreement. Named
scheduling remains a separate increment.

##### Completed increment: owned queued typed-event payloads

- DelegateDispatch arguments now contain one owning InterpreterValue per logical
  parameter, preserving complete nested/multi-slot and zero-sized struct values.
  Copies retain independent value storage; moves transfer it. Reference fields,
  arrays, strings, and callback captures retain ordinary shared-reference
  semantics, without retaining a producer VM.
- All five trigger routes use one shared physical-parameter capture path.
  Delivery uses the existing InterpreterCallFrame on Game's host VM, including
  captured handlers and discarded scalar/reference/struct results. No new
  instruction, language syntax, event runtime, or receiver routing was added.
- Corrected two directly coupled producer defects: the layer number follows
  the expanded delegate payload, and other.trigger must preserve arguments
  for every selected recipient rather than moving them away after the first.
- Native Game::dispatchEvent takes a dispatch by value and rejects argument
  count/type mismatches explicitly. Queue entries release their values after
  delivery, failure, no-handler delivery, deferral/cancellation, or Game shutdown.
- Added focused queue ownership/copy/move/deferral/failure coverage, source
  nested/empty-struct and retained-reference regressions across all five routes,
  producer-VM teardown/host-VM delivery, per-handler value-copy isolation,
  missing handlers, shutdown, and invalid native arguments. Source behavior runs
  through the regular compiler, Game, and VM; no separate test runtime was added.
- Updated the public game and embedding contracts. Source module declarations
  and retained bindings did not change.

Validation:

- Baseline CTest ran directly against the existing GCC build, before any build:
  value cleanup, remaining, and game callbacks all passed.
- Workspace CMake Tools selected its MSVC windows-debug build. The compiler,
  runtime, CLI, LSP, tests, and value-cleanup target built successfully after a
  missing String.hpp include was corrected.
- Focused runtime tests passed: 12 cases / 223 assertions. The new hub-owned
  Game test explicitly shuts down before the fixture's borrowed VM is destroyed.
- Six affected MSVC CTest groups passed: bindings, remaining, game state, game
  storage, game startup, and value cleanup.
- The MSVC game-callbacks group did not pass: the unchanged
  scene_creation_methods_preserve_queue_targets_and_callback_captures case
  crashes in fixture teardown. Its body matches HEAD and does not dispatch
  typed events. The fixture destroys its VM before the Runtime-owned Game;
  that unrelated existing case/fixture was left unchanged.
- Real package-smoke project check passed; its normal and no-assertions test
  runs each passed 9 cases / 593 expectations.
- Game binding freshness and regenerated, strict MkDocs validation passed.
- No manual gameplay validation, commit, or push was performed.

Next: agree whether a typed Scene trigger invokes a Scene-local handler,
broadcasts to entities, or does both, including ordering and layer behavior.
Then agree the general source/generic-member declaration shape before migrating
registration/dispatch. Named scheduling follows separately. The existing MSVC
fixture teardown failure also needs its own scoped correction.

##### Completed increment: source-level custom events

This source-level model supersedes the queued typed-event design above:

- game.Scene and game.Entity are open source classes. Ordinary application
  assignments can introduce typed callback fields on either class, without
  host-configured object scripts. Constructors remain private.
- Custom events use ordinary delegate values. Assignment installs or replaces
  a callback; assigning the delegate's empty value clears it. Source broadcasts
  use the existing Scene.select or game.select result and ordinary loops,
  isEmpty, and invoke. No entities property or event-specific closure feature
  was added.
- Calls run synchronously on the caller's VM, without implicit game scene/entity
  context changes. Captures retain their lexical meaning. Copying a callback to
  a local preserves the active invocation during self-replacement.
- Removed the native typed this.on, other.on, scene.on, game.trigger,
  scene.trigger, scene.trigger.layer, this.trigger, and other.trigger APIs,
  without compatibility aliases. Named scheduling and engine callbacks remain
  separate and unchanged.
- Removed DelegateDispatch, its queue entry and native entity registration
  storage, along with the obsolete callback/dispatch pseudo-parameters and
  compiler expansion. Delegate metadata, ordinary closures, typed invocation,
  and value ownership remain shared language facilities.
- Replaced the old packet/registration tests with a normal source broadcast on
  actual Scene/Entity instances, covering unbound fields, scoped iteration,
  callback replacement/clearing, captures after the installing VM is destroyed,
  unchanged ambient context, Scene fields, and normal teardown of self-captures.
  Added a regular package-smoke source example that introduces fields on both
  open classes.
- Updated the public custom-event examples and generated bindings/editor data.
  The former project-entry diagnostic now refers to module-owned entry points
  without hard-coding the game module.

Validation:

- Workspace MSVC builds passed for tests, compiler, CLI, runtime, LSP, and the
  value-cleanup target.
- Focused runtime tests passed: 14 cases / 302 assertions.
- Nine selected CTests passed: bindings, language, remaining, tooling, game
  storage, game startup, value cleanup, compiler exports, and LSP process.
- The regular Nomad language harness passed 138 cases / 631 expectations in
  both normal and no-assertions modes.
- Real package-smoke check passed; normal and no-assertions test runs each
  passed 10 cases / 594 expectations.
- Game binding freshness, regenerated editor grammar, strict staged MkDocs,
  and whitespace checks passed.
- No manual gameplay validation was performed.

Next: review named scheduling and its source-level replacement separately.
Further event, scheduling, or language changes require discussion and approval.

##### Completed increment: removal of scene.queue

- Removed the string-named scene.queue API without an alias or replacement.
  Deleted its registration file, initialization hook, and build-list entry.
- Removed the dedicated Scene scheduled-event storage, frame-processing phase,
  and Scene-local named handler registration used only by that scheduler.
  Existing callback timers and separate entity-targeted named dispatch remain
  unchanged.
- Updated the lifecycle regression to preserve pre-update/entity/post-update
  ordering, physics/camera observations, frame increments, callback capture
  lifetimes, and host execution. It also checks that scene.queue is absent.
- Updated observable lifecycle documentation and regenerated retained game
  bindings and editor API data.

Validation:

- The game-startup CTest baseline passed before source changes or a build.
- Workspace MSVC builds passed for tests, compiler, CLI, and runtime.
- Focused runtime tests passed: 12 cases / 173 assertions.
- Five selected CTests passed: bindings, remaining, game storage, game startup,
  and compiler exports.
- Real package-smoke check passed; normal and no-assertions test runs each
  passed 10 cases / 594 expectations.
- Game binding freshness, regenerated editor grammar, strict staged MkDocs,
  scheduler-reference checks, and whitespace checks passed.
- No manual gameplay validation was performed.

Next: review the remaining this/other.oldon and this/other.oldtrigger APIs and
their string-named entity-event plumbing. No Nomad script callers were found.
Discuss removal separately; do not introduce a replacement event bus.

##### Completed increment: removal of oldon and oldtrigger

- Removed this.oldon, other.oldon, this.oldtrigger, and other.oldtrigger without
  compatibility aliases. Source custom events continue to use ordinary
  delegate fields and invocation.
- Removed their unused name-based Scene/Entity registration and dispatch
  adapters, entity-removal registration cleanup, Game named-event queue
  producers/handlers, and four named-event queue variants.
- Removed the obsolete user-event category, name storage, and user-event
  methods from EventRegistrationManager. System and mask registrations retain
  their existing behavior, including collision enumeration.
- Preserved callback timers and their retained closures. Queue FIFO,
  start-of-frame deferral, requeue, and capture-lifetime tests now use live
  scene-removal events instead of the deleted named-event variant.
- Updated the module's removed-API assertions and public game/embedding
  contracts, and regenerated the editor API grammar. Module source declarations
  and retained bindings did not change.

Validation:

- The remaining-unit CTest baseline passed before source changes or a build.
- Workspace MSVC builds passed for tests, compiler, CLI, and runtime.
- Focused runtime tests passed: 13 cases / 226 assertions, including source
  custom events, collision callbacks, system/mask registrations, queue
  ownership/order, and Scene lifecycle behavior.
- Three selected CTests passed: remaining, game startup, and compiler exports.
- Real package-smoke check passed; normal and no-assertions test runs each
  passed 10 cases / 594 expectations.
- Game binding freshness, regenerated editor grammar, strict staged MkDocs,
  obsolete-name checks, and whitespace checks passed.
- No manual gameplay validation was performed.

Next: agree the next Entity callback or remaining dynamic-API increment before
implementation. This removal does not migrate system/mask callbacks or timers.

##### Completed increment: source-owned Entity update callbacks

- Added the source-declared game.entity accessor, returning the current Entity
  reference without selecting or changing game context. It raises a runtime
  error when there is no current entity, including in Scene-only callbacks.
- Added Entity.onUpdate(callback:game.EntityCallback), backed by an ordinary
  private source field. It replaces that Entity's update callback; an empty
  callback disables it. The existing native getOnUpdate/setOnUpdate adapters
  share the same source state.
- Removed this.onUpdate and other.onUpdate without compatibility aliases, and
  removed the obsolete native Update event category. The real package-smoke
  entity initializer now uses game.entity.onUpdate.
- Preserved update ordering: before-update systems, active callback, then
  after-update systems, movement, and animation. Scene updates still skip
  paused entities. A before-update system may replace the callback for that
  update; a callback's own replacement is used by a later update.
- Registration leaves the current scene/entity/other context unchanged and does
  not retain its caller VM. Delivery uses Game's host VM and the receiving
  Entity's scene/entity context. The active closure survives replacement or
  clearing, and removal releases stored callbacks and captures.
- Added focused source-only storage, replacement/clearing, before-system
  replacement, host/caller VM, context, pausing, native adapter, current-reference,
  failure propagation, invalidation, and self-capture lifetime regressions.
  Camera, collision, and timer callbacks are unchanged.
- Updated observable game/embedding contracts and regenerated retained game
  bindings and editor API data. No new delegate signature, compiler rule,
  opcode, or event runtime was introduced.

Validation:

- Game storage and game startup CTest baselines passed before editing or
  rebuilding.
- Workspace MSVC builds passed for tests, compiler, CLI, and runtime after
  correcting compilation errors in the new startup test.
- Focused runtime tests passed: 9 cases / 296 assertions.
- Six selected CTests passed: bindings, remaining, game state, game storage,
  game startup, and compiler exports.
- Real package-smoke check passed; normal and no-assertions test runs each
  passed 10 cases / 594 expectations.
- Game binding freshness, regenerated editor grammar, strict staged MkDocs,
  obsolete-registration checks, and whitespace checks passed.
- No manual gameplay validation was performed.

Further camera-entry/exit and collision callback migration is paused while
settling the closure/method-callback and entity-initialization design below. Those
callbacks and timers remain separate increments.

##### Earlier direction: class-owned receiver delegates (implemented baseline)

This section records the earlier design and its implemented baseline. The latest
direction below supersedes class-owned delegates as the migration target; it does
not claim that the replacement has been implemented. Do not resume the earlier
unbound-type work without following the latest contract and review gates.

The earlier design aimed to remove the need for an ambient current Entity. Ordinary
methods use their lexical this receiver, and callbacks retain their receivers
through the existing closure/capture wiring. The recently added game.entity
accessor is a bridge for legacy scripts, not the intended final model.

A receiver-aware delegate is declared in the context of its owning class:

```nomad
class MyClass
    delegate MyDelegate p:string return int
end
```

Its qualified name is MyClass.MyDelegate, and its required receiver type is
implicitly MyClass. This replaces the earlier proposal to declare an explicit
this:Type parameter in a global delegate signature.

An equivalent external declaration is permitted only when the owning class
is open:

```nomad
open class MyClass
end

delegate MyClass.MyDelegate p:string return int
```

These are alternative declaration forms, not repeated declarations of the same
class or delegate. The owning class must exist, and normal declaration/name
conflict rules continue to apply.

Agreed declaration and binding rules:

- Class-owned delegates imply the owner's receiver type. Declarations inside
  either open or closed classes are allowed; external declarations require an
  open class. Global and hub delegates remain receiverless.
- A delegate declaration creates signature metadata, not an instance or an
  event field. A stored callback remains an ordinary field, for example
  myEvent = MyClass.MyDelegate.empty.
- Instance methods match the delegate's ordinary parameters and return type;
  their this receiver is implicit rather than a formal method parameter.
  The illustrative b1 method must accept a string and return an int.
- Method binding uses the explicit expression bind receiver callback.
  register bind this b1 uses lexical this; register bind instance b1 resolves b1
  on the supplied instance. The whole binding expression produces one bound
  callback argument, not separate arguments passed to register.
- bind receiver fun and bind receiver then use ordinary inline callback bodies,
  with the supplied receiver as their this. Other lexical captures retain their
  existing behavior. Ordinary callbacks without bind retain their current
  lexical receiver rules.
- then still consumes the remainder of its enclosing function body and becomes
  its own callback. The registration examples are alternatives, not sequential
  code after a then continuation.
- Implicit receivers come from lexical this, never from Game's current-entity
  selection. Receiver typing or delegate ownership must not grant additional
  private-member access to callback code declared elsewhere.

Approved binding syntax:

```nomad
register bind this b1
register bind instance b1

register bind instance fun value
    return this.b1 value
end

register bind instance then value
return this.b1 value
```

The receiver is evaluated once and retained through existing closure captures.
Binding does not execute the method or callback body. The expected delegate
signature selects and checks the method's ordinary parameters and return type.
Later bound invocation supplies those ordinary arguments, not the receiver
again.

This syntax supersedes the unmarked register instance b1 and qualified
fun instance.b1 proposals. It requires neither a new operator nor synthetic
bind members on objects or functions. bind is a binding expression, not a
bound-type modifier. It does not resolve the separate static type notation for
bound and unbound values.

The approved first implementation treats MyClass.MyDelegate as an already-bound
callback type. Its existing namespace invoke API receives only the ordinary
arguments and the callback, without supplying a receiver again. Unbound notation
and receiver-supplying invocation remain separately gated.

Bound and unbound forms remain conceptually distinct:

- An unbound callback requires a receiver at invocation, with the shape
  (receiver, p) -> int.
- A bound callback retains its receiver when formed, with the shape
  (p) -> int.
- The owning class identifies the receiver type, not the receiver instance.
  Declaring a class-owned delegate does not bind an object automatically.
- Both forms reuse Closure, existing capture propagation and typed ownership,
  and ordinary argument/call paths. A bound receiver is an existing retained
  capture; an unbound receiver is an invocation argument. Do not introduce a
  parallel callable object, capture store, execution runtime, game-specific
  compiler rule, or specialized VM instruction.
- Where method adaptation is necessary, use ordinary generated callable
  adapters and existing method invocation rather than a second binding
  lifecycle.

Decisions left open at the time, superseded by the latest direction below:

- Choose the static type spelling for unbound values. MyClass.MyDelegate already
  denotes the bound form.
- Complete the method-binding contract for unbound references. Bound method
  binding uses the approved bind expression and expected delegate signature;
  compound receivers use parentheses. Preserve existing auto-static method
  behavior unless a change is separately agreed.
- Define receiver-supplying invocation for unbound callbacks without ambient
  state. Bound values retain namespace invoke. An alternative instance trigger
  API has not been approved.
- Settle entity initialization and post-create callbacks. The new Entity does
  not exist when a queued request is made, so an initializer cannot already
  capture it. Agree when an unbound initializer is bound or invoked with the
  newly allocated Entity, and what an Entity-valued return would mean. Do not
  silently replace the created object or rebind an ordinary captured receiver.

Earlier reviewable implementation sequence:

1. Completed below: generic class-owned declarations and owner/signature
   metadata, using the approved bound-values-first contract. Both declaration
   forms, closed-class external rejection, name conflicts, callback
   compatibility, and unchanged private access are covered; stop for review.
2. Completed below: bind receiver callback for named methods and inline
   fun/then callbacks, using existing closures and captures. Receiver evaluation,
   deferred execution, overloads, retained captures, ordinary lexical callbacks,
   and bound invocation are covered. Class-owned signatures reuse this path;
   no separate binding implementation was added.
3. Separately agree the unbound type/invocation and Entity-initialization
   contracts before implementing them. Then migrate Entity creation while
   preserving the agreed timing and lifetime contracts. Migrate remaining
   ambient this/other consumers before removing game.entity and current-entity
   execution state; stop after each approved increment.

Use the regular Nomad compiler/runtime for behavioral tests, focused host tests
for declaration/ownership contracts, and existing build and generated-binding
checks where affected. No separate test runtime or duplicate event bus is
approved. This plan update records the agreed direction only; it does not
authorize autonomous execution of the full sequence.

##### Completed independent increment: bind receiver callback

Implemented the approved binding expression with existing ordinary delegate
signatures, independently of the unresolved bound/unbound type notation:

```nomad
register bind this b1
register bind instance b1
register bind instance fun value
    return this.b1 value
end
```

- Named methods, inline fun callbacks, and then continuations form one callback
  argument. Binding evaluates the receiver once and retains it, without executing
  the method or callback body.
- Named methods are selected through ordinary method resolution using the
  expected delegate's parameters; the return type must also match. Bound
  invocation uses the existing namespace invoke API with only the delegate's
  ordinary arguments and the callback last.
- Inline bodies use the explicitly bound receiver as this. Other captures keep
  their lexical meaning; callbacks without bind retain their existing receiver
  behavior. Normal private-member access rules are unchanged.
- Class receivers remain shared references; struct receivers are captured
  snapshots. Nested callbacks use the existing capture propagation.
- The compiler uses ordinary generated callback functions, existing
  InlineCallbackArgument/method-call paths, and existing Closure/CaptureSource
  storage. No new executable representation, capture store, VM instruction,
  game-specific state, or synthetic object/function bind member was introduced.
- Receiver capture types may be unresolved during parsing and are completed
  during inference. Existing non-null capture identity/type invariants remain.
- bind is contextual in compiled callback positions. Compound receiver
  expressions use parentheses. then retains its existing body-consumption and
  final-callback rules.
- Added normal Nomad cases for one-time binding, independent loop receivers,
  inline/then/nested captures, and unchanged lexical callbacks. Focused host
  regressions cover deferred invocation after creator return, overloads,
  native methods, complete and empty struct arguments/results, struct receiver
  snapshots, ownership, invalid receivers/signatures, and private access.
- Updated the language guide, scoped language instructions, and generated
  editor syntax highlighting.

Validation:

- The language CTest baseline passed before editing or an explicit build.
- Workspace MSVC builds passed for tests, compiler, CLI, runtime, and LSP.
- Focused binding regressions passed: 4 cases / 21 host assertions, with
  additional source assertions exercised through the regular VM.
- The regular Nomad harness passed 141 cases / 644 expectations in both normal
  and no-assertions modes.
- Six selected CTests passed: language, remaining, bindings, tooling, compiler
  exports, and LSP process. Remaining/compiler-export checks also passed after
  refreshing syntax highlighting.
- Real package-smoke check passed; normal and no-assertions test runs each
  passed 10 cases / 594 expectations.
- Retained game binding freshness and regenerated, strict staged MkDocs passed.
- No manual gameplay validation, commit, or push was performed.

The class-owned declaration/signature follow-up is completed below using this
same binding expression. Unbound callbacks, Entity creation, its initializer ABI,
and removal of ambient current-entity state remain separate reviewable steps.

##### Completed refactor: shared callback argument path

- Moved optional receiver-binding preparation and staging into CallbackArgument,
  sharing its existing closure-construction path with ordinary callbacks.
- InlineCallbackArgument delegates contextual parameter binding to that same
  implementation instead of duplicating signature preparation.
- Removed BoundCallbackArgument and its header, source, build entry, and parser
  dependency. Named-method adapter generation remains ordinary compiler work.
- Binding syntax, receiver evaluation, capture ownership, access rules, and
  runtime behavior are unchanged. No public API documentation changes or
  additional test runtime were needed for this internal consolidation.

Validation:

- The language CTest baseline passed before source changes or a build.
- Workspace MSVC builds passed for tests, compiler, CLI, runtime, and LSP.
- Existing callback and overload regressions passed: 47 cases / 876 assertions.
- The regular Nomad harness passed 141 cases / 644 expectations in both normal
  and no-assertions modes.
- Real package-smoke check and compiler-export/LSP-process CTests passed.
- Removed-type reference and whitespace checks passed.
- No manual gameplay validation, commit, or push was performed.

The class-owned bound-delegate follow-up is completed below. Unbound type
notation and Entity initialization remain separately reviewed work.

##### Completed increment: class-owned bound delegates (preceding baseline)

The user selected bound-values-first: MyClass.MyDelegate denotes an already-bound
callback, and MyClass.MyDelegate.invoke receives the ordinary arguments and
callback without another receiver.

- Added delegate declarations inside open or closed classes and qualified
  external declarations for open classes, including forward owner declarations
  and hub-qualified owners. Struct owners, closed external owners, duplicates,
  and member-name conflicts are rejected.
- Required receiver type is signature metadata. Equivalent signatures owned by
  the same class are compatible; different owners and receiverless signatures
  remain distinct even when their ordinary parameters and return types match.
- Existing CallbackArgument checks an explicit bind receiver or captures
  compatible lexical this through the existing closure path, including
  callbacks that do not otherwise reference this. Binding does not grant
  private access to code declared outside the owning class.
- Callback fields, empty values, isEmpty, and namespace invoke use their existing
  behavior. Declaring a signature does not add an instance field or event bus.
- Host callback adapters verify the captured receiver for nonempty class-owned
  values. Generated module wrappers use the existing CallbackTypeWrapper path
  and ordinary invocation arguments. Receiver types participate in recursive
  type-dependency visibility checks.
- Added regular Nomad regressions for explicit and lexical binding, fun/then
  captures, stored/default/cleared values, and external declarations. Focused
  host tests cover metadata, rejection cases, adapter invocation, and generated
  wrapper freshness.
- Updated the language guide, embedding contracts, and scoped language
  instructions. No new Closure representation, capture store, VM instruction,
  unbound notation, instance trigger API, or Entity factory behavior was added.

Validation:

- Language and remaining CTest baselines passed before edits or a build.
- Workspace MSVC builds passed for tests, compiler, CLI, runtime, and LSP.
- Focused class-owned/bind/generator regressions passed: 8 cases / 52 assertions.
- The regular Nomad harness passed 144 cases / 653 expectations in both normal
  and no-assertions modes.
- Six selected CTests passed: language, remaining, bindings, tooling, compiler
  exports, and LSP process.
- Real package-smoke check passed; normal and no-assertions test runs each
  passed 10 cases / 594 expectations.
- Retained game bindings were current; regenerated editor grammar was
  unchanged. Regenerated documentation staging and strict MkDocs passed.
- No manual gameplay validation, commit, or push was performed.

This records the preceding implemented baseline. The event foundation below
replaces its class-owned delegate surface. Entity creation timing, initializer
results, and removal of ambient current-entity state remain unchanged pending
their own discussion and approval.

##### Completed foundation: delegate closures and class events (original keyword)

The following implementation record uses the original event spelling. The
current message keyword and the separately discussed object-model direction
are recorded in the next section; the rename does not change callable semantics.

The user refined the target into two distinct callable contracts. This section
supersedes the earlier class-owned delegate target and the proposed .Unbound,
closure<Signature>, and callback<Signature> spellings. It records the agreed
direction and remaining decisions, not approval to implement the entire migration.

The user selected event for this increment and approved value.invoke as the sole
event invocation form. The value is a method callback, not an event bus,
notification queue, subscription collection, or implicit stored field.

Confirmed semantic direction:

- Delegate declarations belong at root or hub scope, not class scope. Their
  values are ready-to-call closures: either receiverless or already bound to a
  receiver. Existing bind expressions remain the mechanism for explicit
  creation-time receiver binding.
- A class-scoped method-callback declaration defines a callable type with its
  owning class as the receiver type. Each invocation supplies a compatible
  instance followed by the declared ordinary arguments.
- The declaration defines a type, not a handler body or field. Callback storage
  is separate, and the same stored callback can be invoked on different
  compatible instances. The object holding the field is not implicitly its
  invocation target.
- The demonstrated method-callback types can be public or private, using normal
  class-member visibility. Use fully qualified type names such as Example.OnMove
  in fields and parameters; no implicit class-local type lookup is requested.
- Event ownership identifies the receiver type, not private-access authority.
  A handler declared outside the owning class does not gain access to its
  private members merely because the handler receives an instance of that class.
- In a method-callback argument position, Example.myOnMove selects a compatible
  method reference using the expected signature. Registration supplies no
  invocation arguments and captures no receiver. The method still has its
  declared parameters and return type. Preserve ordinary overload, visibility,
  and auto-static behavior rather than introducing unrelated restrictions.
- In a method-callback argument position, fun and then create anonymous methods.
  Their this is supplied at invocation, never implicitly captured from the
  registration context. In a delegate argument position, those forms continue
  creating closures with their existing lexical receiver behavior.
- The user explicitly approved ordinary enclosing-local captures for anonymous
  method callbacks. Captured values use the existing typed capture propagation,
  ownership, and lifetime rules. Receiving this later does not require handlers
  to be capture-free or justify a second capture store.
- Existing closures must not be silently converted into method callbacks by
  replacing their captured receiver. Any additional explicit conversion or
  binding of an existing method-callback value needs a separately agreed
  contract if existing bind behavior does not already cover it.
- Then retains its existing remainder-of-body and final-callback rules. A
  handler must return the declared result type on every applicable path.
  Ordinary call statements may discard that result; a trigger wrapper only
  propagates it when it explicitly returns the invocation result.

Implemented stored-field syntax:

```nomad
class Example
    private event OnCreate
    event OnMove x:float y:float return bool

    private onMove:Example.OnMove
end
```

The typed field declaration requests its type's normal default initialization;
for this callback type, that is semantically equivalent to an empty handler.
Use the shared stored-field/type lifecycle rather than event-specific
initialization. This does not implicitly approve typed declarations for locals
or other new storage scopes. Preserve explicit runtime failure when invoking an
empty value rather than silently treating it as a notification with no listeners.

The receiver contract is illustrated by:

```nomad
instance1.registerOnMove Example.myOnMove
instance1.triggerOnMoveWith instance2 1.0 2.0
```

Inside myOnMove, this is instance2, not the instance that stored the callback.
An anonymous handler may additionally retain ordinary registration-time locals;
those captures do not change the invocation-selected receiver.

Confirmed first-increment boundaries:

- Event is contextual at class-member declaration position. Ordinary uses of
  event as an identifier elsewhere remain valid.
- Events use handler.invoke instance arguments, including an explicit instance
  for events with no ordinary parameters. Direct handler instance arguments
  calls and event namespace invoke functions are not provided.
- Root/hub delegates keep namespace Delegate.invoke arguments handler and the
  existing bind receiver method/fun/then syntax. Bare value reads and auto-static
  method calls retain their behavior.
- Event declarations remain inside classes, whether open or closed. External
  qualified event declarations are not approved or implemented. Class-owned
  delegate declarations are rejected rather than retained as compatibility
  aliases.
- Bare declaration names and delegate<T> retain signature-selector semantics.
  The existing host catalog and generated wrapper paths support the receiver
  distinction without a new executable representation or implicit conversion.
- Explicit conversion of an existing event value into a bound delegate, or an
  external extension syntax for event types, remains separately gated if needed.
- Separately settle Entity initializer and post-create contracts. Allocation
  remains queued; the new Entity does not exist when the request is registered.
  Agree how it is supplied to the callback, creation ordering and lifetime,
  initializer results, and named initializer behavior before changing factories.

Reviewable next steps:

1. Completed: select event and invoke-only, preserving delegate closure and
   signature-selector behavior.
2. Completed below: one end-to-end generic-language increment using existing
   callable, argument, capture, type-lifecycle, and invocation paths. Replaced
   the class-owned delegate surface without a parallel callable runtime, game
   IDs, current-entity state, or new VM instructions. Stop for review.
3. Review the foundation, then agree the Entity initializer/post-create ABI
   and native/generated module migration scope before changing factories.
4. Migrate remaining ambient this/other consumers before removing game.entity
   and current-entity execution state. Creation, lifecycle callbacks, collision
   callbacks, camera callbacks, and timers remain individually reviewed steps.

Validation for implementation must cover both callable kinds, named and
anonymous handlers, invocation on different compatible instances, typed empty
fields, signatures and visibility, local capture retention, lexical private
access, preserved delegate binding, and rejection of silent receiver rebinding.
Use regular Nomad runtime cases wherever possible and focused host tests for
metadata, ownership, adapters, and generated contracts. Regenerate affected
bindings, editor grammar, and public documentation only when their behavior or
exported contracts change.

Implementation:

- Class event declarations share signature registration with root/hub delegate
  declarations and add owner/visibility metadata. Class-only private types use
  lexical declaring authority; event ownership does not grant private access.
  Ordinary class/foreign member validation precedes owner/event publication.
- Named method references and anonymous fun/then handlers share CallbackArgument
  and existing generated method-call adapters. Event this is an ordinary leading
  invocation parameter, not a capture of the registering receiver. Ordinary
  captures and nested delegate closures use the existing typed capture wiring.
- Callback signature preparation distinguishes pending receiver context, so
  late-inferred event bodies cannot accidentally capture an enclosing this.
  Contextual named references reuse the same adapter factory during inference;
  inference keeps stable callable/AST handles when adapters are appended.
  Callback arity checks exclude the invocation receiver.
- Typed default fields reuse the shared class/struct declaration and lifecycle
  paths; they do not get event-specific initialization or new local syntax.
- Event value.invoke is an ordinary type-local native method using the existing
  call-frame/closure bridge. Complete and zero-width arguments/results retain
  their existing layout and ownership contracts.
- Host adapters validate invocation receivers rather than captured receivers
  for events. Generated wrappers receive the selected instance before ordinary
  arguments and retain no execution context. A retained wrapper-fixture case
  compiles and executes the generated C++ on different instances and caller VMs.
- Updated the language/embedding guides, scoped language instructions, retained
  wrapper-fixture bindings, and generated editor grammar. Existing empty-delegate
  diagnostics, ordinary contextual identifiers, and failed foreign declaration
  behavior are preserved.

Validation:

- Language and remaining CTest baselines passed before edits or an explicit build.
- Workspace MSVC builds passed for tests, compiler, CLI, runtime, and LSP.
- Focused event/bind/generated-wrapper/editor/compatibility regressions passed:
  15 cases / 147 assertions.
- The regular Nomad runtime passed 147 cases / 666 expectations in both normal
  and no-assertions modes, including instance registration and late-inferred
  named/anonymous higher-order event handlers.
- Seven affected CTests passed: language, remaining, bindings, tooling, value
  cleanup, compiler exports, and LSP process.
- Real package-smoke check and both runtime modes passed 10 cases / 594
  expectations each. Retained game and wrapper binding checks, generated editor
  grammar, and regenerated strict staged MkDocs passed.
- No manual gameplay validation, commit, or push was performed.

Next: review this generic language increment, then discuss Entity initialization
using an invocation-selected newly created Entity. Game factory signatures,
queued creation timing, initializer results, game.entity, and ambient execution
state remain unchanged.

##### Current direction: message keyword and class/object representation

The user replaced the class-scoped event keyword with message. The old
declaration spelling is rejected without an alias. Messages remain method
callbacks with invocation-selected this and optional ordinary local captures;
root/hub delegates remain ready-to-call closures. Visibility, qualified type
names, typed empty fields, and handler.invoke instance arguments are unchanged.
Message remains contextual in class-member declarations; message and event
can both be ordinary identifiers elsewhere. This is not a new message queue,
mailbox, subscription mechanism, or game dispatch system.

The rename covers the parser and diagnostics, coupled compiler helper names,
positive and negative regressions, retained wrapper-fixture sources/bindings,
editor grammar, and public language/embedding guidance. Existing engine game
events and unrelated event-named data are unchanged.

Initial class/object assessment (before the binding increment below):

- FunctionType already derives from ClassType, and Closure already derives from
  NomadObject. Callable values therefore use the existing object lifetime and
  reference storage, not a separate ownership runtime.
- Closure still stores native function metadata and typed capture slots rather
  than ordinary ScriptObject fields. CallbackTypeWrapper also has a separate
  HubAdapter-based contract and selects delegate namespace invocation versus
  message object-method invocation.
- A possible next consolidation is to use ordinary class/object member binding
  for callable values, reusing ObjectTypeWrapper and TypeAdapter where their
  contracts fit. Keep the existing capture and call-frame machinery rather than
  building a second environment or execution runtime.
- Preserve signature compatibility, message receiver typing, empty-value
  storage/forwarding, capture ownership, runtime identity checks, and the explicit
  caller VM. Ordinary nominal class identity is not a substitute for the current
  signature compatibility contract.
- Fully replacing native Closure storage with plain ScriptObject layouts or
  source-generated class environments is a larger representation/lowering
  decision. Agree that scope and any invocation/API consequences before changing
  it. The user asked for this assessment; the keyword rename does not authorize
  the architecture change.

Validation:

- The language CTest baseline and MSVC compiler/CLI/runtime/LSP and test builds
  passed. The compiler was bootstrapped before migrating retained module sources,
  then fixture bindings were regenerated before the test build.
- Focused message/bind/generated-wrapper/editor checks passed 10 cases /
  88 assertions, including rejection of the old declaration spelling.
- The regular runtime passed 148 cases / 667 expectations in both normal and
  no-assertions modes, including ordinary message/event identifiers.
- Binding, compiler-export, and LSP-process CTests passed. Retained game and
  wrapper-fixture bindings were current, and editor grammar was regenerated.
- Real package-smoke check and its normal runtime suite passed 10 cases /
  594 expectations. Regenerated strict staged MkDocs passed.
- No object-model architecture change, manual gameplay validation, commit,
  or push was performed. Stop for the representation discussion.

##### Completed increment: ordinary callable object bindings

After discussing the C++ contract, the user requested the next increment.
Delegate and message wrappers now use the ordinary type/object binding path
while preserving source syntax and the existing native callable/capture storage.

- CallbackTypeWrapper now derives from ObjectTypeWrapper and retains only a
  borrowed TypeAdapter in addition to the base object's owning reference.
  There is no second retained closure field, wrapper object, or capture store.
- Generated bind(runtime) and getAdapter() return TypeAdapter instead of
  HubAdapter. Invocation uses method slot zero through ObjectTypeWrapper,
  without a separate delegate function/message method dispatch branch.
- Named delegates receive a private object invocation method for host bindings.
  Their public source namespace invoke API remains unchanged; no source instance
  invoke or direct-call shorthand was added. Message values retain their public
  invoke method and explicit selected-instance argument.
- Type adapters bind the callable signature class itself instead of its shared
  source-facing metadata view. Direct descriptor method resolution reuses the
  existing overload selection engine. Source closure metadata remains available,
  and callback compatibility remains signature-based rather than nominal.
- Shared object validation retains runtime, signature, receiver, and empty-value
  contracts. getClosure() now returns an owning ClosureRef by value;
  getObject() borrows a nullable pointer. Retaining a returned closure therefore
  survives wrapper replacement or destruction without retaining a VM or Runtime.
  Runtime-owned callable metadata must still outlive its values.
- Added host/generated-wrapper regressions for shared object-method invocation,
  retained closure ownership after replacement, moved-from and empty values,
  structural compatibility, invalid object rejection, and callable bindings with
  system closure metadata loaded. Existing full-width/empty struct, failure,
  capture, recursive-signature, and cross-runtime regressions remain.
- Bootstrapped the generator before switching the generated C++ adapter contract.
  Regenerated retained game, foreign-fixture, and wrapper-fixture bindings;
  core, system, and log outputs were unchanged. Updated public C++ embedding
  contracts without changing Nomad language syntax or game factory APIs.

Validation:

- The bindings CTest baseline passed on the clean starting revision before edits
  or an explicit build.
- Workspace MSVC builds passed for tests, compiler, CLI, runtime, and LSP.
- Final focused callable/generated-wrapper/metadata/current-query regressions
  passed 14 cases / 336 assertions.
- The regular Nomad runtime passed 148 cases / 667 expectations in both normal
  and no-assertions modes.
- Seven affected CTests passed: bindings, language, remaining, tooling, compiler
  exports, LSP process, and the external foreign C++ binding-build contract.
- Real package-smoke check and tests passed in both runtime modes, each with
  10 cases / 594 expectations. Retained binding freshness, unchanged regenerated
  editor grammar, and regenerated strict staged MkDocs passed.
- Broader module-runtime integration remains blocked by its pre-existing
  select.byName call at tests/ModuleRuntimeIntegrationTest.cmake:349. The starting
  revision has no such runtime registration, and tests/ModuleGameTest.cpp
  explicitly checks that it is absent. The current nonempty entity-query test
  passes. No obsolete API was restored or unrelated integration fixture changed.
- No manual gameplay validation, commit, or push was performed.

The approved storage-only follow-up is completed below. Full generated-class
and method lowering remains separate; the existing capture and VM execution
machinery must not be duplicated. Entity initializer/post-create contracts,
queued creation, and ambient context removal remain separately gated.

##### Completed increment: shared ordinary field storage for captures

The user selected ordinary-fields-storage-only: reuse ordinary typed object
fields while preserving the existing invocation and capture-copy semantics.
This is a storage consolidation, not full lowering into generated Nomad classes.

- Extracted ObjectFieldStorage from ScriptObject's existing field storage.
  ScriptObject and Closure now share typed field layouts, owned slots, field
  access, and cleanup rather than maintaining separate storage implementations.
- Each callable's existing capture metadata supplies its private layout
  snapshot, using the same stored-field layout records as ordinary objects.
  No new source-visible class, runtime type registration, environment object, or second
  capture store is introduced.
- Closure adopts its complete owned input slots without copying or changing
  their address. Rejected construction leaves the caller's slots untouched.
  Direct host construction, logical zero-width fields, complete struct values,
  scalar-versus-struct access checks, and existing capture index errors remain.
- Ordinary object layouts remain per-instance snapshots, including for objects
  created before a class receives additional fields. Raw field allocation still
  clears storage without running type or script initializers.
- Preserved both existing cleanup contracts: raw object fields retain
  needsFree filtering; adopted capture values run every nonempty type's release
  hook, even for non-resource value types. A new cross-owner regression covers
  this distinction; existing queue ownership expectations were not changed.
- Capture discovery, receiver binding, lexical private access, and invocation
  are unchanged. Captured values are still copied into each call's arguments;
  assigning those arguments does not write back into stored capture fields.
  Referenced objects retain their usual shared-reference behavior.
- No source syntax, wrapper API, BindingGenerator contract, VM instruction,
  function-body lowering, or Entity factory change was made. Public language and
  embedding documentation is unchanged because observable contracts did not
  change; this requested plan records the internal work.

Validation:

- The value-cleanup CTest baseline passed on the clean starting revision before
  edits or an explicit build.
- Workspace MSVC builds passed for tests, compiler, CLI, runtime, and LSP.
- Final focused storage/capture/queue/wrapper regressions passed 46 cases /
  1,014 assertions, including preservation of release hooks without needsFree.
- All five affected CTests passed on the final code: language, bindings,
  remaining, value cleanup, and game storage.
- The regular Nomad runtime passed 148 cases / 667 expectations in both normal
  and no-assertions modes.
- Real package-smoke check and both runtime modes passed 10 cases /
  594 expectations each. Retained game, foreign-fixture, and wrapper-fixture
  binding freshness checks passed without regenerated output changes.
- The previously documented obsolete-selector module integration fixture was
  not changed or used to justify restoring removed APIs.
- No manual gameplay validation, commit, or push was performed.

The approved Entity initializer/post-create follow-up is completed below. Full
compiler-generated callable classes/methods remain an optional, separately
approved architecture discussion, not a prerequisite silently added to Entity
migration.

##### Completed increment: Entity creation messages and explicit named arguments

The user selected Entity messages for both initializer and post-create handlers,
and explicit Entity parameters for named/tile-map initializer functions.
Factories retain their void source result and queued timing.

- Added the source-declared game.Entity.CreationCallback message and used it for
  callback-taking Scene creation methods and their source convenience wrappers.
  CreationCallback avoids the generated deferred-member collision between the
  proposed game.Entity.Callback and the existing game.EntityCallback delegate.
  Update, animation, movement, timer, collision, and Scene callbacks are unchanged.
- Queue processing still constructs and adds the Entity before initialization.
  It passes the same created Entity reference to the initializer and optional
  completion through the existing argument/capture call path. The message's this
  is that Entity, not the registering object's receiver. Ordinary captures keep
  their existing ownership and snapshot semantics; no receiver rebinding or new
  compiler/runtime invocation path was introduced.
- A retained EntityObject reference protects the callback argument lifetime.
  Completion reacquires the native Entity through its existing weak-reference
  validity contract, reporting the normal unavailable-Entity error if an
  initializer removed it immediately rather than dereferencing a stale pointer.
- Named and tile-map initializers remain ordinary compiled, capture-free void
  script functions with one explicit game.Entity parameter. Script file entries
  use params entity:game.Entity. Shared Game::getEntityInitializerId overload and
  signature lookup rejects missing/incompatible names before queueing; the
  factory/map caller reports the failure. No object-script project mapping or
  implicit conversion of ordinary functions into messages was added.
- Preserved initializer-before-completion ordering, ignored empty completion
  values, propagation of initializer errors without completion, and cancellation
  releasing both handlers' captures. Initializer failures do not replace the
  already created Entity or introduce rollback/fatal-error unwinding changes.
- Fixed two generic parsing gaps exposed by these calls: consecutive inline
  callbacks on end fun lines are tracked by class-body and declaration block
  discovery, and message receivers take precedence over legacy this.* dynamic
  names through ordinary member resolution. Added a focused compiled regression;
  no game-specific compiler rule or new opcode was introduced.
- Updated directly dependent source/native fixtures, named smoke-project entries,
  observable game/embedding contracts, retained game bindings, and editor grammar.
  Ordinary legacy functions retain their current context behavior; typed message
  this does not fall back to legacy dotted members or grant private access.

Validation:

- The full startup CTest baseline timed out before implementation. It is not
  claimed passing or rerun as a proxy for the focused creation contracts.
- Workspace MSVC builds passed for tests, compiler, CLI, runtime, and LSP.
- Final focused creation, named/tile-map, cancellation, failure/removal,
  interface, and generic scanner regressions passed 10 cases / 237 assertions.
- The regular Nomad runtime passed 148 cases / 667 expectations in both normal
  and no-assertions modes. Real package-smoke check and tests passed in both
  modes with 10 cases / 594 expectations each.
- Six affected CTests passed: language, bindings, remaining, compiler exports,
  LSP process, and packaged automated graphical initialization. The final
  remaining and packaged smoke reruns passed after the scanner assertion and
  completion validity guard were completed.
- Focused existing Entity update/arrival and queue-ownership regressions passed,
  confirming those delegate contracts are unchanged. Retained game bindings were
  current and exported editor grammar was regenerated.
- Strict documentation validation was attempted but is blocked: the Python
  launcher and installed Python executable cannot be executed under current OS
  permissions. No alternative interpreter was installed or copied to bypass
  that restriction. Documentation staging/strict MkDocs is not claimed passing.
- The broader runtime-integration fixture's obsolete selector calls remain
  untouched; only its directly dependent creation signatures/calls were migrated.
  No removed selector API was restored.
- No manual gameplay validation, commit, or push was performed.

The approved update-only message follow-up is completed below. Keep ready-to-call
delegates where their closure contract is intended. Remove game.entity and
ambient execution state only after their remaining consumers are migrated.
Full callable class/method lowering remains separately gated and optional.

##### Completed increment: selected-receiver Entity update messages

The user selected a dedicated game.Entity.UpdateCallback message rather than
renaming CreationCallback or changing other Entity callback contracts.

- Added the source message declaration and typed private update-handler field.
  Entity.onUpdate now accepts this parameterless void message; its this is the
  entity being updated, not an implicitly captured registering receiver.
  Ordinary local captures remain available after registration returns.
- Native getter and setter share the source field through existing generated
  bindings. Empty values disable only the handler, and the getter normalizes
  them to an empty ClosureRef. Message validation rejects ordinary delegates or
  free functions without replacing the existing stored handler; no implicit
  receiver rebinding or compatibility shim was added.
- Dispatch retains the selected handler and EntityObject, supplies that Entity
  through the existing argument/capture call path, and checks native receiver
  availability before continuing. Immediate removal during a handler raises the
  normal unavailable-Entity error instead of using a deleted native receiver.
- Preserved before-system -> update message -> after-system -> movement/animation
  ordering, Scene pause behavior, caller/host VM ownership, and current context
  handling. Active handlers finish through self-replacement/clearing; a handler
  installed by a before-update system can run in that update. Errors still
  propagate without rollback or running later phases.
- Added selected-receiver regressions: one message created in a separate
  registering object's method can update different Entity instances while
  retaining explicit requester/data captures. Covered invalid native replacement,
  source/default storage, capture release, immediate receiver removal, update
  ordering/pause, and unchanged Scene/arrival delegates.
- Migrated dependent tests and the smoke project's update registration. Its
  inline message passes this explicitly to the ordinary followMouse function.
  Regenerated retained game bindings and exported editor grammar; updated the
  observable game/embedding contracts.
- CreationCallback, Scene callbacks, arrival, animation, camera, collision, timer,
  and system callback contracts remain unchanged. No compiler, VM instruction,
  alternate dispatch runtime, game.entity removal, or ambient-context
  rearchitecture was included.

Validation:

- The bindings CTest baseline passed on the clean starting revision before edits
  or an explicit build.
- Workspace MSVC builds passed for tests, compiler, CLI, runtime, and LSP.
- Focused update receiver/capture/ownership/order/removal/legacy-rejection and
  existing lifecycle regressions passed 7 cases / 274 assertions.
- Seven affected CTests passed: bindings, remaining, game callbacks, game storage,
  compiler exports, LSP process, and packaged automated graphical initialization.
- The regular Nomad runtime passed 148 cases / 667 expectations in both normal
  and no-assertions modes. Real package-smoke check and both runtime test modes
  passed 10 cases / 594 expectations each.
- Retained game binding freshness and regenerated exported grammar checks passed.
- The previously timed-out full startup baseline was not repeated or claimed
  passing. Strict documentation validation remains blocked by the previously
  reported sandbox denial of Python executable access; no alternate execution
  route or interpreter installation was used.
- No manual gameplay validation, commit, or push was performed.

Next: review this update increment, then discuss Entity arrival and animation
completion receivers as separate changes. Camera/collision, timers and systems
also retain their current contracts until reviewed. Do not remove game.entity
or ambient execution state while their remaining consumers still depend on it.

##### Completed increment: root Entity/Scene and CreationMessage names

The user moved Entity and Scene outside the game hub and renamed only the
creation message. Earlier implementation records above retain their historical
qualified names; the current public types are Entity, Scene,
Entity.CreationMessage, and Entity.UpdateCallback.

- Removed the outer game hub wrappers from both class declarations, preserving
  their open-class, private-constructor, field, method, and lifetime contracts.
  The former game.Entity/game.Scene type names and CreationCallback declaration
  are removed without aliases.
- Updated module return types and selection predicates, native type lookups,
  object-script receiver mappings, generated handle references, consuming
  scripts, and directly dependent fixtures. The game.entity/game.scene accessors
  still belong to the game hub and return the root types.
- The game.EntityCallback and game.SceneCallback ready-to-call delegate types
  remain hub-scoped, and UpdateCallback keeps its existing name. No creation,
  update, arrival, animation, Scene lifecycle, timer, collision, or context
  behavior was intentionally changed.
- Regenerated retained game bindings and editor grammar. Generated C++ handles
  are now nomad::generated::game::Entity and Scene, with
  Entity_CreationMessage for the creation signature. Native engine Entity/Scene
  names are unchanged; dependent code keeps generated handles qualified.
- Extended the existing startup/interface regression to verify root annotations,
  selected creation receiver metadata, absent legacy aliases, and absence of
  Entity/Scene class members from the game hub. Existing receiver, constructor,
  queue, update, query, and source-only tests exercise the renamed contracts.
- Updated source-injection fixtures to use the classes' new indentation.
  Validation also exposed an early auto-static parser check while an overloaded
  callback's receiver signature was still pending. Deferred that check until
  the callback signature resolves, preserving ordinary lexical this assignment;
  added a regular Nomad runtime regression rather than a game-specific rule.
- Updated public game/embedding documentation and SDK guidance. No compatibility
  shim, extra type, message runtime, VM instruction, or lifecycle redesign was
  introduced.

Validation:

- The bindings CTest baseline passed on the clean starting revision before edits
  or an explicit build.
- Workspace MSVC builds passed for tests, compiler, CLI, runtime, and LSP.
- Focused root/alias/message/creation/update/query/source-only checks passed
  10 cases / 416 assertions. The corrected constructor/storage/pending-receiver
  rerun passed 6 cases / 239 assertions.
- The regular Nomad runtime passed 149 cases / 668 expectations in both normal
  and no-assertions modes, including the new pending receiver regression.
- Nine affected CTests passed: language, bindings, remaining, game state,
  game storage, game callbacks, compiler exports, LSP process, and packaged
  automated graphical initialization.
- Real package-smoke check and both runtime test modes passed 10 cases /
  594 expectations each. Retained game bindings were current and exported
  editor grammar was regenerated.
- The full startup suite remains subject to its previously reported baseline
  timeout; focused startup/interface checks passed. Strict documentation
  validation remains blocked by the previously reported sandbox denial of
  Python executable access and is not claimed passing.
- No manual gameplay validation, commit, or push was performed.

Next: review this naming migration, then return to the separately gated arrival
and animation-completion receiver discussion. Keep game.entity, game.scene, and
other ambient context contracts until their remaining consumers are migrated.

##### Completed increment: explicit Scene handlers and retiring ambient accessors

The user approved migrating scene handlers and named initializers to explicit
receivers, migrating their callers, and removing game.entity/game.scene.

- Added source-declared Scene.CreationMessage and Scene.UpdateCallback,
  mirroring the Entity creation/update names. Scene pre-update and post-update
  registration share Scene.UpdateCallback.
- Scene creation passes the newly created Scene to its initializer and optional
  completion handler. Named initializers are ordinary compiled, capture-free
  void functions taking one Scene argument. The dedicated scene initializer
  resolver selects that signature and reports missing/incompatible names
  before queuing, following the existing Entity initializer approach.
- Kept creation queued, initializer-before-completion ordering, existing local
  captures, host ownership, callback replacement/clearing, and internal game
  execution context. Lifecycle dispatch retains the active receiver and stops
  if a handler immediately removes its Scene.
- Removed the source and native game.entity/game.scene accessors and the
  unused game.SceneCallback declaration, with no aliases. The remaining
  game.EntityCallback uses and game.isInScene are unchanged.
- Updated native/generated signatures, source-loading fixtures, inline script
  tests, module integration snippets, and the real package-smoke project.
  Added selected-receiver reuse and immediate-removal regression cases.
  Existing creation tests now cover explicit Scene arguments, message handlers,
  overload selection, and early rejection of incompatible named initializers.
- The game module's legacy scene/other context-name precedence remains
  unchanged. New explicit parameters and interpreter variables use unambiguous
  names. A shared compiler lookup fix gives typed message receivers the normal
  this-member resolution already used by class receivers; queued Scene creation
  exercises a method call through that receiver.
- Simplified affected declaration comments and current game/embedding/language
  documentation to purpose and observable behavior. Removed callback VM/frame
  plumbing and migration-history descriptions from those API sections.
- Regenerated retained game bindings and exported editor grammar. Binding
  freshness checks passed.

Validation:

- Direct baseline CTests passed for bindings, game state, and game callbacks
  before edits or an explicit build.
- Workspace builds passed for tests, compiler, CLI, runtime, and LSP.
- Focused native checks passed 13 cases / 523 assertions. After limiting
  receiver-scope discovery to this-prefixed names, the targeted follow-up
  passed 4 cases / 105 assertions.
- The real package-smoke project check passed. Its behavioral tests passed
  10 cases / 594 expectations in both normal and no-assertions modes.
- The regular Nomad runtime passed 149 cases / 668 expectations in both modes.
- Nine affected CTests passed: bindings, language, game state, game storage,
  game callbacks, compiler exports, LSP process, module script staging, and
  packaged graphical smoke.
- LSP and packaged smoke initially reached their unchanged subprocess timeouts.
  Their final isolated reruns passed without increasing those limits. The LSP
  retry required cleaning the fixture directory left by its timed-out attempt.
- Full startup remains subject to its earlier baseline timeout. Strict MkDocs
  validation remains blocked by the previously reported sandbox Python denial;
  neither is claimed passing.
- No manual gameplay validation, commit, or push was performed.

Next: review this increment. Arrival and animation-completion receiver changes
remain separate.

##### Completed increment: Entity arrival message receivers

The user approved Entity.ArrivalMessage with the arriving Entity as this.
This increment covers movement arrival only; animation completion and other
callback families retain their existing contracts.

- Use the existing class-message machinery for both moveToThen overloads,
  ordinary typed default handler storage, and steering's returned notification.
- Supply the arriving Entity as the explicit receiver through the existing
  Game dispatcher. Retain the active handler and receiver while it runs, and
  reject an immediately removed receiver before later Entity update phases.
- Preserve ordinary captures, one invocation per completed request, movement
  math, physics effects, timing, cancellation, retained-handler lifetime,
  rearming, and exception behavior. Ready-to-call delegates/free functions are
  not implicitly converted to messages.
- Migrate directly dependent native/generated callers and existing Nomad
  fixtures. Cover selected receiver versus explicit owner capture, shared
  handlers across multiple arriving entities, invalid native replacements,
  and immediate receiver removal.
- The user retained this.moveToThen and approved removing only other.moveTo
  and other.moveToThen in this increment, using Entity[] loops instead.
  Keep both this movement forms and register them in the existing source-type
  binding phase so the arrival parameter uses Entity.ArrivalMessage. All
  remaining other APIs retain their current contracts.
- Regenerate retained game bindings/editor grammar, update purpose/behavior
  API docs, validate the bounded change, and stop for review.

Validation:

- The direct game-state CTest baseline passed before edits or an explicit build.
- Workspace builds passed for tests, compiler, CLI, runtime, and LSP.
- Focused arrival, cancellation, rearming, lifetime, removal, and geometry
  coverage passed after the approved movement-alias adjustment. Its final
  targeted this/Entity[] follow-up passed 2 cases / 120 assertions.
- Five affected CTests passed: game state, game storage, bindings, compiler
  exports, and packaged graphical smoke. The package check first reached its
  existing subprocess timeout; an isolated rerun passed without changing limits.
- The final real package-smoke check passed, and its normal and no-assertions
  test modes each passed 10 cases / 594 expectations.
- Retained game bindings are current and exported editor grammar is regenerated.
- Broader module-runtime integration retains its previously identified obsolete
  selector fixture; it is not claimed passing. Strict documentation validation
  remains blocked by the previously reported sandbox Python denial.
- No manual gameplay validation, commit, or push was performed.

Next: review arrival messages, then discuss animation-completion receivers and
the remaining callable-ID animation overloads before changing that family.
Retirement of the remaining other APIs is separate from this movement-only
increment; future multi-entity work should use Entity[] and explicit loops.

##### Implemented increment: Entity animation-completion message receivers

The user approved Entity.AnimationEndMessage with the animated Entity as this,
ClosureRef-only native completion APIs, retained this animation context calls,
and removal of only other.playAnimation/other.playAnimationAndThen.

- Use an ordinary class message and typed default completion field, preserving
  source playAnimation/playAnimationThen settings and deferred playback.
- Invoke on the animated Entity through the existing dispatcher, retaining the
  active handler and receiver. Reject an immediately removed receiver before
  frame/countdown reload continues.
- Preserve captures, repeat/reverse boundaries, frame suspension, handler
  retention, self-replacement/clearing, and stop/rearm ordering.
- Remove CallableId overloads of Entity::setOnAnimationEnd/playAnimation.
  Keep the ClosureRef methods with an optional empty completion on playAnimation.
  Invalid values must not mutate the existing request or handler.
- Bind this.playAnimation/this.playAnimationAndThen in the existing source-type
  phase, as for movement. Use Entity[] loops instead of the two removed other
  animation aliases; other callback/property families remain unchanged.
- Migrate native callers and Nomad fixtures; cover selected receivers versus
  explicit owner captures, shared handlers, rejected replacements, immediate
  removal, retained this calls, and source-only ordinary message invocation.
- Regenerate game bindings/editor grammar and update purpose/behavior API docs.

Validation:

- The game-state CTest baseline passed before edits or an explicit build.
- Workspace builds passed for tests, compiler, CLI, runtime, and LSP.
- All 13 focused animation cases passed, with 397 assertions. Coverage includes
  repeat/reverse boundaries, frame suspension, shared and selected receivers,
  explicit owner captures, invalid replacements, lifetime cleanup, rearming,
  immediate removal, retained this calls, and source-only invocation.
- The real package-smoke check passed; normal and no-assertions test modes each
  passed 10 cases / 594 expectations.
- Retained game bindings are current and exported editor grammar is regenerated.
- Binding and compiler-export CTests passed. Compiler exports first reached a
  subprocess timeout, then passed in isolation with unchanged limits.
- Packaged graphical smoke remains unverified: attempts reached the existing
  30-second compilation or initialization subprocess timeout, including isolated
  retries. No timeout limit was increased or check bypassed.
- Strict documentation validation remains blocked by the previously reported
  sandbox Python denial. Full startup, broader integration, and manual gameplay
  are not claimed passing. No commit or push was performed.

Next: resolve the packaged-smoke validation timeout before continuing feature
migration. Then review timer callback receivers and cancellation/lifetime
contracts; camera/collision, systems, and remaining other APIs stay separately
gated.

##### Completed increment: On-prefixed game message names

The user approved a rename only. On is a naming convention, not a compiler or
language requirement.

- Entity message names become OnCreation, OnUpdate, OnArrival, and
  OnAnimationEnd. Scene message names become OnCreation and OnUpdate.
- Keep registration methods, stored field names, ordinary delegates, generic
  message fixtures, callback signatures, receivers, captures, lifetime,
  dispatch order, and all other behavior unchanged. Do not add old-name aliases
  or naming checks.
- Update dependent source/native references, generated C++ wrapper names,
  current API documentation, SDK guidance, and the naming guide. Earlier
  engineering records retain the spellings used for their historical steps.
- Regenerate retained game bindings and exported editor grammar. Extend the
  existing interface regression to verify that previous type names are absent,
  then validate the renamed source, bindings, and consumer interfaces.

Validation:

- The direct compiler-export CTest baseline passed on clean revision 342a9499
  before edits or an explicit build.
- Workspace builds passed for tests, compiler, CLI, runtime, and LSP.
- Seven focused interface and receiver cases passed, with 369 assertions.
  The former six type names are absent, while the existing registration
  methods and representative creation/update/arrival/animation paths work.
- The regular Nomad runtime passed 149 cases / 668 expectations, including
  unchanged message declarations without an On prefix.
- The real consumer check passed; both assertion modes passed 10 cases /
  594 expectations each.
- Retained bindings are current, editor grammar is regenerated, and the
  compiler-export CTest passed after the rename.
- Old spellings remain only in historical plan records and explicit
  old-name absence assertions. No compiler, VM, delegate, or naming-enforcement
  changes were made.
- The earlier packaged-smoke timeout and sandbox-blocked strict documentation
  validation remain separate limitations; neither is claimed passing here.
  No manual gameplay validation, commit, or push was performed.

##### Completed increment: retire redundant flat Entity action registrations

The user approved proceeding with dotted-identifier retirement. This first
reviewable slice removes only action registrations already covered by complete
Entity member APIs; it does not change contexts, dynamic variables, missing
member APIs, lexer/parser behavior, callback signatures, or native ownership.

- Remove 16 literal dotted native function registrations: both this/other body
  setup forms, tracked velocity set/clear and sprite-anchor setters, plus the
  four retained ambient this movement/playback calls.
- Keep ordinary typed Entity methods, including typed this inside Entity
  methods/messages. Use explicit Entity[] loops instead of ambient broadcasts.
- Remove unused registration helpers and the shared body-function include.
  Preserve the existing source body-enum/native-physics compatibility check
  and module compiler hook.
- Migrate directly dependent application snippets and tests to existing Entity
  methods. Preserve tracked velocity side effects by using setVelocity rather
  than raw PointF edits; leave raw velocity and cancellation behavior unchanged.
- Verify absent flat registrations and retained typed member behavior, update
  purpose/behavior docs, regenerate editor exports and check binding freshness.

Validation:

- The direct compiler-export CTest baseline passed on clean revision becc5313
  before edits or an explicit build.
- Workspace builds passed for tests, compiler, CLI, runtime, and LSP.
- All 12 focused native cases passed, with 430 assertions. Coverage verifies
  absent flat registrations, typed this and explicit receiver/array calls,
  source/host metadata, body validation/rebuild timing, tracked versus raw
  velocity physics effects, and sprite-anchor behavior.
- The real consumer check passed; both assertion modes passed 10 cases /
  594 expectations each.
- Retained bindings are current and exported editor grammar is regenerated.
- Compiler-export and packaged graphical-smoke CTests passed after the cleanup.
  The earlier packaged-smoke timeout did not recur in this validation.
- A live API export confirms 42 remaining literal dotted native function names:
  21 this names and 21 other names, down from 58. The 86 dotted dynamic-variable
  registrations are unchanged.
- Strict documentation validation remains blocked by the previously reported
  sandbox Python denial. The broader old-selector integration fixture was not
  changed or claimed passing. No manual gameplay, commit, or push was performed.

Next: review this cleanup, then retire redundant dynamic-variable façades.
Remaining Entity API gaps, custom contexts, script-entry qualification, and
dot-token parsing require their own bounded decisions and implementation.

##### Completed increment: explicit collision arrays and complete other retirement

The user approved removing the other variable context and dynamic variables,
using ordinary Entity[] arguments, messages, and Nomad code wherever possible.
The approved collision messages are Entity.OnBeginCollision and
Entity.OnEndCollision, each taking other:Entity[] with the receiving Entity as
this. Keep one call per existing notification, not per-frame aggregation; an
absent Entity counterpart is an empty array.

- Store collision handlers and mask registrations in Nomad; perform filtering
  and explicit multi-entity work with ordinary arrays and loops. Keep C++ at the
  physics boundary and genuine engine/resource operations.
- Add the missing direct Entity layer, text, and sprite properties by forwarding
  existing native setters/getters. Implement movement queries in Nomad.
  The user deferred typed textAlignment when source enums could not represent
  its existing nonsequential native values. Keep alignment and
  this.text.alignment unchanged rather than add enum syntax or alter values.
- Remove all 44 other dynamic registrations, the 21 flat other functions, the
  OtherEntityVariableContext and mirrored variable map, and ambient selected-
  entity-list plumbing in game execution and debugging.
- Migrate consumers and regression fixtures to explicit references and arrays.
  Keep this/scene contexts and unrelated timer/input/system callback contracts
  for separate increments; do not introduce a second routing framework, VM
  instructions, or compiler special cases.
- Preserve notification timing, masks, captures, receiver availability, native
  rendering/physics effects, and host VM ownership. Regenerate bindings/grammar
  and validate the zero-other-context/API result before stopping for review.

Validation:

- The game-callback CTest baseline passed on clean revision e3b8880c before any
  edit or explicit build.
- Workspace builds passed for tests, compiler, CLI, runtime, and LSP.
- The initial focused pass succeeded in eight cases. After correcting a new
  test's unsupported string concatenation, seven focused cases passed with
  560 assertions, including collision snapshots, mask replacement, receiver
  removal, direct layer/text/sprite members, Font ownership, and zero other APIs.
- Storage fixtures now bind the required Entity member implementations; the
  geometry-error fixture includes the Font native type dependency and checks
  the required error content across the complete diagnostic set.
- Seven affected CTests passed: game state, game storage, game callbacks,
  remaining tests, bindings, compiler exports, and packaged graphical smoke.
- The regular Nomad runtime passed 149 cases / 668 expectations. The real
  consumer check passed, with 10 cases / 594 expectations in each assertion mode.
- Retained bindings are current and exported editor grammar is regenerated.
- A final serial live API export confirms no other functions, dynamics, or
  ambient context remain. The remaining legacy registrations are this-only:
  17 flat native functions and 44 dynamic variables (43 dotted plus bare this).
- An earlier inventory export ran during CMake staging and saw temporarily
  missing SDK files; the final serial export passed without changing SDK paths.
- Strict documentation validation remains blocked by the previously reported
  sandbox Python denial. No manual gameplay, commit, or push was performed.
  Unrelated naming-guide changes were preserved.

Next: review this increment, then retire redundant this dynamic-variable
facades and agree the remaining this/scene custom-context and dotted-name
language migration separately. Typed text alignment remains deferred; no enum,
lexer, parser, VM, or unrelated callback-family changes were introduced.

##### Pending migration follow-ups

- Review moving function, method, property, type, and parameter documentation
  from C++ registrations into Nomad declarations. Check existing documentation
  metadata and generation first, agree any required source documentation syntax,
  and preserve public API documentation and host contracts during migration.
- Review the host-owned pre-run POC and the remaining module compiler-extension
  surface. Game no longer wraps compilation; broader consolidation of compiler
  callbacks remains separate from the configure/pre-run/run/shutdown lifecycle.

The Image, source documentation, Audio completion, and pre-run increments above
are implemented. Further compiler API changes or splitting module/application
compilation require a separate discussion.

##### Unit-test performance: steps 1 and 2 implemented; step 3 under discussion

The source-state migration is paused while improving test turnaround. The user
approved updating this plan and implementing scheduling/sharding and fixture/
compilation reductions before discussing the dedicated Nomad test module.

The audit used existing timings rather than rerunning the full suite. One
remaining-unit run spent about 302 of 406 seconds in 73 game-module cases and
48 seconds in 14 startup cases. Selected-group runs were launched separately
despite the existing four-worker preset. Language data tables also repeatedly
construct fresh runtimes and compile the full system module.

1. Scheduling and process sharding:
   - Add unit-only presets and a workspace CMake task that submits the unit set
     in one invocation, preserving the existing four-worker limit.
   - Split the large game portion into disjoint state, stored-object, callback/
     service, and startup/support shards. The remaining group stays the catch-all
     for other cases, including new tests.
   - Keep separate processes, independent shard reports, and the existing serial
     packaging/distribution checks. Do not introduce threaded execution of cases
     sharing SDL, Runtime state, or global lifetime counters.
   - Verify the exact test partition and observed concurrent scheduling. The
     external selected-test tool is not reimplemented inside the repository.
2. Fixture and compilation reductions:
   - Remove game-fixture preparation from pure physics-resource cases.
   - Compile the common game fixture's system/init/geometry sources in one pass,
     without changing their source-loading or execution contracts.
   - Keep the normal language fixture lightweight; use an explicit specialized
     fixture for full system-module tests.
   - Batch the integer/float/comparison data tables and repeated control-flow
     inputs, preserving all rows and folded/VM/interpreter distinctions.
   - Remove the proven duplicate string-getter runtime check while retaining its
     compile-time contract and broader identity regression.
   - Preserve failure, ownership, legacy-context, and baseline regression coverage;
     do not suppress known failures to improve the reported runtime.
3. Dedicated Nomad test-module discussion:
   - Start with a test-only module and thin ordinary C++ runner, compiling valid
     behavioral suites once per isolated cohort.
   - Use existing functions, assertions, source loading, and invocation APIs.
     No new syntax, opcodes, reflection, or module-loader architecture is approved.
   - Keep deliberate compiler rejection, metadata/opcode inspection, host ABI,
     ownership/failure injection, editor, and process cases in C++.
   - Agree discovery, reporting, isolation, and pilot coverage before implementing
     this step. A fresh VM alone does not reset shared Runtime/hub state.

Validate steps 1 and 2 together, record coverage and timing evidence, then stop
for the step-3 discussion. Do not resume animation lookup or other game-state
migration implicitly.

Steps 1 and 2 implementation:

- Four disjoint game process shards now separate source-state, stored-object,
  other callbacks/services, and startup/support cases. The remaining group is
  still the catch-all. Each shard writes its own detailed XML report.
- Every configure preset has a matching unit-only test preset with four workers.
  The default workspace test task selects that preset and submits the unit set
  together. The full-test task remains available; packaging/distribution
  serialization is unchanged.
- Nine pure physics-resource cases no longer construct the game fixture.
  Common game system/init/geometry setup now compiles in one pass.
- LanguageTestFixture registers native primitives without loading system source
  files. SystemLanguageTestFixture explicitly loads those files where needed.
  A geometry-constructor regression that depends on math uses that specialized
  fixture; its original failure/cleanup expectations are retained.
- The three operator tables now compile once per table instead of creating 112
  fresh compile/run instances. All literal and parameter/value-path rows remain.
  Repeated control-flow inputs also reuse their compiled function.
- The duplicate string-getter runtime check is removed, with its static type
  contract and broader per-runtime identity coverage retained.

Validation:

- Exact XML-report comparison against the pre-change inventory verifies 1,977
  distinct retained Boost cases, each executed by exactly one shard. There are
  no missing or additional cases; only the approved duplicate was removed.
- The SDK-driven unit runs retain the same seven assertions in three known
  regression cases. No baseline expectation was changed or suppressed.
- ALL_BUILD, value-cleanup, source staging, exports, LSP, module/runtime,
  distribution, graphical package smoke, and strict regenerated documentation
  pass. Package integration timed out once at its existing 60-second limit and
  passed on an unchanged targeted retry.
- The user also ran MSVC and GCC, reporting all tests passing with MSVC and the
  same three regression cases failing with GCC. GCC was substantially faster.
  Comparable aggregate elapsed times were not supplied.
- This SDK's generic CMake testing tool dispatches groups in separate
  invocations, even without selectors. It cannot launch workspace tasks in this
  session. Consequently the new aggregate task's concurrency and total-time
  improvement have not been measured here; the four-worker presets, task mapping,
  disjoint filters, and case coverage are verified.

Step 3 reviewed direction, not yet implemented:

- Add an ordinary test module running through the regular Nomad runtime and its
  existing application VM. Prefer Nomad for the registry, registration,
  iteration, execution, expectation accounting, and reporting. Do not create a
  separate test runtime or a Runtime per case.
- Application and module tests live under their own tests directory by default,
  with configurable directories. The proposed nomad test command and existing
  forwarding wrappers select test execution without running application entry
  code or the game loop. Normal execution and packaging exclude test sources.
- Test-file entry functions execute first to register named callback cases.
  A source TestInstance class, rather than a struct collection element, holds
  each name and callback in a shared test-module hub registry. Registered test
  bodies execute only after registration completes.
- Keep assert unchanged. Ordinary expect functions record nonfatal failed
  conditions, with caller filename/line values supplied through the existing
  source-argument machinery. These values behave as string/int; their parameter
  annotations retain caller-information metadata. Unexpected runtime faults
  and assertions keep their existing behavior.
- Generalize enumeration into the system hub rather than adding a test-specific
  discovery function. The proposed foreign getFunctions accepts a delegate<T>
  signature descriptor and returns Array1<T>. It queries compiled metadata; file
  discovery and compilation remain in normal startup.
- Delegates represent signatures; closures/callbacks are executable objects.
  Bare delegate is a type-erased signature descriptor, backed by its own
  C++-registered $GenericDelegate internal type. It exposes signature metadata,
  not invoke or empty members. Do not register it as an ordinary parameterless
  void callback or fabricate a Closure to represent a signature.
- delegate<T> is a typed signature selector. Passing TestScript selects that
  declared signature; the returned Array1<TestScript> contains executable closure
  objects of the matching callback type, not signature descriptors. Existing
  closure storage, captures, and ownership remain unchanged.
- Signature metadata describes the declared delegate; closure/function metadata
  describes its executable target. Typed callback compatibility and invocation
  remain checked. Existing named-delegate namespace helpers are not removed by
  introducing the metadata-only generic descriptor.
- The delegate-callback pseudo-parameter retains its separate internal
  identity and expanded argument behavior. Generic signature
  descriptors must not overwrite or impersonate that registration.
- Callable metadata supports ordinary filtering by short/qualified name,
  source module, filename/path, and file-entry status. Module identity is not
  inferred from an enclosing hub. Filtering must distinguish registration
  entry bodies from helpers declared in the same file.
  A FunctionSelector that inspects a function's name/module/file receives
  closure/function metadata, not the delegate signature selector; its erased
  callback-view parameter spelling still requires review.
- Callable template inference and nested return-type substitution are generic
  compiler capabilities, not special cases for getFunctions. An explicit <T>
  list after the function name is not required by the proposed syntax; implicit
  type variables still need a consistent resolution/diagnostic rule.
- Compile and initialize once per suite/cohort. Give each test its own locals/
  test object; use separate cohorts where fresh declarations or mutable global
  initialization are required. A fresh VM alone does not reset Runtime state.
- Report each case and return a failing process status when expectations fail.
  Module CTest entries use the same regular-runtime test command.
- Pilot valid operator and control-flow behavior first. Retain deliberate
  compiler errors, folded/opcode inspection, native ABI/lifetime/failure injection,
  and editor/process tests in C++. Compare equivalent coverage and timing before
  removing superseded C++ behavior cases.

Agreed prerequisite sequence:

1. Metadata-only generic-delegate type and typed signature selectors, with
   signature metadata separate from closure/function metadata and no generic
   invoke/empty members. Preserve ordinary typed closure, registration, and dispatch behavior.
2. Foreign callable template inference and getFunctions with typed Array<T>
   results, using existing catalog and collection mechanisms.
3. Loop-based source filtering and the Nomad-first test POC on the regular
   runtime, including the separate expect contract and caller information.
4. Source queryFunctions with a trailing FunctionSelector predicate when generic
   Nomad function bodies are supported; reuse getFunctions rather than adding a
   second native discovery/filtering implementation.

Implement one reviewable prerequisite at a time. Do not silently extend these
decisions into dynamic invocation, new opcodes, general reflection, collection
semantics, or changes to ordinary assertion, callback registration, or dispatch behavior.

##### Delegate signature foundation: implemented and validated

The initial storage/property implementation described in this subsection is
superseded by the reviewed boundary cleanup below.

The user approved immutable descriptor objects borrowing existing catalog
metadata, with typed-selector defaults selecting their declaration and bare
delegate defaults unbound. The internal $GenericDelegate has its own
metadata-only type; it is not an ordinary parameterless callback declaration
and has no invoke/empty members.

Source delegate and concrete delegate<T> annotations now use the shared type
lookup and existing parameterized-type cache. Named signature values load
canonical descriptor constants through ordinary expression, interpreter, and
format-string paths. They expose read-only declaration name, parameter count,
and return type name. Existing callback objects, captures, and typed namespace
invocation remain distinct and unchanged.

TypeManager owns the declaration and its descriptor, retaining stable IDs and
metadata. Runtime owns constant caching and property registration. Signature
objects retain no VM or Interpreter. A public source-type spelling allows the
internal generic type to be named without exposing dollar-prefixed source
identifiers. The expanded native delegate-callback parameter retains its separate
$DelegateCallback identity and existing argument behavior.

Selector types are not mistaken for source classes by binding generation.
Native allocation-failure coverage retains its original incomplete-declaration
and publication contracts: specialization storage is prepared before publishing
the selector type. IdentifierDefinition retains its union-held DelegateId;
constant IDs are obtained only on value-loading paths.

Focused source/host tests cover concrete and erased parameters/returns,
compatible and incompatible selectors, source fields, typed defaults,
canonical values across catalog growth, immutable metadata, callback separation,
unbound access, and interpreter use. Existing callback registration/dispatch and allocation
regressions remain applicable.

ALL_BUILD, bindings, tooling, value cleanup, compiler exports, the LSP process,
the regular-runtime signature/typed-callback integration check, existing game
binding freshness, and refreshed strict MkDocs validation pass. Language (842)
retains only its known catalog assertion; remaining core (720) retains the two
known logging assertions; stored-game coverage (11) retains the four known
constructor-cleanup assertions with unchanged relative counts. No baseline
expectations were suppressed or changed.

The regenerated grammar matches a second generation byte-for-byte. Editor
hover/signature help uses the public delegate spelling, not $GenericDelegate.
Other game shards, full packaging/distribution, and manual gameplay were not
rerun for this foundation slice.

##### Delegate signature boundary cleanup: implemented and validated

The user approved clarifying the legacy delegate-callback API, keeping signatures
entirely separate from constants, and declaring public signature metadata in
the system module's Nomad sources.

- Keep the two-slot delegate-callback registration type separate from signature
  descriptors. The original DelegateCallbackType, $DelegateCallback, and
  getDelegateCallbackType names are restored after terminology review.
  Compiler argument/factory APIs and native users use the same vocabulary.
  Preserve DelegateIds, closures, stack layout, and dispatch behavior.
- Remove the signature ConstantId/cache API and all constant-backed signature
  expression, interpreter, and formatting paths. Runtime.getDelegateSignature
  returns the declaration's canonical strong descriptor reference.
  Named/typed defaults use the existing type-default instruction; formatting
  retains an explicit signature segment. No new VM instruction is needed.
- Declare system.DelegateSignature once in system.nomad, with a private
  constructor and read-only foreign name, parameterCount, and returnTypeName.
  Native delegate/delegate<T> types use that source class for member lookup on
  the same descriptor object. Bind those foreign getters through the existing
  system source-binding path, without wrapper objects or duplicated properties.
  Metadata requires the system sources; core signature values remain available
  without them.
- Update dependent host/compiler/editor test sources for the renamed APIs,
  canonical signature access, and metadata module requirement.
- Per the user's temporary instruction, skip unit tests for this iteration.
  Validate ALL_BUILD and a focused regular-runtime smoke check, then regenerate
  exported grammar and validate directly related documentation.
- Continue to the next prerequisite by reviewing the generic implicit-T and
  foreign-specialization binding rules before adding callable-template compiler
  architecture. Do not implement getFunctions-specific resolution or new syntax
  without agreement.

The runtime smoke exposed an initialization ownership bug: the new default-load
path used DelegateType.initValue while the result register still contained an
untyped previous value. Initialization now retains the descriptor without using
typed replacement, and the existing type-default instruction clears its unowned
result slot before calling initValue. Typed assignment semantics remain unchanged.
Focused regression assertions preserve a previously stored object and scalar
across named-signature loading.

ALL_BUILD passes. A headless regular-game-runtime smoke verifies erased and typed
selectors, source fields, qualified signature names, all three metadata getters,
direct and expression formatting, existing constants, typed invocation/empty
callbacks, entity callback payloads, and scheduled scene callbacks.
Bare descriptor defaults remain unbound and property access reports the existing
missing-instance fault with a failing process exit.

An explicitly module-free project compile-check accepts core signature values
and formatting, and rejects signature metadata access with a diagnostic.
Existing generated game bindings are current. The final built SDK reproduces the
regenerated editor grammar byte-for-byte; refreshed strict MkDocs validation
passes. Unit tests were updated and compiled but deliberately not executed.
Other gameplay, full packaging/distribution, and cross-platform validation were
not rerun for this cleanup.

##### Delegate/callback terminology: restored and validated

The user rejected introducing notification as a separate Nomad term. Restore
DelegateCallbackArgument, createDelegateCallbackArgument,
addDelegateCallbackArgument, DelegateCallbackType, DELEGATE_CALLBACK_TYPE_NAME,
Runtime.getDelegateCallbackType, and the internal $DelegateCallback name.
Keep the expanded registration argument distinct from bare delegate signature
descriptors without inventing another language concept or compatibility aliases.

Affected language and embedding documentation, native API descriptions, and
return-value warnings now use delegate/callback terminology. Updated test call
sites retain their existing coverage. Protocol notifications and physics
collision terminology are unrelated and unchanged.

ALL_BUILD passes. A headless regular-runtime smoke verifies signature descriptors,
typed callback invocation, an entity callback payload, and a scheduled scene
callback. Return-valued registrations produce exactly two delegate callback
warnings; dispatch does not repeat them. Refreshed strict MkDocs validation passes.
Unit tests were updated and compiled but not executed for this iteration.
The approved foreign-template design below is unchanged and remains the next
separate reviewable increment.

##### Foreign callable template foundation: implemented and validated

Current foreign headers resolve parameter and return annotations to concrete
types. Native TypeReference carries only a name, and existing constructor
templates support flat parameter substitution rather than nested callable
parameter/return patterns. Reuse these registration and specialization
mechanisms where possible, without adding getFunctions-specific compiler logic.

Agreed next increment:

1. Retain structured type patterns and callable-local type variables for foreign
   free/hub function declarations. Ordinary registered types retain their meaning.
   Return annotations reuse variables introduced in parameter annotations.
2. Infer variables from arguments, including delegate<T>, then resolve concrete
   parameters and nested returns such as Array<T> through the existing type
   families. Cache ordinary concrete callable specializations and preserve the
   existing overload, callback-order, and ownership rules.
3. Use a native specialization factory receiving resolved types and producing
   an ordinary native callback. It can capture the compiler-selected return
   array type without adding VM execution-context state or instructions.
   Do not derive that type solely from the runtime descriptor: a compatible
   descriptor's declaration can differ from its static typed selector.
4. Add system.getFunctions only after the reusable foreign-template foundation
   is validated. Source generic bodies, queryFunctions, callable-target metadata,
   and the test runner remain subsequent increments.

The user selected any otherwise unresolved unqualified type name for implicit
callable-local variables, rather than restricting names to single-uppercase T/U.
Ordinary registered types retain their meaning. This intentionally favors
flexibility even though an ordinary unknown-type typo can become a generic
parameter. Qualified unknown names and normal identifier rules are unchanged.

The user approved specialization factories for native binding, rather than
supplying callable metadata through new VM execution-context state.
The foreign free/hub template foundation now retains structured TypePatterns and
callable-local type parameter indices in dedicated NativeFunctionTemplate
metadata. Type variables are not registered as Runtime value types.
Compiler-owned inference uses registered family identity and existing type
arguments, substitutes nested patterns, and selects an ordinary native callable.
Template and ordinary candidates share the same overload-matching implementation;
factories run only for selected specializations, not speculative overloads.

Runtime owns template declarations, factories, and cached concrete callable IDs.
Factories can be bound after compilation and can replace existing implementations.
Descriptors, callback objects, VM state, and existing call instructions remain
unchanged. Signature spelling is retained in editor help and exported docs.
Unsupported generated binding wrappers fail explicitly rather than dereferencing
unresolved types.

Focused tests cover generic scalar/reference results, repeated-variable conflicts,
registered and qualified type names, nested Array1 results, static selector
identity versus runtime descriptor identity, trailing named/inline callbacks,
overload ambiguity, cache reuse, and invalid or empty factory bindings.
Template declarations are excluded from executable-native traversal, and
hub-qualified calls use the existing native-function identifier path.

ALL_BUILD passes. All seven new regression cases pass; the language shard runs
849 cases and retains only its existing CallableCatalog diagnostic-wording
assertion. Bindings, tooling, compiler exports, and regular module-runtime
integration pass. The LSP process test passed on an isolated retry after a timeout.
Existing generated game bindings remain current, and refreshed strict MkDocs
validation passes. External compiler checks accept hub template calls and export
the expected generic parameter/return spelling. Default engine grammar remains
byte-for-byte current; TextMate intentionally exports module declarations rather
than application sources. Full game shards, distribution, and cross-platform
validation were not run for this foundation.

The collection distinction was reviewed before system.getFunctions:
Array<T> is currently a rank-selecting constructor facade, while value annotations
use Array1<T>, Array2<T>, or Array3<T>. This foundation uses existing families and
does not add an Array annotation alias or change array rank semantics.
The user selected Array1<T> for the discovery result.

##### system.getFunctions: implemented, validation pending

The user approved returning Array1<T>, making system depend on collections, and
limiting this increment to compiled, capture-free Nomad functions. Native
functions, methods, constructors, and reconstructing captured callback instances
require separate review and are not implemented.

- Declare foreign fun getFunctions signature:delegate<T> return Array1<T> in
  system.nomad. Bind it through the reusable native specialization factory.
  Keep the statically selected callback type for the array even when a compatible
  descriptor has a different declaration name.
- Query the current script-function catalog by complete parameter/return
  signature, reusing shared FunctionType signature matching and normal closure
  construction. Do not execute, discover files, compile sources, filter by
  metadata, or create new Runtime/VM instances.
- Include matching file entries and hub functions in registration order.
  Exclude uncompiled or captured functions; do not impose a new visibility or
  name restriction. Return a typed empty array when no functions match.
- Keep earlier result membership stable across later compilation and preserve
  normal callback ownership across VMs belonging to the same Runtime.
- Add the collections dependency in the system manifest and native target,
  adapt the lightweight system-source fixture, and verify dependency packaging.
  No graphical or logging dependency is introduced.
- Focused tests cover matching, exclusions, no implicit execution/registration,
  typed/compatible selectors, empty results, invalid descriptor values,
  later compilation, and cross-VM invocation. Extend the regular-runtime
  integration check with actual discovered callback execution.

ALL_BUILD, a focused regular-runtime discovery smoke, and strict documentation
validation passed. Unit execution is deferred at the user's request.
This step was paused when source-only binding generation could not resolve
native array-family metadata from the collections dependency.
No dependency-DLL loading or Analysis-host workaround was approved or added.

##### Intrinsic arrays: core promotion implemented and smoke-validated

The user approved making arrays part of the fundamental language runtime.
Implement one reviewable increment at a time: core availability first, then
construction/annotation syntax after review.

- Compile the existing one-, two-, and three-dimensional mutable/read-only
  arrays and iterator into Nomad::Language and register their families during
  Runtime construction. Keep existing storage, constructors, indexers, defaults,
  bounds behavior, reference ownership, and one-dimensional iteration unchanged.
  Do not add another array implementation.
- Keep existing collection header/source paths; this is a library ownership
  change, not a physical file reorganization.
- Remove duplicate array registration from the collections module and host
  fixtures. Lists, maps, and key/value pairs remain in collections.
- Remove system's manifest and native-library dependency on collections.
  Source-only binding analysis can now resolve native array families without
  loading dependency DLLs.
- Dependency hub snapshots retain generic foreign signatures as metadata,
  rather than attempting to generate their bindings. Generating a wrapper for
  a selected generic foreign declaration remains explicitly unsupported.
- Validate the build and module-free/system/runtime/export smoke paths only.
  Add focused regression cases for core availability and imported template
  metadata, but leave unit execution to the user's GCC checks.

The user selected star-based rank notation for the subsequent syntax increment:
T[] and T[*] denote the same rank-one type; T[* *] and T[* * *] denote rectangular
rank-two/rank-three types. Proposed construction is new T[size ...].
Neither spelling is implemented by this core-promotion increment.
Length/shape API details, zero-sized explicit dimensions, and eventual source
implementation remain separate decisions. No new VM instruction is introduced.

ALL_BUILD passes. A module-free project compile-check accepts construction,
indexing, iteration, read-only snapshots, nested arrays, and object-valued arrays.
The same operations pass on the regular game runtime and in a standalone package
that contains game/system but no collections module. A system-only project with
arrays and function discovery compiles and packages without collections, game,
log, SDL, or Box2D dependencies.

The existing function-discovery runtime smoke still passes. Source-only game
bindings are current, including imported generic-signature metadata; selected
generic foreign wrapper generation still rejects explicitly. Editor grammar is
regenerated and matches a second generation byte-for-byte. Refreshed strict
MkDocs validation passes. Regression sources compile, but unit tests were
deliberately not run; GCC and broader gameplay checks remain with the user.

The earlier function-discovery binding-generation blocker is resolved without
loading dependency DLLs or creating an alternative runtime. Callable-target
metadata, filtering, and the Nomad-first test module, caller-info annotations,
and test CLI remain later increments.

##### Intrinsic array syntax: implemented and validated

The user approved the next reviewable increment:

- Accept T[] and T[*] as equivalent one-dimensional annotations, and T[* *] /
  T[* * *] as rectangular rank-two/rank-three annotations. Lower these through
  existing Array1/Array2/Array3 families, including generic type patterns and
  nested generic arguments. Keep native type names and existing spellings.
- Parse new T[size ...] through the existing rank-specific constructors.
  Share bracket-expression parsing with indexed access; retain existing VM call
  operations, one-time/right-to-left argument evaluation, positive dimension
  requirements, default initialization, bounds behavior, and ownership.
- Use bracket rank spelling in source metadata and editor help. Keep read-only
  array annotations unchanged; do not add a new mutability syntax.
- Declare system.getFunctions with return T[], retaining its existing
  Array1<T> result type and specialization factory contract.
- Add focused regression sources for annotation equivalence, runtime behavior,
  generic substitution, invalid markers/types/ranks, and editor help.
  Build and smoke validation only; the user will run unit tests separately.

Validation completed:

- ALL_BUILD passed; focused regression tests were compiled but not executed.
- Module-free compilation accepted rank annotations, legacy spellings,
  generic array parameter/return inference, and nested generic returns.
- Regular headless runtime and standalone package smoke checks passed for
  ranks one/two/three, defaults, reference aliases, read-only snapshots,
  nested/reference elements, bounds behavior, and one-time/right-to-left
  dimension evaluation.
- system.getFunctions discovered and invoked callbacks with array parameters
  and array returns; signature metadata reports the new source spelling.
- Nine invalid annotation/type/rank cases produced the expected diagnostics.
  Zero, negative, and overflowing sizes compiled and failed at runtime.
- Array hover and incomplete constructor signature help passed over LSP;
  ordinary and legacy array constructor help remained available.
- Repeated grammar exports matched and highlighted the approved suffixes.
  Existing game/log bindings remained current; refreshed strict MkDocs passed.
- A system-only array/discovery project compiled and packaged without
  collections, game, log, or graphical binaries.

At completion of the syntax increment, length/shape and explicit zero-sized
dimensions remained separate decisions. No new VM opcode or separate test
runtime was introduced.

##### Array count, shape, and zero-sized dimensions: implemented and validated

The user approved the next reviewable increment:

- count equals the product of all dimension sizes. Reuse the existing total
  element-count calculation.
- shape returns a fresh mutable int[] containing the dimensions, including for
  read-only arrays. Editing the returned array does not resize the source.
- Allow zero-sized dimensions and preserve the full shape of empty arrays and
  their read-only copies. Empty 1D iteration performs zero iterations; indexing
  keeps its existing logged/default behavior.
- Validate every dimension before taking an empty-array path so negative or
  unrepresentable sizes still fail. Zero-product shapes do not trigger total
  element-count overflow checks; nonempty allocation limits remain unchanged.
- Register ordinary native accessor properties on the existing array families.
  Resolve already registered array descriptors before instantiating a family
  so mutually dependent array property/result declarations use the same types.
  Do not change TypeManager caching or introduce new VM operations.
- Update focused regression sources, including old zero-size rejection cases.
  Build and smoke validation only; do not execute unit tests.

Validation completed:

- ALL_BUILD passed; focused regression sources compiled but unit tests were not
  executed.
- Module-free compilation and read-only-first array registration passed.
- Regular headless runtime and standalone package checks passed for counts,
  fresh mutable dimension snapshots, empty arrays in all ranks, preserved
  read-only shapes, empty iteration, bounds behavior, defaults, discovery
  results, legacy construction, and one-time dimension evaluation.
- Large zero-product shapes retained their dimensions without allocation
  overflow. Negative dimensions, including after zero axes, and nonzero
  element-count overflow still failed at runtime.
- Assignments to count/shape were rejected on mutable and read-only arrays.
- LSP hover displayed source array spellings; direct and chained completion
  passed with canonical lookup metadata preserved.
- Existing game/log bindings remained current, repeated grammar exports
  matched, and refreshed strict MkDocs passed.

Stop for review after this increment. Broader ranks and eventual Nomad
implementations remain later decisions.

Follow-up correction: use count as the sole array element-count property.
Remove the duplicate length property rather than retaining an alias, update
dependent examples and tests, and leave string length unchanged.
The build and focused runtime/compiler, editor, grammar, and strict
documentation checks passed. All mutable/read-only ranks reject length,
count remains read-only, and string length is unchanged. Regression tests
compiled but were not executed.

##### Closure-target metadata: implemented and validated

The next approved reviewable prerequisite exposes target metadata for ordinary
Nomad filtering of system.getFunctions results:

- Add source-owned system.Closure read-only properties: name, qualifiedName,
  module, fileName, sourcePath, and isScriptEntry. These describe executable
  Closure targets, not delegate signature descriptors.
- Reuse the existing source metadata/member projection and foreign getter
  binding paths. Preserve typed callback compatibility, captures, invocation,
  ownership, and module-free callback behavior. No new VM instructions or
  metadata wrapper objects.
- Retain source provenance and explicit file-entry identity with Runtime-owned
  script callable metadata, including helpers and nested callbacks.
- User selected script-root-relative sourcePath and an empty module string for
  application/unowned code. Use source ownership, never hub names, as module
  identity. Direct host snapshots without a relative path retain their label.
- Empty closure metadata raises an error. No generic erased callback view,
  native filtering API, generic source bodies, or test runner in this increment.
- Update focused regression sources and user documentation. Build and smoke
  validation only; unit tests remain deferred. Stop for review afterward.

Validation completed:

- ALL_BUILD passed, including compiling the focused regressions. Unit tests
  were not executed.
- Module-free typed callbacks still compile. Source-only game/log bindings
  remain current.
- Regular headless runtime and relocated package smoke checks passed for all
  six properties, same-basename source paths, file-entry/helper filtering,
  application versus module ownership, and captured callback invocation.
- Empty closure metadata raises an explicit runtime error. Metadata remains
  read-only, signatures do not expose target properties, callbacks do not
  expose signature properties, and no erased callback conversion was added.
- Callback construction remains attached to each concrete callback type,
  independently of the shared source metadata class.
- LSP retains named delegate declaration hover while exposing the six callback
  target properties without signature-only members.
- Grammar exports match on repeated generation. Refreshed strict MkDocs passed.

Stop for review. The next separate increment remains the Nomad-first test POC,
including caller information, nonfatal expect, source selection, and the
regular-runtime test command.

Terminology refinement: closure names the executable object, while callback is
its role. Use system.Closure and CLOSURE_METADATA_TYPE_NAME for its metadata.
Callback invocation and parameter terminology are unchanged. Move the inline
getters in ScriptCallableBase to its existing implementation file without
changing their behavior. ALL_BUILD passed, including compiling the regressions.
Regular runtime and relocated package smoke checks passed for closure metadata,
captured parameters/locals, discovery, filtering, and invocation. The old
metadata type is unavailable; the renamed class remains private to construction
and does not introduce erased callback conversion. LSP, binding freshness,
deterministic grammar exports, and refreshed strict MkDocs passed. The header
contains no inline get* bodies. Unit tests were not run.

##### Caller-information annotations: implemented and validated

This initial parameter-metadata implementation was replaced by the type-based
simplification below; CallerInformation and its extra parameter fields are removed.

The next approved foundation is ordinary source parameters annotated with
filename or linenumber, before implementing the Nomad-first test module:

- Keep value types as ordinary string/int and retain caller-information
  annotations independently in Parameter metadata. Reuse source argument
  parsing, evaluation, and existing VM operations.
- User selected basename-only filename, automatic compiler-supplied arguments
  that consume no tokens, and concrete declarations only in this increment.
  Line numbers retain existing 1-based behavior.
- Cover concrete free/hub functions, methods, constructors, params headers, and
  foreign declarations/templates. Existing same-named registered types retain
  their meaning. Delegate-signature support remains deferred explicitly.
- Preserve existing native $file/$function/$line behavior and source overload
  rules. New annotations must not change native $file to basename-only.
- Keep source annotation spellings in metadata/tooling while body values use
  the ordinary string/integer operators and members.
- Build and smoke validation only; compile focused regression tests without
  running unit tests. Stop for review after this foundation.

Validation completed:

- ALL_BUILD passed, including compiling focused regressions. Unit tests were
  not run.
- Module-free and foreign/template source compile checks passed using explicit
  script roots and configured project checks.
- Regular headless runtime and relocated package smoke checks passed for exact
  basenames and 1-based lines, primitive string/integer operations, forwarding,
  file-entry params, methods, constructors, hub calls, and same-arity overloads.
- Registered types named filename/linenumber retained their ordinary meaning.
  Delegate annotations, explicit caller-info arguments, incompatible overload
  kinds, and differing-count implicit-parameter overloads produced diagnostics.
- Legacy native logging retained full diagnostic source paths.
- LSP preserved annotation spellings in hover, omitted implicit arguments from
  call signature help, and exposed ordinary string members in function bodies.
- Existing game/log bindings remained current, grammar exports matched, and
  refreshed strict MkDocs passed.

Stop for review. Next, address overloads with differing visible argument counts
and implicit caller information, then implement the source test registry,
nonfatal expect, source selection, and regular-runtime test command.

##### Caller-information type simplification: implemented and validated

The user questioned the duplicate CallerInformation classification and approved
registered core filename/linenumber type names, replacing contextual-only names:

- Remove CallerInformation, its copied parameter fields and parameter-aware
  shape lookup. Retain the existing type-based source-argument pipeline and
  SourceFile/SourceLine classifications rather than adding another mechanism.
- Add virtual const Type* Type::getActualType() const, returning this by default.
  Public filename/linenumber descriptors map to string/int for value expressions.
  Keep the original declared type for injection and source signature spelling.
- Reuse existing source type classes and argument emitters. Filename supplies a
  basename; native $file still supplies its diagnostic source name. Registered
  type names are reserved, so user classes cannot redefine filename/linenumber.
- Preserve automatic injection, 1-based lines, typed storage/ownership, concrete
  declaration scope and existing overload rules. No new VM instructions.
- Validate build and focused runtime/package, compiler, host, editor, binding,
  grammar and documentation behavior. Compile tests but do not execute unit
  suites. Stop for review.

Validation completed:

- ALL_BUILD passed, including compiling the focused regressions. Unit tests
  were not run.
- No CallerInformation enum/fields, special annotation parser, parameter-aware
  shape overloads, or specialized TextMate caller-information pattern remain.
- Module-free and foreign/template source compilation passed through the
  ordinary registered-type parser.
- Regular headless runtime and relocated package smoke checks passed for exact
  basenames and lines, source parameters on entries/members/constructors, value
  operations, reassignment, captured values, ordinary-signature callback
  invocation, source-type array element values, and native full-path logging.
- User declarations cannot redefine the two registered names. Existing
  delegate, automatic-injection and overload boundaries retained diagnostics.
- LSP preserved declared type spellings, omitted automatic call arguments, and
  provided ordinary string hover/completion in bodies.
- Existing module bindings remained current, ordinary type highlighting
  exports matched, and refreshed strict MkDocs passed.

Stop for review. The next overload/expect/test-module steps are unchanged.

##### Source-type name unification: implemented and validated

The user requested dropping the duplicate internal $file/$line type names:

- Keep one registered filename descriptor and one linenumber descriptor.
  Remove the CALLER_* constants, duplicate registrations, configurable type
  names, and name-dependent actual-type/value selection.
- User confirmed basename values everywhere, including native logging. Native
  getFileNameType/getLineNumberType now identify the same types used in Nomad
  declarations. No compatibility aliases remain for the removed names.
- Retain getActualType mapping to ordinary string/int, automatic argument
  supply, 1-based lines, typed ownership, and current declaration boundaries.
- Update invalid-internal-type regression inputs to use the still-internal
  $function descriptor, preserving those checks rather than dropping coverage.
- Keep existing ParameterShape classification for implicit arguments, callback
  parsing, event payloads, overload checks, and tooling. Actual value types do
  not encode how many source tokens an argument consumes.
- Other alternate names remain intentional: delegate/$GenericDelegate,
  bracket array spellings/ArrayN<T>, and scoped private type/catalog identities.
  At this increment, Array<T> was a constructor facade, not another name for
  one array type. Its removal is recorded below.
- Build and focused smoke validation only; unit tests remain unexecuted.

Validation completed:

- ALL_BUILD passed, including compiling affected regression sources. Unit tests
  were not run.
- No $file/$line type names or CALLER_* duplicate source-name constants remain
  in production code. Foreign-declaration regressions check that source and
  native getter descriptors agree and the removed names do not resolve.
- Module-free foreign/template/member and entry-parameter compilation passed.
- Regular headless runtime and relocated package smoke checks passed for
  basenames, exact 1-based lines, primitive operations, mutation/capture, member
  and entry calls, and all visible script-log severities.
- Native log signature help exposes only message:string. Source signature help
  and hover retain declared source names while omitting automatic arguments.
- Existing module bindings remained current, repeated grammar exports matched,
  and refreshed strict MkDocs passed.

Stop for review after this cleanup.

##### Array constructor facade removal: implemented and validated

The user approved removing the redundant Array<T> constructor facade:

- Construct arrays with new T[size ...]. Native construction selects the
  Array1/2/3<T> backing type directly; it does not depend on the facade.
- Remove the Array registration and its forwarding constructors. Retain the
  backing array families, their constructors, and existing type spellings.
- Migrate positive regression sources and current examples to bracket syntax.
  Retain negative coverage for the removed construction spelling, and update
  editor signature checks to use native construction.
- Preserve the general host parameterized-constructor APIs and their independent
  registrations. No parser redesign or VM instruction changes are needed.

Validation completed:

- ALL_BUILD passed, including compiling all affected regression sources.
  Unit tests and CTest were not run.
- Module-free and collections-only project compilation passed. Normal
  game-module application hosts with dummy SDL drivers executed the same
  checks for ranks one through three, type annotations, right-to-left dimension
  evaluation, indexing, iteration, count/shape, zero dimensions, snapshots,
  nested generic element types, and retained ArrayN constructors.
- The removed Array<T> construction spelling failed with the expected missing
  constructor diagnostic for all three ranks.
- LSP returned the exact native/canonical constructor signatures and no
  signature for the removed facade.
- An assertion-enabled standalone package passed after extraction to a
  different directory.
- Existing module bindings remained current, repeated grammar exports matched,
  and refreshed strict MkDocs validation passed. Generated API documentation
  exposed no Array<T> facade constructors.

Stop for review. The next overload/expect/test-module steps are unchanged.

##### Source-visible overload selection: implemented and validated

The user approved this reviewable prerequisite for the Nomad-first test module:

- Select direct Nomad calls using only written arguments, then inject the
  selected callable's source information with the existing argument factories.
- Allow differing visible arities and automatic-parameter layouts. Automatic
  parameters do not distinguish overloads; duplicate visible signatures are
  rejected.
- Share projection, matching, generic inference, argument binding, and editor
  signature help. Preserve physical C++ calls and existing callback/event limits.
- No new VM instructions, caller-information flags, test registry, expect
  implementation, or test command in this increment.
- Build and smoke validation only. Do not execute CTest or unit suites.

Validation completed:

- ALL_BUILD passed, including compiling focused native/source/generic and
  member-construction regressions. CTest and unit suites were not executed.
- Module-free and configured-project compilation passed. The regular runtime
  and relocated assertion-enabled package exercised free/hub/class/struct
  calls, differing visible arities and automatic layouts, zero-visible-argument
  calls, exact basenames/lines, and
  one-time right-to-left expression evaluation.
- A regular Runtime host smoke verified generic specialization metadata and
  cache reuse, mixed source/native implementations, automatic native
  filename/function/line arguments, physical C++ resolution/invocation, and
  interpreter calls.
- Duplicate visible free/generic/member/constructor signatures, explicit
  source overrides, wrong arities/types, and unsupported free callback
  overloads retained diagnostics.
- Named and inline callbacks and member overloads with identical callback
  tails retained their existing behavior.
- LSP omitted automatic parameters and selected the longer visible signature.
  Existing game/log bindings remained current, the exported grammar was
  unchanged, and refreshed strict MkDocs validation passed.

Stop for review before the source test registry and nonfatal expect increment.

##### Nomad-first test module foundation: implemented and validated

The user approved one runnable foundation before discovery and CLI integration:

- Add the ordinary test module, root it/expect functions, and lowercase test hub.
  Keep the registry, TestInstance class, entry filtering, invocation, counters,
  and reporting in Nomad. A native module bootstrap only invokes test.run on
  the existing application VM.
- Use existing scripts.directories in a separate test-project configuration
  to select application registration files. Filter compiled TestScript results
  by isScriptEntry and empty application-module ownership, then execute all
  registration entries before invoking any registered TestCallback cases.
- Failed expectations continue and retain the original basename and line.
  User selected suite-level failures for expectations outside a running case,
  and a failing process result for an empty suite.
- Preserve ordinary assert settings and fatal runtime-error behavior. Do not
  add exception recovery, VM instructions, source-discovery APIs, or another
  Runtime. Do not remove existing C++ behavioral coverage yet.
- Add a small source arithmetic/control-flow pilot and focused module-host
  regression sources. Build and smoke tests only; do not execute CTest.

Naming refinement approved by the user: the hub is lowercase test, named cases
are registered by it, and expect keeps its name and nonfatal behavior. The
bootstrap invokes test.run. No aliases remain for the uppercase hub or the old
registration function.

Validation completed:

- ALL_BUILD passed, including compiling the module-host and operator regression
  sources. The previously reported Boost message-expression build errors are
  corrected. CTest and C++ unit suites were not executed.
- The regular runtime and project-manager launches passed eight smoke cases
  with 24 expectations, including captured registration values, registration
  completion before execution, and the source arithmetic/control-flow pilot.
- Failed case expectations continue into the rest of the case and later cases.
  Reports preserve exact caller basenames and lines. Default descriptions,
  suite-level failures, and empty-suite failure statuses passed.
- Expectations still run with assertions disabled. Enabled assertions and
  unexpected native runtime errors remain fatal; the runner does not continue
  on a faulted VM.
- A relocated assertion-enabled package passed the same eight-case smoke. It
  contains only collections/system/test modules and no graphical dependencies.
- Old API spellings were rejected, the grammar export remained unchanged, and
  refreshed strict documentation validation passed.
- Pilot execution exposed an existing unary code-generation bug affecting
  argument and intermediate destinations. The user approved its correction:
  apply the existing unary opcode to the result register before moving the
  completed value to its destination. Focused source regressions passed for
  boolean negation and integer/float negation in calls and binary expressions.
  No new VM instructions or language rules were introduced.

Stop for review. Configurable application/module test-source selection,
nomad test and wrapper forwarding, and later CTest integration remain next.

##### Configured test-source loading: implemented and validated

The user approved this review boundary before CLI and runner-mode integration:

- Reword it descriptions as present-tense observable behaviors, preserving
  their assertions and execution.
- Applications and modules configure tests.directories relative to their own
  root. Default to tests; allow an absent implicit default and an explicit
  empty list, but report absent or non-directory explicit roots when selected.
- Reuse ordinary source loading for only the selected target's tests. Keep
  actual ownership, diagnostic paths, and root-relative source paths; use
  reserved, root-indexed entry identities to avoid production/test collisions.
- Exclude configured tests from ordinary source loading and application
  packaging, including nested test directories and editor snapshots.
- Preserve the current standalone test-project runner. Do not add a CLI test
  command, runner mode, compiler special case, VM instruction, or CTest entry.
- Build and smoke validation only; stop for review after this increment.

Validation completed:

- ALL_BUILD passed, including compiling the affected source-loader, module
  manifest, packaging, and BDD-output regression sources. CTest and C++ unit
  suites were not executed.
- The source pilot passed all six reworded cases with the same 21 expectations
  on the regular runtime.
- A host smoke loaded, compiled, and invoked same-named production and selected
  test entries without collisions. Custom application/module roots retained
  actual ownership and root-relative provenance; dependency tests stayed out.
- Normal source loading excluded nested tests and editor snapshots. Opt-in
  roots retained authoritative snapshot text and diagnostic labels.
- Missing defaults, explicitly missing/non-directory roots, disabled discovery,
  and invalid path/type/overlap settings produced the expected outcomes.
- Isolated SDK checking and running ignored deliberately invalid application
  and module test sources. Dry-run and real packaging omitted those test trees
  and their copied fixtures. The extracted package passed normal checking and
  execution with test discovery disabled in its release configuration.
- Existing game/log bindings remained current, grammar export was unchanged,
  refreshed strict documentation validation and whitespace checks passed.

Next: wire the selected sources into nomad test and normal runtime runner
selection without invoking application entry bodies or the game loop.

##### Runtime test mode and CLI: implemented and validated

The user requested a module loading mode for testing, rather than host-specific
runner/game orchestration:

- Add ModuleMode::Test alongside application, analysis, and packaging. The
  host supplies the ordinary Runtime/VM and standard callbacks. Each module
  owns loading and initialization appropriate for testing.
- The game module handles headless testing itself, binds the caller VM, and
  does not register its application entry/loop or preparation coordinator.
  Logging and OS APIs retain execution behavior in test mode.
- Add nomad test and runtime --test for application and built/staged module
  targets, reusing configured roots and the source-owned registry. Compile
  ordinary declarations but invoke only the selected target's test entries.
- Resolve dependencies normally with the explicit target module replacing
  an SDK copy of the same name. Require its own native library; do not
  silently mix source-only targets with an SDK native implementation.
- Existing project wrappers forward the command and its exit status. Preserve
  standalone test-only application execution and fatal VM behavior.
- Build and smoke tests only; no CTest execution or new CTest integration yet.

Validation completed:

- ALL_BUILD passed, including compiling focused module-mode, target-resolution,
  and process regression sources. CTest and C++ unit suites were not executed.
- The repository pilot runs through nomad test tests and passes six cases with
  21 expectations using the regular runtime.
- Application directory/manifest/nearest-parent selection passed. Ordinary
  entry bodies were not invoked; the game module supplied headless APIs and
  the caller VM without an entry or event loop. OS and logging execution APIs
  remained usable in Test mode.
- Empty, disabled, custom, explicitly missing, and invalid test sources retained
  the expected diagnostics/statuses. Nonfatal expectations continued, while
  enabled assertions and unexpected native faults stopped execution.
- Application arguments, including option-like strings after the separator,
  reached os.argv unchanged. Assertion overrides retained their normal rules.
- Built system/test/game targets passed through both launchers, including
  custom module roots, the framework as its own target, and target precedence
  over an SDK copy. No ordinary module or dependency test entries were invoked.
- Existing Windows PowerShell/CMD wrappers forwarded success, failure, and
  arguments with downloads disabled. Their generic forwarding needed no
  special test implementation. The Bash wrapper's existing forwarding is
  unchanged; it was not executed on this Windows host.
- Ordinary game checking/running and standalone test-only application running
  retained their behavior. Source-only module and packaged-project test
  targets were rejected explicitly.
- Existing game/log bindings remained current, the exported grammar was
  unchanged, and refreshed strict documentation and whitespace checks passed.

Stop for review. Next: stage module test trees and add CTest entries invoking
the same CLI, then migrate measured behavioral coverage without duplicating it.

##### Manual Nomad test project and CI: implemented and locally validated

The user rejected adding module-test staging complexity to the build. This
supersedes the preceding staging/CTest integration proposal:

- Reuse tests/nomad.toml as the ordinary, manually runnable Nomad test project,
  selecting tests/nomad through the existing tests.directories setting.
- Run nomad test tests after the existing CI build on both Windows and Ubuntu.
  Keep this stage separate from the existing CTest suite.
- Do not add staging helpers, module build targets, CTest entries, another test
  project, or a separate runtime. Existing C++ coverage stays intact.
- Validate workflow structure and the equivalent local CLI invocation without
  running CTest. Actual GitHub execution requires pushing the workflow.

Validation completed:

- The existing built Windows SDK passed all six cases and 21 expectations
  through both nomad test tests from the repository root and nomad test from
  the test-project directory.
- Workflow YAML/matrix structure and Bash syntax passed local validation.
  The new step runs after Build and before the existing CTest step, using the
  appropriate native executable name on each platform.
- Refreshed strict documentation validation and whitespace checks passed.
- No C++ rebuild was needed for these workflow/documentation edits. No CTest
  or C++ unit suites were run. The GitHub workflow and Ubuntu path have not
  been executed in this session; actionlint was unavailable and not installed.

Stop for review. Next: migrate a measured group of valid behavioral cases into
the Nomad project, then compare coverage and runtime before retiring C++ cases.

##### Repository-root test project: implemented and validated

The user approved making the ordinary repository-root command nomad test:

- Moved the existing test-project manifest from tests/nomad.toml to nomad.toml
  at the repository root. Ordinary script discovery remains disabled and
  tests/nomad is selected explicitly; no CLI fallback rules or duplicate projects.
- Updated CI and current documentation to use the no-argument command.
- Preserved the editor's game API grammar by selecting the existing game
  fixture explicitly during regeneration.
- Kept projectless compiler, packaging, and editor process fixtures genuinely
  outside the newly configured repository project, preserving their assertions.

The workspace ALL_BUILD succeeded. Plain nomad test from the repository root and
a descendant directory, and direct nomad-runtime --test, each passed six cases
and 21 expectations. Existing compiler-export, LSP, and package-integration
process smoke checks passed when invoked directly. Workflow YAML and Bash syntax,
byte-identical game API grammar regeneration, and strict documentation validation
also passed. CTest and C++ unit suites were skipped as requested; actual GitHub
Actions and Linux execution were not performed.

Stop for review. The next step remains a measured behavioral-test migration.

##### Self-contained Nomad test project: implemented and validated

The user chose tests/nomad as the project directory, with its case files in a
standard tests child directory. This supersedes the repository-root manifest
placement above:

- Move nomad.toml into tests/nomad and the cases into tests/nomad/tests. Use the
  existing default test directory; keep ordinary script discovery disabled.
- Run nomad test from inside that directory, or nomad test tests/nomad from
  the repository root. Update CI and current documentation accordingly.
- Keep one test project and the existing regular runtime. Do not add CLI
  discovery rules, build targets, staging helpers, or CTest entries.
- Build and smoke checks only; continue to skip CTest and C++ unit execution.

Validation completed: ALL_BUILD passed. Both CLI directory-selection forms,
explicit manifest selection, and the direct runtime each passed six cases and
21 expectations. The moved case files retain their original contents. Workflow
YAML/Bash syntax, byte-identical game API grammar export, and refreshed strict
documentation validation passed. CTest and C++ unit execution were skipped;
GitHub Actions and Linux execution were not performed.

Stop for review. The next step remains a measured behavioral-test migration.

##### First behavioral migration: conditional branches and early returns

Status: implemented and locally validated.

Moved the following successful script-only cases from LanguageControlFlowTest.cpp
to the existing Nomad control-flow registration file, preserving every input and
expected result:

| Former C++ case | Result checks |
| --- | ---: |
| if_executes_body_only_when_true | 2 |
| if_else | 2 |
| else_if_chain_selects_first_matching_branch | 6 |
| else_if_without_else | 3 |
| nested_if | 4 |
| empty_if_blocks_are_allowed | 1 |
| early_return_exits_function | 2 |
| Total | 20 |

These replaced the simpler one-check branch-selection pilot. All 20 checks
passed through the existing it/expect API and regular runtime before the seven
C++ duplicates were removed. Keyword/iterable metadata, native registrations,
ownership, void-return metadata, diagnostic, and fault tests remain in C++.
No framework APIs, compiler behavior, or build/CI wiring changed.

The original six-case, 21-expectation project passed. After one warm-up, five
Windows Debug CLI smoke runs had a median duration of 0.504450 seconds. This is
a local smoke-timing observation, not a C++ comparison or a performance claim.
The expanded 12-case, 40-expectation project had a median duration of 0.561684
seconds under the same five-run procedure.

Validation completed:

- ALL_BUILD passed, including compiling the remaining C++ control-flow tests.
- All 12 cases and 40 expectations passed through repository-root and in-project
  CLI commands, direct runtime execution, and disabled assertions.
- In a temporary project copy, changing one expected result in each migrated
  case produced exactly seven failed cases and seven failed expectations,
  retained source filenames/lines, continued through all 40 checks, and returned
  status 1 even with assertions disabled. The temporary copy was removed.
- CTest and C++ unit execution were skipped. No comparative C++ timings or
  actual GitHub Actions/Linux execution were performed.

Stop for review after this group. Next: successful loop/range behaviors, while
retaining native-iterator, ownership, and negative compiler checks in C++.

##### Second behavioral migration: successful loops and ranges

Status: implemented and locally validated.

Moved the following successful script-only cases from LanguageControlFlowTest.cpp
to the existing Nomad control-flow registration file, preserving their source
inputs and expected results:

| Former C++ case | Result checks |
| --- | ---: |
| range_is_exclusive_and_directional | 1 |
| range_stops_without_integer_overflow | 3 |
| loop_bindings_are_mutable_persistent_and_independent_of_iterator_position | 1 |
| nested_loops_reusing_a_binding_have_independent_iterators | 1 |
| parameters_can_be_used_as_loop_bindings_without_changing_callers | 1 |
| range_values_and_active_iterators_are_independent_of_later_assignments | 1 |
| equal_range_bounds_are_empty_for_both_step_directions | 1 |
| conditional_loops_and_inline_control | 1 |
| loop_control_is_local_to_the_nearest_loop | 1 |
| Total | 11 |

All 11 checks passed through the existing it/expect API and regular runtime
before the nine C++ duplicates were removed. The existing for-break and
terminating-while pilots remain; these provide distinct checks. Native iterator
registration, bound-evaluation instrumentation, opcode lowering, string
ownership, zero-step faults, and invalid-source diagnostics remain in C++.
No framework APIs, compiler behavior, or build/CI wiring changed.

The original 12-case, 40-expectation project passed. After one warm-up, five
Windows Debug CLI smoke runs had a median duration of 0.410671 seconds. This is
a local smoke-timing observation, not a C++ comparison or a performance claim.
The expanded 21-case, 51-expectation project had a median duration of 0.680144
seconds under the same five-run procedure.

Validation completed:

- ALL_BUILD passed, including compiling the remaining C++ control-flow tests.
- All 21 cases and 51 expectations passed through repository-root and in-project
  CLI commands, direct runtime execution, and disabled assertions.
- In a temporary project copy, changing all 11 migrated expected results
  produced exactly nine failed cases and 11 failed expectations, retained source
  filenames/lines, continued through all 51 checks, and returned status 1 even
  with assertions disabled. The temporary copy was removed.
- CTest and C++ unit execution were skipped. No comparative C++ timings or
  actual GitHub Actions/Linux execution were performed.

Stop for review after this group. Next: successful logical/unary operator
behaviors, while retaining opcode metadata, diagnostic, native, and ownership
checks in C++.

##### Remaining script-expressible behavior migration

Status: implemented and locally validated.

The user approved migrating all remaining behavior tests expressible through
existing Nomad APIs in this task, without stopping after each group. Retain
C++-specific coverage and stop before adding framework capabilities or changing
architecture. This autonomy applies only to the current migration.

The inventory selected 97 C++ test definitions across 16 source files. One
initial candidate remains in C++ because it checks repeated host initialization,
which ordinary script calls would not exercise:

| C++ source | Selected definitions |
| --- | ---: |
| ArrayObjectTest.cpp | 2 |
| CallableCatalogTest.cpp | 2 |
| LanguageCallbackEventTest.cpp | 3 |
| LanguageClassTest.cpp | 4 |
| LanguageControlFlowTest.cpp | 5 |
| LanguageFormatStringFunctionTest.cpp | 7 |
| LanguageFunctionTest.cpp | 16 |
| LanguageHubTest.cpp | 9 |
| LanguageLexicalTest.cpp | 6 |
| LanguageOperatorTest.cpp | 13 |
| LanguageScriptDiscoveryTest.cpp | 3 |
| LanguageTypeTest.cpp | 11 |
| NativeMemberExecutionTest.cpp | 1 |
| NativeStringMemberTest.cpp | 3 |
| ScriptMethodTest.cpp | 10 |
| SystemTest.cpp | 2 |
| Total | 97 |

Preserve input matrices, parameter-based runtime evaluation, constant-folded
expressions, float tolerances, and successful inline assertions. Typed Nomad
operations retain the primitive/enum type observations without host reflection.
Use unique script-level fixture declarations and existing ordinary script
roots for cross-file callable entries, private overloads, and caller-location
inputs. Continue to execute only the test registration entries.

Retain C++ registration/catalog/opcode/storage contracts, interpreter/embedding
APIs, native callbacks and ABI checks, compile diagnostics, fatal-fault tests,
resource ownership/lifetime assertions, host execution modes, exact raw-input
decoding oracles, and independent floating-point sign/NaN/bit-level oracles.
Do not replace those checks with superficially similar script execution.
The predefined pi check uses native arcCosine(-1) as its exact float oracle;
a long Nomad decimal literal did not round identically to the native constant.
No literal-parser behavior was changed.

All selected original case bodies were fingerprinted before edits. Every
ported behavior passed through the regular runtime before the corresponding
C++ duplicate was retired. Only the now-unused matrix helpers were removed
alongside those cases; all retained case bodies preserve their original contents.
No runtime/compiler/SDK behavior, compiler hooks, module staging, build targets,
CTest entries, or framework APIs changed. CTest/C++ unit execution remains paused.

Supporting sources use the ordinary scripts directory, not another runtime or
test loader. Actual source fixtures preserve terminal then-callback scope,
cross-file/private overloads, source-entry discovery, and the original caller
basename and line. Empty, whitespace-only, comment, and CRLF fixtures match the
original C++ source bytes; scoped Git attributes preserve those bytes on
checkout. Unicode string fixtures retain the original UTF-8 input/output bytes.
Strongly typed delegates preserve void-return observations, and ordinary typed
operations preserve primitive and enum result-type observations.

The starting project passed 21 cases and 51 expectations. After one warm-up,
five Windows Debug CLI runs had a median duration of 0.390690 seconds. This is
a local smoke-timing observation, not a C++ comparison or a performance claim.
The expanded 124-case, 523-expectation project had a median duration of 6.058129
seconds under the same five-run procedure.

Validation completed:

- ALL_BUILD passed, including compiling all 16 affected C++ test sources.
  Existing nodiscard warnings in retained tests remain unchanged.
- All 124 cases and 523 expectations passed through repository-root and
  in-project CLI commands, direct runtime execution, and disabled assertions.
- In an automatically cleaned temporary project copy, inverting every migrated
  check produced exactly 472 failed expectations across 103 cases, while the
  21 baseline cases passed. All 466 changed source locations were reported
  correctly, all 523 checks completed, and the process returned status 1 with
  assertions disabled.
- Exactly 97 selected C++ definitions were retired. Fingerprint comparisons
  verified every unselected case body, accounting for Git LF versus Windows
  CRLF when comparing to the original commit.
- CTest and C++ unit execution were skipped. No comparative C++ timings or
  actual GitHub Actions/Linux execution were performed.

The remaining C++ tests exercise host/native APIs, diagnostics, interpreter
contracts, ownership/failure paths, raw-value oracles, and other functionality
that these script cases must not replace by proxy. Further migration requiring
new language-visible testing functionality needs a separate discussion.

##### Five verified follow-up cases

Status: implemented and locally validated.

The follow-up audit found that these five cases can use existing Nomad APIs
without losing their behavioral observations:

| Former C++ case | Nomad result checks |
| --- | ---: |
| integer_literals | 11 |
| float_literals | 5 |
| boolean_literals | 2 |
| loop_callbacks_capture_each_iteration_value | 4 |
| callbacks_capture_mutated_parameters_and_allow_parameter_reassignment | 8 |
| Total | 30 |

The cases reuse the existing typed value functions to retain literal type checks,
compare integers through decimal formatting and floats through independent
native string conversion, and retain callbacks in ordinary delegate arrays.
All original literal inputs, loop bounds, parameter mutations, and repeated
invocations are preserved. The source cases passed before the five C++ duplicates
were removed, along with the now-unused integer-table type and limits include.
The separate callback-element List registration limitation, compiler/runtime
behavior, framework APIs, and build/CI wiring are unchanged.

Validation completed:

- ALL_BUILD passed, including compiling both affected C++ test sources.
- All 129 cases and 553 expectations passed through repository-root and
  in-project CLI commands, direct runtime execution, and disabled assertions.
- In an automatically cleaned temporary project copy, inverting all 30 migrated
  checks produced exactly five failed cases and 30 failed expectations at all
  23 source locations. The original 124 cases still passed.
- Deliberately changing the primitive type of one input in each literal case
  produced the expected int/float/bool argument-type diagnostics before
  execution, confirming the original type observations remain enforced.
- CTest and C++ unit execution were skipped. Actual GitHub Actions/Linux
  execution was not performed.

##### Shared formatting behavior and native lifetime checks

Status: implemented and locally validated.

Extracted the 11 dynamic-format and 11 compiled-format input programs into ordinary
source fixtures under tests/nomad/scripts/formatting. The existing Nomad
formatting cases own all 22 expected-output observations. The two C++ cases load
and execute those exact same files, retaining compilation, fault, and string
lifetime checks without keeping duplicate source programs or output oracles.
Fixture helper functions are file-private so all sources can coexist in the
ordinary Nomad project.

The only build adjustment is an explicit test-project source-path definition,
matching existing test-fixture conventions. No staging, targets, CI wiring,
compiler/runtime behavior, or test-framework APIs changed. The previous
five-case migration is preserved.

Validation completed:

- Every extracted program and expected output matched its original C++ table
  row, ignoring formatting and the file-private visibility needed for shared
  source loading.
- The workspace nomad_test target built successfully, compiling the retained
  lifetime checks and the source-path definition. Existing nodiscard warnings
  in other tests remain unchanged.
- All 131 cases and 575 expectations passed through root and in-project CLI
  commands, direct runtime execution, and disabled assertions.
- In an automatically cleaned temporary project copy, inverting all 22 new
  output checks produced exactly two failed cases and 22 failed expectations,
  at the correct source lines. The original 129 cases still passed.
- CTest and C++ unit execution were skipped. The retained native lifetime
  checks were compiled, not executed; no new native leak-check API is included.

Stop for review and discussion of a small opt-in native leak-checking facility.
Its implementation requires separate approval.

##### Runtime-owned process-wide object count

Status: implemented and locally validated.

The user approved moving the existing process-wide count into Runtime static
state, maintained by NomadObject construction/destruction, and exposing it as
the ordinary read-only system.objectCount:int property. Count live objects,
including strings, collections, and closures, not references or allocation
events. Do not introduce per-runtime ownership, a new runtime, special syntax,
or an additional leak-checking API.

- Replace NomadObject::getLiveObjectCount with Runtime::getObjectCount and
  update existing C++ consumers, including the debug console.
- Keep the atomic private and use Runtime::increaseObjectCount and
  Runtime::decreaseObjectCount from NomadObject; no friendship is needed.
- Keep the system declaration in its module source and bind the getter through
  the existing foreign hub property path.
- Move the 22 shared formatting lifetime checks into the regular Nomad project
  using ordinary snapshots, after verifying the same programs and outputs.
- Add focused coverage for object creation, aliases, replacement, function-scope
  release, and read-only access. Keep unrelated native/ownership tests in C++.
- Regenerate the exported grammar and directly related documentation. Build and
  smoke checks only; CTest and C++ unit execution remain paused.

The retention probe exposed a generic format-placeholder gap: a bare hub
property was classified as a direct variable but rejected by the direct
formatter. Hub properties now use the existing expression-placeholder path,
sharing ordinary getter invocation, visibility, type resolution, and cleanup.
No new VM instructions or property-specific formatting implementation were added.

Validation completed:

- ALL_BUILD passed after the counter move, C++ consumer updates, removal of the
  redundant formatting lifetime cases, and the explicit counter-method
  follow-up. Existing nodiscard warnings elsewhere remain unchanged.
- All 135 cases and 615 expectations passed through root and in-project CLI
  commands, direct runtime execution, and disabled assertions.
- The new cases verify exact object-count changes for creation, aliases,
  replacement, strings, arrays, closures, and function-scope cleanup, plus
  compiled/dynamic property formatting and ordered script property getters.
- In an automatically cleaned temporary project copy, each of the 22 shared
  formatting programs deliberately retained a new string. All 22 migrated
  balance checks detected that retention at the correct source lines; the other
  133 cases passed and all 615 checks completed with assertions disabled.
- Direct and function-body assignment to system.objectCount produced read-only
  diagnostics. The old counter API and friendship are absent; direct access
  to the atomic is confined to Runtime.
- The regenerated editor grammar includes objectCount and is reproducible.
  An ordinary system-only project exported the new read-only int property.
  An additional docs invocation against the packaging smoke fixture rejected
  its init/keyPressed/mouseClicked references; that fixture was not changed.
- Documentation staging regeneration and strict MkDocs validation passed using
  the current Windows SDK.
- CTest and C++ unit execution were skipped. Actual GitHub Actions/Linux and
  Release execution were not performed.

Stop for review. Further migration can use ordinary system.objectCount snapshots
while native ABI, fault, layout, and precise ownership checks remain in C++.

##### Mandatory native implementation contracts

Status: implemented and locally validated.

The user approved generated native implementation contracts that make a module
build fail when a source foreign declaration has no implementation. Reuse the
existing binding generator and generated module entry; no optional handwritten
bind-all call, new Nomad syntax, or new VM instruction.

- Generate typed C++ implementation entry points for functions, methods,
  property accessors, and constructors. Wrong definitions fail C++ compilation;
  missing definitions fail native linking.
- Generate required specialization-factory entry points for foreign function
  templates. Wire implementations during the existing Parse phase, before
  concrete calls need specialization.
- Validate runtime-loaded declarations through the shared binding adapters.
  Keep ordinary Runtime rebinding; do not freeze declarations.
- Reject unsupported foreign declarations during generation rather than
  silently omitting their implementation contracts.
- Check script inventories and normalized source/generated-file fingerprints
  from the generated CMake include, without a cyclic build-time generator
  dependency. Apply strict undefined-symbol linking to generated native modules.
- Migrate the system module, including objectCount, function discovery, metadata
  getters, and math functions. Keep the existing game module consumer consistent.
- Add focused missing-definition, wrong-signature, stale-generation, and
  factory/accessor/constructor coverage, then run the ordinary Nomad tests.

The system and game modules now define the generated implementation entry
points. Their normal module hooks no longer perform optional handwritten
binding or duplicate source-signature lookup. Explicit embedding entry points
remain for existing standalone hosts. Required factories bind during Parse,
and shared runtime adapters still reject incompatible runtime-loaded scripts.

The earlier Boost::uuid and ordered-ID collection blockers are resolved.
Internal callable coverage now traverses the complete zero-based catalog.
CMake fingerprints use normalized UTF-8 paths, work with relative module
arguments, and tolerate LF/CRLF differences. All five retained production and
fixture inventories were regenerated and pass the generator's freshness check.

An isolated native-module probe exposed an ownership error in its generic
reference return. Local exception-stack evidence showed an attempted release
through unrelated bits in the borrowed VM result register. The fixture and
shared generated reference-return marshalling now copy into initialized local
storage and transfer the owned result with setResult. A permanent class-return
case with a trailing integer argument covers this register-ownership boundary.

Validation completed:

- The generator, native modules, compiler/runtime, and retained C++ tests built
  successfully through the nomad-language and nomad_test targets.
- The ordinary Nomad CLI passed all 135 cases and 615 expectations. Direct
  runtime execution with assertions disabled passed the same complete suite.
- An isolated native DLL, without handwritten binding calls, passed one
  ordinary Nomad case and eight expectations covering constructor, accessors,
  overloaded functions, shared class-reference results, and generic int/string
  specializations.
- Deliberately omitted hub/class getters, setter, constructor, overload,
  ordinary method, and specialization factory failed native linking. An
  incompatible return definition failed C++ compilation. Adding an uncalled
  foreign declaration also failed linking after regeneration.
- Changed source, added/removed source files, and a changed generated header
  failed CMake freshness checks. CRLF-only source changes built successfully.
  Restoring every native definition recovered a successful build.
- A changed staged runtime property type was rejected by the shared contract
  before tests executed. All five unsupported owned foreign declaration shapes
  were rejected by generation without partial output.
- Two temporary headless game cases passed all 18 expectations, including
  native constructors, properties, geometry arguments, motion, nonempty
  collision callbacks on the active VM, invalidation, and exact object balance.
- SDK-backed documentation generation and strict MkDocs validation passed.
- CTest and C++ unit suites were not executed. Actual Linux/macOS, Release,
  GitHub Actions, and graphical gameplay execution were not performed.

Stop for review. The requested compile/link-time missing-implementation
guarantee is enforced by the generated native module build, not a declaration
freeze or a new Nomad language restriction.

## Language: properties and private declarations

Status: public full class/struct properties and instance-member privacy are
implemented, documented, and validated. Core file-private declarations and
public type-exposure checks are also implemented and validated. Hub properties,
property shortcuts, and receiverless owned-callable foundations are implemented
and validated. Auto-static class/struct methods are implemented and validated;
awaiting review.
Entity geometry bridging is paused until these language features are reviewed.

The independent variable/property catalogs and dependent test API/ID migrations
are validated. Language, tooling, remaining unit tests, compiler exports, and the
LSP process checks pass, as do the SDK build and strict documentation check.
The language guide now covers full getter/setter blocks, type inference,
explicit receivers, and struct-valued snapshots. Embedding documentation
describes the separate variable/property metadata and host APIs. The generated
grammar highlights `prop` declarations and contextual `set` without making
`set` a global keyword.

The language and compiler-export CTests, editor checks, SDK build, byte-identical
grammar regeneration, and strict MkDocs validation passed. Both property-guide
examples were compile-checked without execution; existing language tests cover
getter/setter runtime behavior. No manual editor or gameplay validation was
performed.

Instance-member privacy now supports private class/struct variables, methods,
properties, and setters. Constructors, methods/accessors, receiver-bound object
scripts, and their nested callbacks/format expressions retain lexical access to
the declaring type. Ordinary interpreter expressions reject private access;
active member frames retain it. Trusted host member APIs remain unrestricted.
Completion, hover, and signature help respect that lexical scope; public exports
omit private members and treat private setters as externally read-only.

Language, tooling, remaining-unit, compiler-export, and LSP-process CTests passed.
The runtime/compiler/LSP/manager build, 10 editor checks, byte-identical grammar
regeneration, and strict MkDocs validation also passed. The private-member guide
example was compile-checked; runtime behavior is covered by regression tests.
No manual editor or gameplay validation was performed.

Core file privacy covers class/struct declarations, functions, constants, and
stored hub variables. Source-scoped aliases retain existing catalog IDs,
callables, and storage behavior. Private names may repeat and shadow public
homonyms only within their declaring source. The compiler, callbacks, formatting,
interpreter frames, and editor queries use that source scope. Public exports hide
private declarations.

Effective public signatures, inferred returns, stored members, properties,
events, and hub variables cannot expose private types, including nested type
arguments. Members of private owner types and private backing members may use
private types. Public hub initializer exposure is checked before storing its
inferred type.

The language/tooling/remaining CTests, compiler exports, and LSP process checks
passed, as did the runtime/compiler/LSP/manager build, 10 editor checks,
byte-identical grammar regeneration, and strict MkDocs validation. The exact
guide example was compile-checked; focused runtime tests execute the same
private hub reference and qualified-call behavior. No manual gameplay or editor
validation was performed. No VM instructions or ownership changes were added.

Agreed contracts:

- Variables own storage and have no getter/setter code. Properties consist only
  of accessors and own no storage. Separate their runtime metadata, member kinds,
  and host registration/query APIs in the first increment.
  Use independent `Variable`/`Property` metadata and `MemberVariableId`/`PropertyId`
  catalogs; do not retain a shared `ValueMember` base or ID. Shared resolution
  returns a tagged `MemberReference`.
- Require explicit `this` for instance members and qualified names for hub
  members. Do not introduce implicit field lookup.
- Support properties and private declarations for classes, structs, and hubs.
- Class/struct private members are accessible to that type's methods/accessors,
  including object scripts. Hub and top-level private declarations are file-local.
  Closures retain their declaration's access rights.
- File-private names may repeat. Private classes use `fileName$className`, with
  a path-qualified source identity to distinguish files.
- Externally accessible parameters, returns, fields, and properties cannot
  expose private types. Private backing fields may use private types.
- Getters are mandatory and return one consistent non-void type on every path.
  The setter's implicit `value` parameter has that type; setters return nothing.
- Properties are not overloadable and conflict with fields and ordinary methods.
  A private setter cannot be more accessible than its property; a private
  property's setter is private automatically.
- Keep `set` contextual. Full syntax is `prop name ... [set ...] end`; shortcuts
  attach a setter only to the immediately preceding property declaration,
  allowing intervening comments/blank lines.
- Accessors borrow the receiver, without cloning it. A struct returned by a
  getter is still a copied value; persist changes by assigning the whole property.
  Do not add automatic nested-property writeback.
- Accessor callables use `Owner$property$get` and `Owner$property$set`. Reuse
  ordinary callable execution rather than adding specialized VM instructions.
- Privacy is language access control, not a security boundary against C++ hosts.
  Cover expression, format, callback, interpreter, and tooling resolution.

Implementation increments:

1. Completed: separate stored variables from properties in runtime metadata and host APIs.
   Full getter/read-write blocks for classes and structs, type inference,
   ordinary accessor calls, and focused regression coverage. Stop for review.
2. Privacy, split into two approved review boundaries:
   - Completed: private class/struct variables, methods, properties, and setters.
     Cover lexical access in closures/object scripts, interpreter expressions,
     completion/hover/signatures, and public exports. Select the best method
     overload normally, then reject inaccessible private selections rather than
     falling back to a different public overload. Defer `private init`.
     Stop for review.
   - Completed: file-local declarations and hub members, path-qualified private
     identities, public type-exposure checks, and their scoped tooling behavior.
     The approved forms are class/struct declarations, free functions, constants,
     and stored hub variables. A private function in an object script remains
     type-private. Private names shadow public homonyms within their source.
     Check effective external visibility: public members of private owner types
     may use private types. Use source-scoped aliases with existing registrations.
     Private enum, hub, and event declarations remain deferred.
     Stop for review.
3. Completed: hub properties and shortcut getter/setter declarations, using
   receiverless owned-callable foundations and ordinary function execution.
   Keep declaring ownership separate from receiver requirements. Shortcut
   getters/setters use matched forms only; setters accept one ordinary statement.
   Inline `fun` callbacks retain their own `end`; use full blocks for `then`.
   Stop for review.
4. Completed: auto-static class/struct methods. Infer receiverlessness when the method and
   its captured callbacks do not use `this`. Preserve declaring-type privacy.
   Allow both `Type.method` and existing `instance.method` calls. Constructors
   and object-script file bodies remain receiver-bound, as do property accessors
   in this increment. Dynamic `$(...)` formatting retains a receiver because its
   runtime string may access `this`; ordinary format literals use resolved
   placeholder/capture analysis. Instance expressions are evaluated once before
   arguments and retained through the call. Native callbacks do not force
   receiver inference without explicit `this` use in Nomad source.
   Select overloads normally before checking whether a type-qualified call
   requires an instance; do not silently fall back to another overload.
   Reuse the receiverless
   foundations from the hub-property increment. Stop for review.
   - Completed refinement: determine receiver dependencies through a dedicated
     post-parse AST scan, including nested callable bodies and format
     placeholders, before type inference. Remove parser/resolver receiver
     tracking and the extra inference run. Invoke static methods through
     `Interpreter::runFunction` and remove the separate static-call entry point.
     Keep the existing receiver, capture, privacy, and ownership contracts.
     Stop for review.
5. Completed: convert all four Rectangle edge reads to read-only shortcut
   properties. Retain the existing `left`/`top` aliases without adding storage;
   `right`/`bottom` retain their coordinate-plus-dimension calculations.
   Keep public stored coordinates/dimensions, movement, constructors, and
   unnormalized dimensions unchanged. Point needs no artificial properties.
   The tooling CTest passed, covering property metadata, unchanged compiled and
   interpreter reads, and rejected edge assignments. Test and SDK builds,
   strict MkDocs validation, and reproducible grammar generation also passed.
   Stop for review before selecting the minimal native geometry bridge and
   resuming the object-script game migration.

The deferred VM fault-temporary cleanup issue remains outside this scope.

### Hub properties and shortcuts validation

Full and shortcut hub properties use accessor-only metadata in the shared
PropertyId catalog and ordinary receiverless function calls. Stored variables
remain separate. Declaring hub/type ownership and callable receiver queries are
distinct, without automatically changing existing class/struct methods.

Matched shortcuts, ordinary setter statements, inline callback capture,
file-scoped hub privacy/private setters, type-exposure checks, and struct-valued
snapshot/writeback behavior have focused regression coverage. Editor completion
and public exports expose properties without their internal accessor functions.

The language/tooling/remaining CTests, compiler-export and LSP-process checks,
runtime/compiler/LSP/manager build, 10 editor checks, reproducible grammar
generation, and strict MkDocs validation passed. Both new guide examples were
compile-checked; runtime behavior is covered by language regressions. Scratch
files were removed. No new VM instructions or manual gameplay/editor validation
were introduced.

### Auto-static methods validation

Named source methods without receiver use support type-qualified and existing
instance calls, while retaining their declaring-type and file-private access
rights. The initial implementation tracked receiver references during parsing
and resolution. The completed refinement replaces that coupling with a
post-parse structural scan, including literal placeholders, callbacks, and
dynamic formatting, before type inference.

Instance expressions retain their evaluation order and lifetimes. Static frames
have no receiver; the typed interpreter exposes static method invocation and
preserves ordinary struct argument/result ownership. Constructors, object-script
file bodies, property accessors, and dynamic-formatting methods remain bound.
Native frame inspection needs explicit receiver use in the source method.

Focused regressions cover mixed overloads, recursive calls, private types and
members, receiver captures, empty/owned struct results, interpreter frames, null
instance expressions, and type-qualified editor queries. The language/tooling/
remaining CTests, compiler exports, and LSP process checks passed. The
runtime/compiler/LSP/manager build, 10 editor checks, reproducible grammar
generation, exact guide example compilation, and strict MkDocs validation also
passed. Scratch files were removed. No new VM instructions or manual gameplay
or editor validation were introduced.

The refinement's phase regression verifies receiver requirements before return
type inference, including nested callbacks and literal/dynamic formatting.
Statement/expression-child regressions cover structural receiver dependencies.
Static invocation through `Interpreter::runFunction` preserves argument
validation, receiver rejection, closure handling, and owned struct results.
The removed static-specific API and receiver tracker have no remaining
source/test/documentation references.

Refinement validation: the language/tooling/remaining CTests, compiler exports,
LSP process checks, runtime/compiler/LSP/manager build, byte-identical grammar
check, and strict MkDocs validation all passed. Scratch output was removed.
No new VM instructions or manual gameplay/editor validation were introduced.
Stop for review before geometry method-to-property conversion.

### Compiler consolidation follow-up

Status: implemented and validated; awaiting review.

- Share member kinds and metadata through `CompositeMemberDeclaration`.
- Keep `CompositeDeclaration` as shared declaration metadata, with specialized
  `ClassDeclaration` and `StructDeclaration` subclasses.
- Use `parseClassDefinition` and `parseStructDefinition` entry points with
  class/struct-specific registration and field resolution. Share only
  type-neutral member-token and callable-body parsing helpers, without
  class-versus-struct keyword/type dispatch in the shared parser code.
- Keep typed class/struct entry points and distinct field-initialization and
  runtime storage paths. Variables and properties remain separate catalogs.
- Add `hasGetterMethod()` and `hasSetterMethod()` to property metadata, with
  script-property overrides, and use them for accessor-presence checks.
- Complete the dependent test API/ID migration. Preserve typed interpreter
  read-only/write-only errors and use separate raw result slots when test calls
  return different types.

The language/tooling/remaining CTest groups, compiler-export and LSP-process
checks, SDK build, and strict MkDocs validation passed. No new VM instructions
or runtime ownership redesign were introduced. No manual gameplay validation
was performed. Privacy, hub properties, shortcuts, and geometry conversion
remain separate increments.

### Redundant Entity facade retirement

Approved sequence:

1. Retire this dynamic properties and functions with complete existing Entity
   member replacements. Preserve the remaining contexts, callbacks, and APIs.
2. Add explicit enum numbering and compiler-generated one-int enum structs,
   private construction, immutable named values, and ordinary conversion
   members. Preserve strong typing, same-enum equality, collections, and native
   binding contracts. Unnumbered values start at 1 and continue from the
   preceding number plus one; reject duplicate numbers and overflow.
   `EnumType.toValue` accepts any int, including unnamed values; `value.toInt`
   returns it. Default-initialized enum values are 1 even when unnamed.
   Existing struct constants, equality, collection, and default-initialization
   differences must be handled explicitly without enum-specific VM shortcuts.
3. Move alignment declarations into Nomad, expose typed Entity text alignment,
   and retire its dynamic facade.

First increment implementation:

- Remove 42 this dynamic property registrations, using existing source fields,
  properties, and native member bindings rather than retaining aliases.
- Remove this.setSprite and this.setText. Callers use spriteName and textFont/text.
- Delete the unused dynamic-property includes and font-facade registration hooks.
- Keep bare this, this.text.alignment, and the 15 remaining flat this functions.
  This increment does not change custom-context fallback, enum representation,
  identifier tokenization, localization, or callback-family semantics.
- Migrate the packaged consumer, typed compiler fixtures, audio capture, and
  interpreter tests to explicit Entity references. Tracked velocity setters,
  raw paused assignment, source geometry setters, and resource ownership retain
  their existing behavior.
- Add exact remaining-dynamic-API coverage and retain source/native/interpreter,
  physics, resource, and callback regression checks.

Validation:

- The game state, storage, and callback CTests passed on the clean a6e30d94
  baseline before editing or rebuilding.
- Builds passed for nomad_test, nomadc, nomad-cli, and nomad-runtime. Initial
  failures identified two obsolete CMake source entries and the audio test's
  missing EntityObject include; both were corrected, and the approved retry passed.
- Twenty focused cases passed with 635 assertions, covering the exact remaining
  dynamic API, source/native/interpreter storage, physics setter behavior, text
  and Font ownership, typed compiler diagnostics, and audio callback context.
- The regular Nomad runtime passed 149 cases with 668 expectations.
- The actual package-smoke consumer check passed, and its Nomad tests passed
  10 cases with 594 expectations in each assertion mode.
- Compiler exports and packaged graphical smoke CTests passed.
- Retained game bindings are current. The regenerated editor grammar is
  byte-identical to a second generation.
- The live engine-only API contains only this:int and
  this.text.alignment:alignment as dynamic variables, plus 15 flat this native
  functions. No removed sprite/text function or dynamic-property alias remains.
- Whitespace validation passed. Full unit/startup/distribution checks and strict
  MkDocs validation were not rerun. No manual gameplay, commit, or push occurred.

Stop for review after this increment; numbered enum structs and their conversion
members are next.

### Numbered enum and default-value foundation

The user approved splitting the enum increment after checking the shared paths:

1. Implement explicit integer-literal numbering and default-initialized value 1
   while retaining the existing one-int enum storage and native ABI.
2. Agree and implement shared inline-value support for constants, collection
   storage, and operators before lowering enums to ordinary structs.
3. Generate the private one-int enum struct and its ordinary toValue/toInt
   members, preserving named values, typing, equality, and native bindings.
4. Move alignment declarations into Nomad and retire the text-alignment facade.

Ordinary struct constants and type arguments are currently rejected; collection
element storage and scalar-register operator emission also need explicit review.
This increment does not bypass those contracts or introduce enum-specific
struct branches or VM instructions.

Implementation:

- Enum elements accept `name = <int literal>`, using the existing tokenizer.
  Omitted numbers start at 1 and continue from the previous number plus one.
- Reject duplicate numbers, including inferred duplicates, and report overflow
  before computing an inferred successor to the largest int.
- Default enum storage is 1 even when that number is unnamed. Compiled local
  initialization uses the existing type-default instruction so enum fields in
  constructed and nested structs agree with class, array, and host defaults.
- Preserve current type identity, immutable names, equality, native numeric
  metadata, and binding storage. Conversions and struct lowering are not added yet.
- Add focused compiler metadata/rejection coverage and ordinary Nomad behavior
  coverage for default fields, nested values, arrays, and copies.

Validation:

- The language CTest passed on clean c71c902e before edits or rebuilding.
- Builds passed for nomad_test, nomadc, nomad-cli, nomad-runtime, and nomad-lsp.
- Eight focused enum/native-contract cases passed with 91 assertions, including
  exact signed integer limits, inferred successors, duplicate/overflow errors,
  documentation metadata, strong typing, and unnamed default values across
  host, class, struct, nested struct, and array initialization.
- The regular Nomad runtime passed 150 cases with 678 expectations. Its new
  source case verifies default 1 instead of the first declared number, array
  writes, nested fields, and independent struct copies.
- The actual consumer check passed, followed by 10 cases with 594 expectations
  in each assertion mode. Retained game bindings are current.
- Value cleanup, compiler exports, and the LSP process CTests passed. The first
  selected test call hit a compiler executable file lock during a concurrent
  grammar check; serial testing resolved it. The LSP process initially timed
  out, leaving scratch fixtures; a clean isolated retry passed without changing
  the test or its time limits.
- The retained editor grammar is byte-identical to generation with the updated
  SDK; no grammar or exported member-name changes were needed.
- Whitespace validation passed. Full post-change unit/game suites, strict
  MkDocs validation, and manual gameplay were not run. No commit or push occurred.

Stop for review. Next, discuss the shared inline-value constant storage,
collection-element storage, and comparison contracts before implementing that
foundation. Enum-struct lowering and toValue/toInt follow it; source alignment
declarations and text-alignment facade retirement follow the enum work.
