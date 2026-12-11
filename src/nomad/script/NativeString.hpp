// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Nomad.hpp>

namespace nomad {

class Runtime;
class VirtualMachine;

[[nodiscard]] NomadInteger getStringLength(VirtualMachine& machine, const NomadString& text);
void registerLegacyStringLength(Runtime* runtime);

} // namespace nomad
