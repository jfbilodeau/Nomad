// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/NomadPoint.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/modules/ScriptBindings.hpp>

#include <nomad/script/Runtime.hpp>

#include <array>
#include <utility>

namespace nomad {

namespace {

constexpr auto xSlot = NomadIndex{0};
constexpr auto ySlot = NomadIndex{1};
constexpr auto moveSlot = NomadIndex{0};
constexpr auto defaultConstructorSlot = NomadIndex{0};
constexpr auto valueConstructorSlot = NomadIndex{1};

const BindingType& pointContract() {
    static const BindingType contract{
        NomadPoint::typeReference().name,
        BindingTypeKind::Struct,
        {{"x", "float"}, {"y", "float"}},
        {},
        {{"move", {"float", "float"}, "void"}},
        {{}, {"float", "float"}}
    };

    return contract;
}

} // namespace

NomadPoint::NomadPoint(
    ScriptBindings& bindings,
    const Interpreter& interpreter,
    InterpreterStorage& storage
):
    StructTypeWrapper(bind(bindings), interpreter, storage)
{}

NomadPoint::NomadPoint(
    ScriptBindings& bindings,
    const Interpreter& interpreter,
    const InterpreterValue& value
):
    StructTypeWrapper(bind(bindings), interpreter, value)
{}

NomadPoint::NomadPoint(StructTypeWrapper wrapper):
    StructTypeWrapper(std::move(wrapper))
{}

TypeReference NomadPoint::typeReference() {
    return {"Point"};
}

const TypeAdapter& NomadPoint::bind(ScriptBindings& bindings) {
    return bindings.getTypeAdapter(pointContract());
}

NomadPoint NomadPoint::create(ScriptBindings& bindings, const Interpreter& interpreter) {
    return NomadPoint(StructTypeWrapper::create(bind(bindings), interpreter, defaultConstructorSlot));
}

NomadPoint NomadPoint::create(
    ScriptBindings& bindings,
    const Interpreter& interpreter,
    const NomadFloat x,
    const NomadFloat y
) {
    const auto* floatType = bindings.getRuntime().getFloatType();
    const std::array arguments{
        InterpreterValue(floatType, RuntimeValue{x}),
        InterpreterValue(floatType, RuntimeValue{y})
    };

    return NomadPoint(StructTypeWrapper::create(
        bind(bindings),
        interpreter,
        valueConstructorSlot,
        arguments
    ));
}

NomadFloat NomadPoint::getX() const {
    return getFloat(xSlot);
}

void NomadPoint::setX(const NomadFloat value) {
    setFloat(xSlot, value);
}

NomadFloat NomadPoint::getY() const {
    return getFloat(ySlot);
}

void NomadPoint::setY(const NomadFloat value) {
    setFloat(ySlot, value);
}

void NomadPoint::move(const NomadFloat deltaX, const NomadFloat deltaY) {
    const auto* floatType = getAdapter().getRuntime().getFloatType();
    const std::array arguments{
        InterpreterValue(floatType, RuntimeValue{deltaX}),
        InterpreterValue(floatType, RuntimeValue{deltaY})
    };
    (void)callMethod(moveSlot, arguments);
}

} // namespace nomad
