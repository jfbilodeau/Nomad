// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/Callable.hpp>

namespace nomad {

class CompilerContext;
class Tokenizer;

[[nodiscard]] bool parseCallableDocumentation(
    CompilerContext& context,
    const Tokenizer& source,
    NomadIndex declarationLine,
    CallableId callableId
);

} // namespace nomad
