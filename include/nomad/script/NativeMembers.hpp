// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

namespace nomad {

class Runtime;

void registerBuiltInNativeMembers(Runtime* runtime);
void registerLegacyStringMembers(Runtime* runtime);

} // namespace nomad
