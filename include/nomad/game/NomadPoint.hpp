// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/modules/StructTypeWrapper.hpp>
#include <nomad/modules/TypeReference.hpp>

namespace nomad {

class ScriptBindings;

class NomadPoint final : public StructTypeWrapper {
public:
    NomadPoint(
        ScriptBindings& bindings,
        const Interpreter& interpreter,
        InterpreterStorage& storage
    );
    NomadPoint(
        ScriptBindings& bindings,
        const Interpreter& interpreter,
        const InterpreterValue& value
    );

    [[nodiscard]] static TypeReference typeReference();
    [[nodiscard]] static const TypeAdapter& bind(ScriptBindings& bindings);
    [[nodiscard]] static NomadPoint create(ScriptBindings& bindings, const Interpreter& interpreter);
    [[nodiscard]] static NomadPoint create(
        ScriptBindings& bindings,
        const Interpreter& interpreter,
        NomadFloat x,
        NomadFloat y
    );

    [[nodiscard]] NomadFloat getX() const;
    void setX(NomadFloat value);
    [[nodiscard]] NomadFloat getY() const;
    void setY(NomadFloat value);
    void move(NomadFloat deltaX, NomadFloat deltaY);

private:
    explicit NomadPoint(StructTypeWrapper wrapper);
};

} // namespace nomad
