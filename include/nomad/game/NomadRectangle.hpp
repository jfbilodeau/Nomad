// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/game/NomadPoint.hpp>

namespace nomad {

class NomadRectangle final : public StructTypeWrapper {
public:
    NomadRectangle(
        ScriptBindings& bindings,
        const Interpreter& interpreter,
        InterpreterStorage& storage
    );
    NomadRectangle(
        ScriptBindings& bindings,
        const Interpreter& interpreter,
        const InterpreterValue& value
    );

    [[nodiscard]] static TypeReference typeReference();
    [[nodiscard]] static const TypeAdapter& bind(ScriptBindings& bindings);
    [[nodiscard]] static NomadRectangle create(ScriptBindings& bindings, const Interpreter& interpreter);
    [[nodiscard]] static NomadRectangle create(
        ScriptBindings& bindings,
        const Interpreter& interpreter,
        NomadFloat x,
        NomadFloat y,
        NomadFloat width,
        NomadFloat height
    );

    [[nodiscard]] NomadFloat getX() const;
    void setX(NomadFloat value);
    [[nodiscard]] NomadFloat getY() const;
    void setY(NomadFloat value);
    [[nodiscard]] NomadFloat getWidth() const;
    void setWidth(NomadFloat value);
    [[nodiscard]] NomadFloat getHeight() const;
    void setHeight(NomadFloat value);
    [[nodiscard]] NomadFloat getLeft() const;
    [[nodiscard]] NomadFloat getTop() const;
    [[nodiscard]] NomadFloat getRight() const;
    [[nodiscard]] NomadFloat getBottom() const;
    [[nodiscard]] NomadPoint getTopLeft() const;
    [[nodiscard]] NomadPoint getSize() const;
    void move(NomadFloat deltaX, NomadFloat deltaY);

private:
    NomadRectangle(ScriptBindings& bindings, StructTypeWrapper wrapper);

    ScriptBindings* m_bindings;
};

} // namespace nomad
