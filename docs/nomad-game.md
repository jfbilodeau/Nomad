# Game module

Select `game` in `nomad.toml` for windows, input, graphics, audio, scenes,
entities, and game resources:

```toml
[nomad]
modules = ["game"]
```

The module automatically loads
[system](nomad-system.md). Collections are separate: add
`collections` explicitly when a game uses lists or arrays.
See [Runtime modules](modules.md) for module setup.

## Startup and configuration

After resources and scripts are initialized, the game executes `game.entry` (default
`main`). The entry must take no arguments and return `void`. After that function
returns, the game event loop handles input,
updates, and rendering until shutdown is requested.

The module host supplies the game's application VM after successful compilation,
before script initializers run. Checking and editor analysis configure the game
API without an application VM or entry execution. Resource preparation, splash
display, and compilation still finish before entry.

Configure the initial window with `window.title`, `window.resolution`,
`window.size`, and `window.fullscreen`. Set `resources.directory` to choose the
asset root; this setting does not affect script locations. Script directories
are project-relative, with `scripts.directories = ["res/scripts"]` in generated
game projects. See [Project configuration](configuration.md) for defaults,
resource directories, and validation rules.

## Game API hubs

The API uses the `game`, `game.audio`, `game.music`, `game.debug`,
`game.debug.console`, and `game.debug.draw` hubs. Scripts can extend these open
hubs with their own declarations.

## Color values

`Color` is a Nomad struct containing a packed RGBA `value:int`. `new Color`
starts as transparent black; `new Color packed` retains the low 32 bits of the
supplied integer. Assigning `value` also retains only those bits.

The writable `red`, `green`, `blue`, and `alpha` properties read bytes from 0
through 255. Component writes use the low 8 bits and preserve the other channels.
The corresponding `redFloat`, `greenFloat`, `blueFloat`, and `alphaFloat`
properties read normalized values. Float writes clamp to 0.0 through 1.0 and
round to the nearest byte; NaN prints a warning and becomes zero.

```nomad
shade = new Color (color.rgba 17 34 51 68)
shade.red = 255
shade.alphaFloat = 0.5
game.scene.tint = shade
game.scene.tint.blue = 64
```

Scene `tint` is a stored Color field, so its component edits persist. Assigning,
passing, or returning a Color otherwise copies its value; editing a copy does
not modify the original.

The existing `color` palette constants and `color.rgb`/`color.rgba` builders
remain packed integers. Wrap them in `new Color ...` when assigning a Scene
tint. Use `.value` when passing a Color to integer color APIs such as
`game.clearColor` or entity text colors.

## Image references

The root `Image` class describes an existing native texture. References share
the same resource rather than copying its pixels. A source
[Sprite descriptor](sprites.md#sprite-descriptors) exposes its texture through
the `texture` field.

| Read-only property | Type | Meaning |
| --- | --- | --- |
| `name` | `string` | Resource name |
| `width` | `int` | Width in pixels |
| `height` | `int` | Height in pixels |
| `valid` | `bool` | Whether the GPU texture is still available |

```nomad
fun describeImage image:Image
    return $"{image.name}: {image.width}x{image.height}"
end
```

`game.loadImage name` loads `name + ".png"` and returns an Image object.
Each call creates a separate image, including repeated names. Missing files
raise a runtime error. Images may also be supplied by the embedding host; the
foreign class declares no constructor or GPU-operation methods.

`Image` replaces the former Nomad `Texture` type, and `game.loadImage` no longer
returns an integer ID. Sprite's `texture` field now has type Image; its name and
native resource are unchanged.

Retaining a reference does not keep the Game or renderer alive. After Game
shutdown, `valid` is false while the name and dimensions remain readable.
Releasing the remaining references afterward is safe.

## Sprite and animation descriptors

The root `Sprite` and `Animation` classes expose shared mutable metadata supplied
by the embedding host. Their constructors are private. Animation keys are
`name`, `variant`, and `direction`; its ordinary `Sprite[]` frame list can be
edited or replaced, and `frameCount` is read-only. Empty frame lists suspend
playback without clearing the selected animation or resetting its counters.
See [sprites and animations](sprites.md) for the full contracts.

## Geometry values

The game module supplies four root struct types:

| Type | Coordinate fields | Uses |
| --- | --- | --- |
| `Point` | `int` `x`, `y` | Integer positions and dimensions |
| `Rectangle` | `int` `x`, `y`, `width`, `height` | Integer pixel rectangles |
| `PointF` | `float` `x`, `y` | Fractional positions, velocity, and destinations |
| `RectangleF` | `float` `x`, `y`, `width`, `height` | Fractional world geometry |

```nomad
pixel = new Point 16777217 3
pixelBounds = new Rectangle pixel.x pixel.y 16 24
assert pixelBounds.right == 16777233
```

Use the floating-point types for Entity movement and physics:

```nomad
point = new PointF 10.0 20.0
rectangle = new RectangleF 0.0 0.0 100.0 50.0
copied = rectangle
copied.move point.x point.y
assert rectangle.left == 0.0
assert copied.right == 110.0
```

Fields are writable. A rectangle's `x` and `y` denote its top-left position.
Each type has a zero-valued constructor and a value constructor accepting all
fields in its coordinate type. `move deltaX deltaY` accepts that same type and
shifts a value without changing its size.

Both rectangle types expose read-only edge properties `left`, `top`, `right`, and `bottom`.
They reflect its current fields: `left` is `x`, `top` is `y`, `right` is
`x + width`, and `bottom` is `y + height`. Assign the stored position or size
fields to change the edges; the edge properties cannot be assigned. Dimensions
are not normalized or restricted. Struct assignment and arguments copy the
fields, so changing a copy does not change the original.
`topLeft` and `size` return independent `Point` snapshots for `Rectangle`, and
`PointF` snapshots for `RectangleF`.

The former floating-point `Point` and `Rectangle` APIs are now `PointF` and
`RectangleF`. Update existing float-valued constructors, annotations, and C++
generated-wrapper names accordingly. The base names now use integers; this
change does not add geometry conversions or change Entity/physics coordinates
to integers.

These root names are reserved by the selected game module; use another name or
a hub-qualified type for project-defined geometry. The types do not yet change
entity properties or automatically write geometry values back to engine objects.

## Scene lifecycle callbacks

Register parameterless `game.SceneCallback` functions on an explicit Scene
reference:

```nomad
game.scene.onUpdate fun
    print "Before entity updates"
end

game.scene.onPostUpdate fun
    print "After the scene update"
end
```

`onUpdate` runs before entities update. `onPostUpdate` runs after entity updates,
physics, camera updates, and layer ordering, before the
Scene's frame number increments. Each registration replaces the previous
callback for that slot. Pass `game.SceneCallback.empty` to disable a slot.

Registration targets its receiver without changing the current scene/entity
context. Captures remain available after the registration call returns.
Callbacks run later on Game's host VM in the Scene's context, without a current
entity. Existing non-restoring Game execution-context rules still apply.

Replacing a running callback is safe: the active invocation completes using its
original callback. A pre-update callback can replace or disable the post-update
callback for the same frame; a replacement pre-update callback starts next time.
Callback failures propagate; an update that faults does not reach later phases
or increment its frame number, and prior side effects are not rolled back.

The old `scene.onUpdate` and `scene.onPostUpdate` globals are removed without
aliases. Use `game.scene` for current-scene access, or keep an explicit Scene
reference. Unavailable references fault normally; removal releases their stored
callbacks and captures. The pre-update routing bug is corrected: registering
only a pre callback now runs it, and post callbacks no longer also run in the
pre-update slot.

## Entity update callbacks

Use `game.entity` to obtain the current Entity, or keep an explicit Entity
reference. Repeated reads in the same entity context return the same reference.
Reading `game.entity` outside an entity context raises a runtime error, including
inside a Scene callback that has no current entity.

```nomad
game.entity.onUpdate fun
    this.x = this.x + 1.0
end
```

`onUpdate` accepts a parameterless void `Entity.UpdateCallback` message and
replaces that Entity's previous update handler. Its `this` is the entity being
updated, not the registering object's lexical receiver. Ordinary captured locals
remain available after registration returns. Pass `Entity.UpdateCallback.empty`
to disable it. Registration does not change the current scene/entity context.

Ready-to-call delegates, including `game.EntityCallback`, are not implicitly
rebound as update messages. Use a compatible Entity method reference or inline
`fun`/`then` body. An existing ordinary function taking an Entity can be called
explicitly from that body, passing `this`. Creation messages retain the separate
`Entity.CreationMessage` name and contract.

The callback runs on Game's host VM in the receiving Entity's scene/entity
context, between its before-update and after-update systems, before movement and
animation updates. Scene updates skip paused entities. Existing non-restoring
Game execution-context rules still apply.

The active callback completes even if it replaces or clears itself. A replacement
is used on the next Entity update; a callback installed by a before-update system
can run in the same update. Failures propagate and prevent the remaining Entity
and Scene update phases from running; prior side effects are not rolled back.
Entity removal releases the stored callback and its captures.
If a handler removes its native Entity immediately, the update raises the normal
unavailable-Entity error before continuing to later phases.

The old `this.onUpdate` and `other.onUpdate` globals are removed without aliases.
Use `game.entity.onUpdate` for the current Entity. For multiple entities, query
with `game.select` or `scene.select` and register through each explicit receiver.
Scene, arrival, animation, camera, collision, and timer callbacks are unchanged.

## Custom events

`Scene` and `Entity` are open classes. Ordinary application code can
introduce typed fields through assignments; the fields then exist on every
instance of the corresponding type. Their private constructors and native
lifetime rules are unchanged.

Use delegate-valued fields for custom events and ordinary Nomad functions for
broadcasts:

```nomad
delegate CustomEvent value:float

fun setCustomEvent target:Entity callback:CustomEvent
    target.customEvent = callback
end

fun broadcastCustomEvent target:Scene value:float
    entities = target.select fun entity
        return true
    end

    for entity in entities
        callback = entity.customEvent
        if !CustomEvent.isEmpty callback
            CustomEvent.invoke value callback
        end
    end
end
```

Pass an inline or named callback to `setCustomEvent`. Pass `CustomEvent.empty`
to clear it. A newly introduced callback field is unbound until assigned;
`isEmpty` handles that state too. Scene callback fields work the same way.

This broadcast runs synchronously on the calling VM, in the query's snapshot
order. It does not implicitly change the current game scene/entity context.
Closures keep their lexical captures. Snapshotting the callback in a local
allows safe replacement during invocation. Errors propagate, stopping the loop
without rolling back callbacks that already ran.

Use the selection predicate for filtering, or query through `game.select` to
choose entities across scenes. There is no new event queue or `entities`
property. The old typed `this.on`, `other.on`, `scene.on`, `game.trigger`,
`scene.trigger`, `scene.trigger.layer`, `this.trigger`, and `other.trigger` APIs
are removed without aliases. The string-named `scene.queue`, `this.oldon`,
`other.oldon`, `this.oldtrigger`, and `other.oldtrigger` APIs are also removed,
without replacements. Existing callback timers and engine lifecycle callbacks
keep their existing contracts.

## Selecting entities

`game.select` searches all scenes. `scene.select` on a `Scene` reference
searches only that scene. Both accept `game.SelectPredicate`, a callback taking
an explicit `entity:Entity` and returning `bool`, and return `Entity[]`.

```nomad
entities = game.scene.select fun entity
    return entity.name == "test"
end

for entity in entities
    entity.pause
end

print $"Matches: {entities.count}"
```

Both queries include every layer and include the current entity if it matches.
Predicates run synchronously on the calling VM; neither query implicitly changes
the current Scene, `this`, or the legacy `other` list. Name matching, filtering,
and actions on the result use ordinary Entity members and loops.
`game.select` does not require a current scene. `game.scene.select` still faults
outside a scene context, and selecting through a removed Scene reference faults
before invoking the predicate. An unbound predicate raises
`Selection predicate is unbound`, even when there are no candidates.

The candidate references are snapshotted before predicates run. Results preserve
entity insertion order within a scene; game-wide results use the current scene
traversal order first. New entities created during a predicate are not added to
that query's candidate snapshot. Predicate errors propagate without returning a
partial result; explicit side effects of predicate code are not rolled back.

The returned array is a snapshot of references, not copied entities or a live
query. Editing the array does not add, remove, or replace entities in a scene.
Editing an Entity through an array entry updates the original. References do
not keep native entities or scenes alive: removing a candidate or a result
invalidates its usual source/native members. A predicate that uses a reference
removed by earlier predicate code encounters the ordinary invalidation error.

The old `select`, `select.all`, `select.byName`, `select.this`, `select.count`,
and `others.count` registrations are removed without aliases. Replace ambient
selection/broadcast sequences with a query and a loop; use the result array's
`count` for the number of matches. Remaining legacy `other` APIs use the
host-provided context; the new queries do not populate that context.

## Scene tile-map dimensions

The current scene exposes four dimension queries:

| Member | Meaning |
| --- | --- |
| `game.scene.tileMapWidth` | Map width in tiles |
| `game.scene.tileMapHeight` | Map height in tiles |
| `game.scene.tileMapWidthInPixels` | Map width in pixels |
| `game.scene.tileMapHeightInPixels` | Map height in pixels |

Use the same members on an explicit `Scene` reference to query another
scene. Values are integers and start at zero. Map width/height are `present`
fields; the pixel dimensions are read-only computed properties.
`loadMap mapName tileSetTexture` sets these values using the loaded map and its
tileset cell size. `loadMap` and `addAnimatedTile` keep their existing behavior.

The former `scene.tilemap.width`, `scene.tilemap.height`,
`scene.tilemap.width.pixel`, and `scene.tilemap.height.pixel` built-ins are
removed without aliases. Outside a scene context, `game.scene` raises a runtime
error. Removed scene references cannot read their dimension fields or properties.

## Scene identity

Typed `Scene` references expose a `present id:int` field, readable by
callers but assignable only by the declaring type. It is the
same ID returned when the scene was queued for creation. Reading an explicit
reference does not select the scene or change the execution context.

Use `game.scene.id` for the current scene. Outside a scene context, `game.scene`
still raises a runtime error. An integer ID snapshot remains a number after
removal; accessing `id` through a removed Scene reference raises a runtime error.
Native allocation and queued ID snapshots are unchanged.

## Entity identity

Typed `Entity` references expose a `present id:int` field, readable by
callers but assignable only by the declaring type. The ID is
assigned when the entity is created and is local to its scene. Reading it does
not select the entity or change the current execution context.

```nomad
fun describeEntity entity:Entity
    return $"{entity.id}: {entity.name}"
end
```

Legacy bare `this` and `other` values still return integer entity IDs. Queued
operations and callbacks keep the IDs captured when they were registered.
An integer ID snapshot remains a number after removal; accessing `id` through a
removed Entity reference raises a runtime error, like its other source members.

## Entity movement

Typed `Entity` references and lexical entity `this` receivers expose four
movement methods:

| Call | Destination and arrival callback |
| --- | --- |
| `entity.moveTo x y speed` | Coordinates, without a callback. |
| `entity.moveToThen x y speed callback` | Coordinates and a `game.EntityCallback` delegate. |
| `entity.moveTo destination speed` | A `PointF`, without a callback. |
| `entity.moveToThen destination speed callback` | A `PointF` and a `game.EntityCallback` delegate. |

`game.EntityCallback` is a reusable parameterless delegate. It replaces the
former `game.EntityArrival` name. Callback-taking movement uses `moveToThen`;
`moveTo` no longer has callback-taking overloads.

Coordinates and speed are floats; speed is measured in pixels per second.
PointF arguments supply a coordinate snapshot: changing the original PointF later
does not retarget the movement. Zero and negative speeds remain accepted.

```nomad
fun travel entity:Entity
    destination = new PointF 100.0 200.0
    entity.moveToThen destination 60.0 fun
        print "Arrived"
    end
end
```

Each call replaces the previous move-to request and its callback, including when
the new request has no callback. Arrival is checked on later updates, not during
the setup call. Completion stops the movement before invoking the callback, so
the callback may start a new request. The entity retains its callback and captures
after completion or move/stop cancellation, until replacement or removal.
Velocity-only setters do not cancel move-to motion.

Legacy context calls retain their coordinate forms: `this.moveTo x y speed`,
`this.moveToThen x y speed callback`, and their `other` equivalents. `other`
calls still broadcast: arguments and the callback are evaluated once and shared
across the selection. An empty selection still evaluates the arguments but
moves nothing. Bare legacy `this` and `other` values remain integer IDs, not
typed entity references. Lexical entity `this` uses the ordinary methods above;
`moveToThen` is an ordinary class method, not a context-call alias.

## Body types

The module declares the `body` enum in Nomad. Its values remain `body.static`,
`body.dynamic`, and `body.kinematic`, numbered 1, 2, and 3. Legacy
`this.body.circle`, `this.body.rectangle`, and their `other` equivalents retain
their arguments and selection behavior.

Module hosts bind the legacy body functions after script declarations are
available. Standalone C++ hosts must compile the module's body declaration and
call `Game::registerBodyFunctions()` before compiling code that calls those
functions. Load declarations with the game module's source-root ownership, as
module hosts do. Creating a Game alone no longer declares this enum or these
functions.

## Physics worlds

`PhysicsWorld` is a reference-semantic native resource:

```nomad
world = new PhysicsWorld 0.0 0.0
alias = world
world.step (1.0 / 60.0)
world.destroy
assert alias.valid == false
alias.destroy
```

Supply horizontal and vertical gravity to the constructor. `step timeStep`
advances the world by the supplied number of seconds using four Box2D substeps.
Gravity must be finite; the timestep must be finite and nonnegative. A zero
timestep is accepted.

The read-only `valid` property reports whether the native world still exists.
`destroy` immediately releases the world and its native bodies, even when aliases
remain. Repeated destruction is safe; stepping a destroyed world raises a runtime
error. Releasing the last reference also destroys a world that has not been
explicitly destroyed.

Existing scene physics keeps its per-layer worlds and current behavior.

## Physics bodies

Construct a body in a live world using the existing `body` enum:

```nomad
world = new PhysicsWorld 0.0 0.0
physicsBody = new PhysicsBody world body.dynamic
physicsBody.addCircle (new PointF) 1.0 1 3 false
physicsBody.addRectangle (new RectangleF 0.0 0.0 2.0 3.0) 2 3 true
physicsBody.setTransform 10.0 20.0 0.0
physicsBody.setVelocity 2.0 0.0
world.step 0.5
physicsBody.destroy
world.destroy
```

`valid`, `x`, `y`, and `angle` are read-only properties. Transforms use world
coordinates and radians; velocity is in world units per second.
`addCircle center radius category mask sensor` and
`addRectangle rectangle category mask sensor` attach shapes owned by the body.
Both return an opaque integer shape token; callers may ignore it.
Shape coordinates are body-local: a circle uses its center, while a rectangle
uses its top-left corner and dimensions. Multiple solid or sensor shapes may be
attached. Categories and masks use their integer bit patterns; sensor shapes
detect overlaps without producing a solid collision response.

Transforms, velocities, and shape coordinates must be finite. Circle radii must
be finite and nonnegative; rectangle dimensions must be finite and positive.
Other Box2D material settings retain their defaults.

A body retains its world. Releasing the last body reference or calling `destroy`
immediately releases its native body, attached shapes, and retained world
reference. Repeated destruction is safe. Destroying a world invalidates all its
bodies even when references survive; `valid` becomes false and other body
operations raise runtime errors.

Existing entity body configuration and collision callbacks continue to work.

## Physics collision notifications

After stepping a world, call `forEachCollision` with a
`PhysicsCollisionHandler` delegate:

```nomad
world = new PhysicsWorld 0.0 0.0
sensor = new PhysicsBody world body.kinematic
visitor = new PhysicsBody world body.dynamic
sensorShape = sensor.addCircle (new PointF) 2.0 1 2 true
visitorShape = visitor.addCircle (new PointF) 1.0 2 1 false
world.step (1.0 / 60.0)
world.forEachCollision fun collision
    assert collision.kind == PhysicsCollisionKind.SensorBegin
    assert collision.firstShape == sensorShape
    assert collision.secondShape == visitorShape
end
world.destroy
```

`PhysicsCollision` is an ordinary Nomad struct with fields `kind`, `firstShape`,
and `secondShape`. Its constructor accepts those three values. Kinds are
`PhysicsCollisionKind.SensorBegin`, `SensorEnd`, `ContactBegin`, and `ContactEnd`.
Sensor pairs place the sensor first and the visitor second; solid-contact pairs
retain Box2D's A/B order. Multiple shape pairs produce separate notifications.

Sensor notifications are enabled for the shapes created by these APIs.
Solid-contact notifications remain disabled unless enabled for a shape with
`physicsBody.setContactEvents shapeToken true`; use `false` to disable them.
Configure this before stepping, since changing notification settings during
an existing contact can lose its begin/end pair. The shape must still be live
and belong to that body; invalid, destroyed, and foreign-body tokens raise errors.
These settings do not change collision filtering or solid collision response.

Enumeration copies the currently available notifications before invoking the
handler. Group order is sensor begin, sensor end, contact begin, then contact end,
preserving Box2D order within each group. Handlers may destroy resources or step
again without invalidating the copied values being enumerated. Copy a value into
your own fields or collections to retain it. Handler errors propagate and stop
that enumeration. Repeated enumeration reads the available notifications again;
it does not consume a queue. Stepping alone does not call any handler.

Shape tokens identify shapes only within their originating world's lifetime.
Treat them as opaque values, not persistent IDs or promises that a shape remains
valid. Retained collision values remain readable after shapes or the world are
destroyed and do not keep resources alive. End notifications may name destroyed
shapes, so keep any application association needed to process them yourself.
Calling enumeration on an already-destroyed world raises an error; world
destruction does not synthesize a final notification batch.

## Window

Use `game.window` to read or change the running game's window:

```nomad
game.window.title = "My game"
game.window.setSizeAndCenter 800 480
game.window.setResolution 800 480

window = game.window
mouse = window.mouse
resolution = window.resolution
mouse.x = 100.0
resolution.width = 960
```

Assignments share the same live window, mouse, and resolution objects. The
`game.window` reference and its `mouse` and `resolution` properties are read-only;
their writable members remain assignable. New windows cannot be constructed
with `new`. Access through a retained reference after the game is destroyed
raises a runtime error.

Window callbacks use the same receiver, for example `game.window.onClose` and
`game.window.onResize`. A close request does not stop the game automatically when
an `onClose` callback is registered.

Existing scripts must replace the old `window.*` APIs with `game.window.*`.
Window configuration keys in `nomad.toml` remain unchanged. Available properties,
methods, and callback signatures are listed in the [Engine API](engine-api.md).

## Scenes

`Scene` and `Entity` are root-level classes provided by the game module, not
members of the `game` hub. Use annotations such as `target:Scene` and
`entity:Entity`. The former `game.Scene` and `game.Entity` type names are removed
without aliases; the `game.scene` and `game.entity` accessors remain unchanged.

Read `game.scene` to obtain the scene for the current script invocation:

```nomad
current = game.scene
current.loadInputMapping "controls"
current.createEntityByName "entities.player" 100.0 100.0 0
```

Repeated reads in the same scene return the same reference. A retained reference
continues to target that scene when another scene becomes current. Reading
`game.scene` outside a scene context raises a runtime error.

The following former `scene.*` functions are now methods on this reference:

- `addAnimatedTile`
- `createEntity`, `createEntityByName`, `createEntityByNameThen`, `createEntityThen`
- `createTextByNameEntity`, `createTextEntity`, `createTextEntityAndThen`
- `loadInputMapping`, `loadMap`
- `pauseAll`, `unpauseAll`, `removeSelf`

Callback-taking Entity creation methods put value inputs before their initializer
and completion messages. Both handlers use `Entity.CreationMessage`, a
parameterless void message declared inside `Entity`.

`CreationMessage` replaces the former `CreationCallback` name without an alias.
The update message remains `Entity.UpdateCallback`.

| Call | Callbacks |
| --- | --- |
| `current.createEntity x y layer initializer` | Initializes the new entity. |
| `current.createEntityThen x y layer initializer onCreated` | Initializes the new entity, then runs `onCreated`. |
| `current.createTextEntity x y layer text initializer` | Initializes the new text entity. |

The former initializer-first order is removed. By-name creation methods keep
their value arguments; their final completion handler is also an Entity message.
Creation and removal remain queued. `removeSelf` does not invalidate the reference until removal is processed;
using it after removal or game destruction raises a runtime error. Scenes cannot
be constructed with `new`.

Entity initializer and completion messages receive the newly created Entity as
`this`, not the caller's lexical receiver. They retain other captured values when
creation is requested, so they can run after the requesting function has returned:

```nomad
fun spawn current:Scene label:string
    current.createEntity 100.0 100.0 0 fun
        this.name = label
    end
end
```

The Entity is constructed and added to its target scene first. Its initializer
then runs, followed by a nonempty post-create message on the same Entity. Both
handlers return void; creation does not replace the created object or return it
synchronously. An empty completion message is ignored. Finishing or cancelling
a queued request releases its captured values; an initializer failure propagates
and prevents the post-create message.
If initialization removes the Entity immediately, completion raises the normal
unavailable-Entity error rather than invoking a handler on a removed object.

Named initializers, including a tile-map object's `script` entry, remain ordinary
void script functions with one explicit `Entity` parameter. A script file
used by name starts with:

```nomad
params entity:Entity
entity.name = "player"
```

A named function instead declares `fun initializeEntity entity:Entity`.
Missing or incompatible names are reported before the request is queued.
Parameterless initializer functions must be migrated; they are not silently
wrapped or rebound as messages.

Scene creation, timer, movement, animation, and collision callbacks keep their
current contracts. Entity updates use `Entity.UpdateCallback` messages.
Ordinary functions can still
use legacy entity context for APIs not yet migrated. A message's typed `this`
does not fall back to those legacy dotted names or acquire extra private access.
This change does not remove `game.entity`.

For `createEntityThen`, `then` may be used only for the final `onCreated`
callback. Ordinary right-to-left evaluation creates or reads the completion
message first, then the initializer, then the value inputs. Neither handler
body runs while the request is queued.

Scene properties, camera and event APIs, and custom `scene.*` variables retain
their existing syntax for now. Keep scene references in locals with another name,
such as `current`, because the `scene.*` prefix still denotes the legacy context.

## Entity geometry

`Entity` references expose source-defined writable `float` properties `x`,
`y`, `width`, and `height`. Host-bound object scripts can use the same properties
through their typed `this` receiver. Reads and writes target that entity even
when another entity is current.

Entity references also expose writable stored fields:

| Field | Type | Initial value |
| --- | --- | --- |
| `animationDuration` | `int` | `1` |
| `animationRepeat` | `bool` | `true` |
| `animationReverse` | `bool` | `false` |
| `collisionMask` | `int` | `0` |
| `mask` | `int` | `0` |
| `name` | `string` | The initializer's qualified function name for scene-factory creation |
| `opacity` | `float` | `1.0` |
| `paused` | `bool` | `false` |
| `sensorMask` | `int` | `0` |
| `speed` | `float` | `0.0` |
| `spriteX` | `float` | `0.0` |
| `spriteY` | `float` | `0.0` |
| `visible` | `bool` | `true` |
| `z` | `float` | `0.0` |
| `rectangle` | `RectangleF` | The supplied position and zero width/height |
| `previousPosition` | `PointF` | The initial rectangle position |
| `velocity` | `PointF` | `(0.0, 0.0)` |
| `destination` | `PointF` | `(0.0, 0.0)` |

These are the same values used by rendering, native C++ accessors, and the legacy
`this.*`/`other.*` APIs, not independent copies. Aliases share them; separate
entities do not. Opacity and draw-order assignments retain their existing
unrestricted values. Public entity construction remains scene-factory-only:
the `Entity` constructor is private.

The source constructor first sets the name from the assigned entity ID, such as
`<entity1>`. Scene factories then assign the initializer's qualified function
name before running it, matching their existing naming behavior. Assigning
`target.name` changes the same value used by legacy naming, by-name selection,
animation-name fallback, and the debugger; empty names remain allowed.

Assigning `x` or `y` also sets the corresponding movement-destination coordinate,
matching the legacy coordinate setters, and schedules the position for physics
synchronization. Width and height remain unrestricted, including zero and
negative values.

The four geometry/vector fields are ordinary struct values. Direct field edits
change the shared data but do not perform property-setter effects or automatically
schedule physics synchronization. For example, `target.rectangle.x = 10.0` does
not update `target.destination.x` or teleport an existing physics body; use
`target.x = 10.0` for those effects. A copied struct is an independent snapshot;
assign it back to the entity to update the stored value. Access through a
retained reference after its entity or scene is removed raises a runtime error.

Legacy `this.*` and `other.*` APIs retain their existing context and selection
behavior. Project directory configuration and factory invocation for object
scripts are not connected yet. This increment does not add native `position`,
`size`, or bounding-box properties.

### Sprite anchors

`target.spriteX` and `target.spriteY` are writable sprite-anchor offsets.
`target.setSpriteAnchor x y` sets both, and `target.setSpriteAnchor point` accepts
a PointF value. These source members share the same values as native accessors
and legacy `this.sprite.x`/`other.sprite.x` and Y access.

Rendering subtracts the offsets from the entity position. Setting an anchor
does not move the entity, change its movement destination, or alter its sprite
or animation. Values are not clamped. Existing legacy centering and repositioning
methods keep their current behavior; sprite resources and playback remain native.

### Animation identity

Entity references expose writable string properties `animationName`,
`animationVariant`, and `animationDirection`, initially `""`, `"idle"`, and
`"south"`. They share the values used by native accessors and legacy
`this.animation.*`/`other.animation.*` access.

Changing a value requests animation lookup on the next entity update, not at
assignment time. Assigning the same text does not request another lookup or
resume a stopped animation. An empty animation name uses the entity's name
when lookup occurs; changing the entity name alone does not request lookup.
Unrecognized names remain allowed and use the existing missing-animation
diagnostics when resolved.

Existing play-animation calls still request lookup even when the variant is
unchanged. Resource selection, frame timing, and completion callbacks retain
their existing behavior.

### Animation controls

`target.animationDuration` is the update-count duration used when the animation
frame countdown next reloads. Changing it does not reset an active countdown.
Zero and negative values remain allowed; after such a duration is loaded,
playback advances on each update.

`target.animationRepeat` and `target.animationReverse` control repeating and
reverse playback at the existing frame-advance boundary. Writes to these fields
do not start/restart an animation, replace resources, or request another lookup.
Native setters and legacy `animation.speed`, `animation.repeat`, and
`animation.reverse` access use the same values.

Existing play-animation calls set these controls while retaining their resource
lookup and callback behavior. Callback changes to the duration are visible to
the countdown reload after that callback returns. Playback, completion dispatch,
and animation resource ownership remain native.

### Playback requests

Typed Entity references can request playback directly:

```nomad
target.playAnimation "walk" 4 true false
target.playAnimationThen "walk" 4 false false fun
    print "Animation completed"
end
```

The arguments are variant, duration, repeat, and reverse, followed by a
parameterless, void-returning callback for `playAnimationThen`. Requests update
the same controls as the native and legacy APIs and schedule resource lookup
for the next entity update. They do not immediately select a sprite, advance a
frame, or reset the current frame index/countdown.

`playAnimation` clears any previous completion callback. `playAnimationThen`
retains its callback and captured values until replacement, clearing, or entity
detachment. Completion alone does not clear it: repeating playback can invoke
the same callback again. A callback can replace or clear itself while running.
Its captured receivers retain their lexical meaning; native dispatch still
sets the current entity to the animated entity.

Legacy `this.playAnimation` and `this.playAnimationAndThen` keep their existing
names and context/selection behavior.

### Body filters

`target.mask` supplies the category bit pattern for the entity's shapes.
`target.collisionMask` supplies the solid-shape filter; `target.sensorMask`
supplies the sensor-shape filter. A zero collision or sensor mask omits that
corresponding shape when the body is built. Integer bit patterns, including
negative values, are preserved.

These are ordinary stored fields. Assignments through source references, native
C++ setters, generated bindings, or legacy contexts do not invalidate or rebuild
an existing body. New values apply at the next body creation/rebuild, such as
after an existing body-configuration or layer change. Body resources, shape/type
configuration, rebuild timing, and removal behavior are unchanged.

### Body configuration

Typed Entity references provide ordinary source methods:

| Method | Effect |
| --- | --- |
| `target.setNoBody` | Selects no body and schedules removal at the next physics synchronization. Already selecting no body is a no-op. |
| `target.setCircleBody type radius` | Stores circle configuration and schedules a rebuild, even when the values are unchanged. |
| `target.setRectangleBody type width height` | Stores rectangle configuration and schedules a rebuild, even when the values are unchanged. |

Use the existing `body.static`, `body.dynamic`, or `body.kinematic` enum values
for `type`. The read-only `bodyType` property reports the selected type.
The read-only `bodyShape` property uses the source `BodyShape` enum:
`BodyShape.None` is `1`, `BodyShape.Rectangle` is `2`, and `BodyShape.Circle` is `3`.
`bodyWidth`, `bodyHeight`, and `bodyRadius` are read-only floats, initially zero.
The initial shape/type are `BodyShape.None` and `body.static`.

Configuration changes are visible immediately, but native body creation,
replacement, and removal remain deferred until physics synchronization.
Setters store dimensions without checking them; the existing native shape API
validates dimensions when a corresponding shape is actually built. A circle
radius of zero is accepted. Changing shape does not clear unused dimensions or
the previously selected type. Existing legacy body APIs use this same state
and preserve their integer shape values.

### Pause and speed controls

Use `target.pause` and `target.unpause` to change the entity's paused state and
schedule its physics velocity to stop or resume at the next synchronization.
Pausing preserves the stored velocity for resumption. These are ordinary methods
on the selected `Entity`, independent of the current entity.

Assigning `target.paused` directly changes the state without scheduling a physics
velocity refresh, matching the legacy `this.paused`/`other.paused` assignments.
An existing body keeps its velocity until another operation refreshes it. Use the
methods when the body's velocity must also change.

`target.speed` is the pixels-per-second speed used by an active move-to operation.
Changing it affects the next movement update. It accepts unrestricted values and
does not start movement or change a stored velocity by itself.

### Velocity and movement controls

`Entity` provides ordinary source methods for velocity and free movement:

| Method | Effect |
| --- | --- |
| `target.setVelocity x y` or `target.setVelocity point` | Changes stored velocity and schedules a physics refresh only when either coordinate changes. |
| `target.setVelocityX x` / `target.setVelocityY y` | Sets one coordinate and always schedules a physics refresh. |
| `target.move x y` or `target.move point` | Uses the same changed-velocity behavior and cancels an active move-to operation. |
| `target.stopMoving` | Sets velocity to zero and cancels an active move-to operation. |

Velocity setters do not cancel move-to; its next movement update can replace
their velocity. Move and stop leave the destination, speed, and arrival callback
unchanged, but a canceled operation does not trigger arrival. A later move-to
request can start movement again.

Move-to steering runs after the entity's before-update systems, update callback,
and after-update systems. Each update uses the current speed divided by the
game's frames per second. A destination within that step is assigned directly,
velocity is cleared, and the request is marked complete before its arrival
callback runs. The callback runs once in the arriving entity's game context.
Normal physics position writeback still applies; reaching a destination does
not teleport an existing physics body.

Direct `target.velocity` assignments and edits to its `x`/`y` fields remain raw
data edits, without automatic physics refresh or move-to cancellation. Legacy
`this.velocity.set` and `this.velocity.clear` use the tracked velocity setter;
legacy axis assignments use the always-refresh axis setters.

## Features and guides

| Feature | Guide |
| --- | --- |
| Script functions, properties, scenes, and entities | [Engine API](engine-api.md) |
| Sprite discovery, animations, and packing | [Sprites](sprites.md) |
| Sound effects and music | [Sound and music](sound.md) |
| Localized text and text resources | [Text and localization](text.md) |
| In-game console and physics debug drawing | [Debugging](debugging.md) |

## Running and packaging

Use `nomad run`, `nomad check`, and `nomad package` to run, validate, and
distribute a game. See [CLI](cli.md) for options.

Use `system.exit` to request orderly shutdown after the current script
invocation. The game module releases its script state during shutdown.

## Fonts

Load a font and assign it to an entity:

```nomad
font = game.loadFont "fonts/main.ttf" 16
this.setText font "Hello"
```

`Font` objects cannot be created with `new`. Assignments share the same font,
which remains alive while a variable or entity references it.
The game module declares `Font` as an opaque foreign class with no source-visible
properties or methods. Game shutdown closes the native font; retained references
can still be released safely afterward.
For C++ object ownership, see
[object reference helpers](embedding.md#object-reference-helpers).
