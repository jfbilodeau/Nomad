# Nomad Naming Conventions

The following are naming conventions in Nomad:

- Primitive types such as `string`, `int`, `float`, and `bool` are lowercase.
- Type names, including classes, structs, events, and messages, use PascalCase.
- Message types end with `Message`; event types end with `Event` (for example, `PlayerJoinedEvent` and `SpawnPlayerMessage`).
- Function and variable names use camelCase (for example, `findPlayer` and `playerScore`).
- Hub names are lowercase (for example, `game` or `audio`).
- Constants use uppercase words separated by underscores (for example, `MAX_PLAYERS`).