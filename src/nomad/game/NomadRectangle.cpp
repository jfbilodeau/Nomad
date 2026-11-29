// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/NomadRectangle.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/modules/ScriptBindings.hpp>

#include <nomad/script/Runtime.hpp>

#include <array>
#include <utility>

namespace nomad {

namespace {

constexpr auto xSlot = NomadIndex{0};
constexpr auto ySlot = NomadIndex{1};
constexpr auto widthSlot = NomadIndex{2};
constexpr auto heightSlot = NomadIndex{3};
constexpr auto leftSlot = NomadIndex{0};
constexpr auto topSlot = NomadIndex{1};
constexpr auto rightSlot = NomadIndex{2};
constexpr auto bottomSlot = NomadIndex{3};
constexpr auto topLeftSlot = NomadIndex{4};
constexpr auto sizeSlot = NomadIndex{5};
constexpr auto moveSlot = NomadIndex{0};
constexpr auto defaultConstructorSlot = NomadIndex{0};
constexpr auto valueConstructorSlot = NomadIndex{1};

const BindingType& rectangleContract() {
    static const BindingType contract{
        NomadRectangle::typeReference().name,
        BindingTypeKind::Struct,
        {{"x", "float"}, {"y", "float"}, {"width", "float"}, {"height", "float"}},
        {
            {"left", "float"},
            {"top", "float"},
            {"right", "float"},
            {"bottom", "float"},
            {"topLeft", "Point"},
            {"size", "Point"}
        },
        {{"move", {"float", "float"}, "void"}},
        {{}, {"float", "float", "float", "float"}}
    };

    return contract;
}

} // namespace

NomadRectangle::NomadRectangle(
    ScriptBindings& bindings,
    const Interpreter& interpreter,
    InterpreterStorage& storage
):
    StructTypeWrapper(bind(bindings), interpreter, storage),
    m_bindings(&bindings)
{}

NomadRectangle::NomadRectangle(
    ScriptBindings& bindings,
    const Interpreter& interpreter,
    const InterpreterValue& value
):
    StructTypeWrapper(bind(bindings), interpreter, value),
    m_bindings(&bindings)
{}

NomadRectangle::NomadRectangle(ScriptBindings& bindings, StructTypeWrapper wrapper):
    StructTypeWrapper(std::move(wrapper)),
    m_bindings(&bindings)
{}

TypeReference NomadRectangle::typeReference() {
    return {"Rectangle"};
}

const TypeAdapter& NomadRectangle::bind(ScriptBindings& bindings) {
    (void)NomadPoint::bind(bindings);

    return bindings.getTypeAdapter(rectangleContract());
}

NomadRectangle NomadRectangle::create(ScriptBindings& bindings, const Interpreter& interpreter) {
    return NomadRectangle(
        bindings,
        StructTypeWrapper::create(bind(bindings), interpreter, defaultConstructorSlot)
    );
}

NomadRectangle NomadRectangle::create(
    ScriptBindings& bindings,
    const Interpreter& interpreter,
    const NomadFloat x,
    const NomadFloat y,
    const NomadFloat width,
    const NomadFloat height
) {
    const auto* floatType = bindings.getRuntime().getFloatType();
    const std::array arguments{
        InterpreterValue(floatType, RuntimeValue{x}),
        InterpreterValue(floatType, RuntimeValue{y}),
        InterpreterValue(floatType, RuntimeValue{width}),
        InterpreterValue(floatType, RuntimeValue{height})
    };

    return NomadRectangle(
        bindings,
        StructTypeWrapper::create(
            bind(bindings),
            interpreter,
            valueConstructorSlot,
            arguments
        )
    );
}

NomadFloat NomadRectangle::getX() const {
    return getFloat(xSlot);
}

void NomadRectangle::setX(const NomadFloat value) {
    setFloat(xSlot, value);
}

NomadFloat NomadRectangle::getY() const {
    return getFloat(ySlot);
}

void NomadRectangle::setY(const NomadFloat value) {
    setFloat(ySlot, value);
}

NomadFloat NomadRectangle::getWidth() const {
    return getFloat(widthSlot);
}

void NomadRectangle::setWidth(const NomadFloat value) {
    setFloat(widthSlot, value);
}

NomadFloat NomadRectangle::getHeight() const {
    return getFloat(heightSlot);
}

void NomadRectangle::setHeight(const NomadFloat value) {
    setFloat(heightSlot, value);
}

NomadFloat NomadRectangle::getLeft() const {
    return getPropertyValue(leftSlot).getValue().getFloatValue();
}

NomadFloat NomadRectangle::getTop() const {
    return getPropertyValue(topSlot).getValue().getFloatValue();
}

NomadFloat NomadRectangle::getRight() const {
    return getPropertyValue(rightSlot).getValue().getFloatValue();
}

NomadFloat NomadRectangle::getBottom() const {
    return getPropertyValue(bottomSlot).getValue().getFloatValue();
}

NomadPoint NomadRectangle::getTopLeft() const {
    return NomadPoint(*m_bindings, getInterpreter(), getPropertyValue(topLeftSlot));
}

NomadPoint NomadRectangle::getSize() const {
    return NomadPoint(*m_bindings, getInterpreter(), getPropertyValue(sizeSlot));
}

void NomadRectangle::move(const NomadFloat deltaX, const NomadFloat deltaY) {
    const auto* floatType = getAdapter().getRuntime().getFloatType();
    const std::array arguments{
        InterpreterValue(floatType, RuntimeValue{deltaX}),
        InterpreterValue(floatType, RuntimeValue{deltaY})
    };
    (void)callMethod(moveSlot, arguments);
}

} // namespace nomad
