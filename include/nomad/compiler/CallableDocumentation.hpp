// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/Callable.hpp>

#include <optional>

namespace nomad {

class CompilerContext;
class Tokenizer;

[[nodiscard]] std::optional<NomadString> getDeclarationDocumentation(
    const Tokenizer& source,
    NomadIndex declarationLine
);

[[nodiscard]] bool parseCallableDocumentation(
    CompilerContext& context,
    const Tokenizer& source,
    NomadIndex declarationLine,
    CallableId callableId
);

} // namespace nomad
