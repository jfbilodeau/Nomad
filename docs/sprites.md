# Sprites

Nomad automatically discovers PNG files in configured resource directories,
packs them into texture pages, and registers them as sprites before the entry
script runs. Games do not need to build atlases ahead of time.

## Directory layout and names

By default, Nomad scans `res/sprites` recursively:

```text
res/
└── sprites/
    ├── player/
    │   ├── idle/
    │   │   ├── south.00.png
    │   │   └── south.01.png
    │   └── portrait.png
    └── ui/
        └── heart.png
```

Each sprite name is its resource-relative path with directory separators
replaced by dots and the `.png` extension removed:

| File | Sprite name |
| --- | --- |
| `res/sprites/player/portrait.png` | `sprites.player.portrait` |
| `res/sprites/player/idle/south.00.png` | `sprites.player.idle.south.00` |
| `res/sprites/ui/heart.png` | `sprites.ui.heart` |

Names preserve the case used by files and directories. Use the same case in
scripts. Nomad rejects names that differ only by case because those names
would be ambiguous on case-insensitive file systems.

Assign a registered sprite directly to an entity:

```nomad
this.sprite.name = "sprites.ui.heart"
```

## Sprite descriptors

The root `Sprite` class holds the same metadata used by native sprite lookup,
rendering, and legacy entity APIs. Construction is private; the embedding host
supplies registered descriptors rather than a new source-level loader.

| Member | Type | Access |
| --- | --- | --- |
| `name` | `string` | Read/write resource name |
| `texture` | `Texture` | Read/write texture reference |
| `source` | `Rectangle` | Read/write logical size and trimming offsets |
| `frame` | `Rectangle` | Read/write region in the texture page |
| `width` | `int` | Read-only `source.width` |
| `height` | `int` | Read-only `source.height` |

Both rectangles use integer pixels. Rendering selects the texture region from
`frame` and adds the `source.x`/`source.y` trimming offsets to the sprite position.
The logical width and height are not the trimmed texture-region dimensions.

Sprite references share edits. Reading a rectangle into another variable makes
an independent value; assign it back to replace the stored rectangle. Direct
paths such as `sprite.frame.x = 2` edit the stored value. Edits do not repack
texture pages or rebuild cached animation frame lists.

Descriptors and texture metadata may be retained after Game shutdown while
their Runtime lives. `sprite.texture.valid` then reports false; the descriptor's
name and rectangles remain readable. A reference does not keep the Game or its
renderer alive.

Asset loading and texture upload finish alongside compilation. Descriptors are
published as a complete batch only after successful compilation and before
application initializers execute. Failed loading, compilation, or descriptor
construction does not publish the staged entries.

## Animations

Animation frames use the naming convention:

```text
<animation name>.<variant>.<direction>.<frame>
```

For example:

```text
res/sprites/player/idle/south.00.png
res/sprites/player/idle/south.01.png
res/sprites/player/walk/south.00.png
res/sprites/player/walk/south.01.png
```

These files can be used as follows:

```nomad
this.animation.name = "sprites.player"
this.animation.variant = "idle"
this.animation.direction = "south"
this.playAnimation "idle" 8 true false
```

Frame names are sorted alphabetically. Use consistently padded frame numbers
such as `00`, `01`, and `02` so their alphabetical order is also their playback
order.

### Animation descriptors

The root `Animation` class holds shared animation metadata. Construction is
private; the embedding host supplies descriptors. This interface does not add
a source-level loader or catalog lookup.

| Member | Type | Access |
| --- | --- | --- |
| `name` | `string` | Read/write animation name |
| `variant` | `string` | Read/write variant |
| `direction` | `string` | Read/write direction |
| `frames` | `Sprite[]` | Read/write ordered frame references |
| `frameCount` | `int` | Read-only `frames.count` |

`nameIs name variant direction` compares all three current keys. The frame list
is an ordinary `Array1<Sprite>`: aliases share element edits, and assigning
another array replaces the list without copying its sprites.

Lookup remains lazy. A successful lookup is cached; later sprite registration
or renaming does not rebuild or reorder that cached list. Editing descriptor
keys changes which later key requests match it. Editing or replacing its frames
does not restart playback or reset an entity's frame/countdown state.

At the next active entity update, an empty frame list hides the sprite and
suspends frame advancement, countdown changes, and completion notifications.
The animation stays selected. Supplying frames again resumes from the retained
state. An unfilled slot in a nonempty array selects no sprite, but still counts
as a frame.

Retained descriptors keep Sprite and Texture metadata readable after Game
shutdown while their Runtime lives. They do not keep the Game, renderer, or GPU
textures alive.

## Sprite groups and texture pages

The first directory beneath each configured sprite directory defines a logical
sprite group. In the default layout, `sprites/player` and `sprites/ui` are
separate groups. Deeper directories organize names but remain in their
first-level group.

Each group is packed independently and can span multiple texture pages. Scripts
use sprite names, not page names. Transparent-edge trimming preserves the
sprite's logical size and offset; packing does not rotate images.

## Source and compiled sprite roots

Nomad selects the loading mode independently for each configured sprite
directory:

- If the root contains `catalog.json`, Nomad loads the pre-packed texture
  pages described by that catalog and does not scan the root for source PNGs.
- Otherwise, Nomad discovers the root's PNGs recursively and packs them at
  startup.

This permits a packaged game to load its built-in sprites from
`res/sprites/catalog.json` while dynamically packing community-provided PNGs
from a separate root such as `res/mod/sprites`.

`nomad package` compiles each nonempty raw sprite root. It writes
`catalog.json` and the packed PNG pages directly into that root in the package,
then omits the individual source PNGs.

For example:

```text
res/
└── sprites/
    ├── catalog.json
    ├── sprites.player-0.png
    └── sprites.ui-0.png
```

Already compiled roots are preserved. Empty roots do not receive a catalog,
allowing raw PNGs added later to select dynamic packing. Packaged games also
permit configured roots to be absent until a mod provides them.

A malformed catalog is a resource error; Nomad does not fall back to raw PNGs.

## Configuration

Configure sprite discovery in `nomad.toml`:

```toml
[sprites]
directories = [
    "sprites",
    "mod/sprites",
]
max-texture-size = 2048
padding = 1
```

Directories are relative to `resources.directory`. Set `directories = []` to
disable automatic sprite discovery.

`max-texture-size` limits both dimensions of each physical page. `padding` is
the exact transparent distance between adjacent packed images and does not add
padding around a page's outer edge.

See the [project configuration reference](configuration.md) for all validation
rules and defaults.

## Inspect packing

Run the project-aware check from the project directory:

```console
nomad check
```

For raw roots, the report lists discovered source images and each packed
texture page. For compiled roots, it validates and reports the catalog pages.
Page details include dimensions, logical and unique sprite counts, and
occupancy. The command performs all work without opening a window or uploading
textures to the GPU.

Use `nomad check` after adding or reorganizing images to catch malformed PNG
files, duplicate names, invalid directory configuration, and images that
exceed the configured maximum texture size.
