# Nomad Naming Conventions

The following are the proposed naming conventions in Nomad:

- Primitive types such as `string`, `int`, `float`, and `bool` are lowercase.
- Type names, including classes, structs, events, and messages, use PascalCase.
- Message type names conventionally start with `On` (for example, `OnCreation` and `OnUpdate`). This is a naming convention, not a language requirement.
- Event types end with `Event` (for example, `PlayerJoinedEvent`).
- Function and variable names use camelCase (for example, `findPlayer` and `playerScore`).
- Hub names are lowercase (for example, `game` or `audio`).
- Constants use uppercase words separated by underscores (for example, `MAX_PLAYERS`).