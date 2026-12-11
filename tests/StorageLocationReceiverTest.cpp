// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/Expression.hpp>
#include <nomad/compiler/StorageLocation.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/ClassType.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptCallable.hpp>
#include <nomad/script/ScriptObject.hpp>
#include <nomad/script/StructType.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <boost/test/unit_test.hpp>

#include <array>
#include <memory>
#include <optional>
#include <stdexcept>
#include <utility>

using namespace nomad;

namespace {

class EvaluationCopyType final : public ClassType {
public:
    EvaluationCopyType(
        Runtime* runtime,
        TypeId id,
        NomadString name,
        ClassMode mode,
        EvaluationCopyType*& descriptor
    ):
        ClassType(runtime, id, std::move(name), mode)
    {
        descriptor = this;
    }

    void copyValue(const RuntimeValue* source, RuntimeValue* destination) const override {
        ClassType::copyValue(source, destination);
        ++copyCount;
        if (failCopies) {
            freeValue(destination);
            throw NomadException("Unexpected receiver copy");
        }
    }

    mutable NomadIndex copyCount = 0;
    bool failCopies = false;
};

} // namespace

BOOST_AUTO_TEST_SUITE(storage_location_receivers)

BOOST_AUTO_TEST_CASE(named_and_nested_struct_receivers_borrow_storage_without_copying_unread_fields) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    EvaluationCopyType* field = nullptr;
    const auto fieldId = runtime.registerClass<EvaluationCopyType>(
        "EvaluationCopy", ClassMode::Closed, field);
    BOOST_REQUIRE(fieldId.isValid());
    const auto leafId = runtime.registerStruct("EvaluationLeaf");
    const auto* leaf = runtime.getType(leafId).value();
    const auto numberId = runtime.getTypeManager().registerScriptStructVariable(leafId, "number", runtime.getIntegerType());
    BOOST_REQUIRE(numberId.isValid());
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(leafId, "reference", field).isValid());
    const auto rootId = runtime.registerStruct("EvaluationRoot");
    const auto* root = runtime.getType(rootId).value();
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(rootId, "prefix", runtime.getIntegerType()).isValid());
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(rootId, "leaf", leaf).isValid());
    InterpreterContext* evaluation = nullptr;
    const auto incrementId = runtime.registerNativeStructMethod(leafId, {
        .name = "increment", .parameters = {}, .returnTypeId = runtime.getIntegerType()->getId(),
        .function = [&](VirtualMachine* active) {
            auto& number = active->getStorageParameter(0, 0);
            BOOST_TEST(&number == evaluation->getVariableStorage("root").data() + 1);
            number.setIntegerValue(number.getIntegerValue() + 12);
            active->setIntegerResult(number.getIntegerValue());
        }
    });
    BOOST_REQUIRE(incrementId.isValid());
    runtime.getTypeManager().finalizeCompositeFieldLayout(rootId);
    auto compiler = runtime.createCompiler();
    auto machine = runtime.createVirtualMachine();
    const Interpreter interpreter(*machine);
    const auto stringsBefore = RuntimeValue::getLiveStringCount();
    {
        InterpreterContext context(interpreter);
        evaluation = &context;
        std::array<RuntimeValue, 3> source{
            RuntimeValue{NomadInteger{3}}, RuntimeValue{NomadInteger{17}}, RuntimeValue{NomadString{"retained"}}
        };
        context.setVariable("root", root, source);
        root->freeValue(source.data());
        context.setResult(runtime.getIntegerType(), RuntimeValue{NomadInteger{99}});
        ScriptFunction function(CallableId{}, "evaluation", "", "");
        BOOST_REQUIRE(function.registerVariable("root", root).isValid());
        CompilerContext resolution(compiler.get(), {}, CompilerMode::Interpreter, &context);
        NativeMemberExpression expression(nullptr, 1, 1, "root.leaf", "leaf",
            std::make_unique<IdentifierExpression>(nullptr, 1, 1, "root"), ArgumentList{}, false);
        BOOST_REQUIRE(expression.resolve(&resolution, &function));
        const InterpreterValue snapshot(root, context.getVariableStorage("root"));
        field->copyCount = 0;
        field->failCopies = true;
        const auto location = expression.getStorageLocation();
        BOOST_REQUIRE(location.has_value());
        const auto result = location->withReceiver(context, [&](InterpreterReceiver& receiver) {
            BOOST_TEST(receiver.callMethod(incrementId, {}).getValue().getIntegerValue() == 29);
            return receiver.getMemberValue(numberId);
        });
        BOOST_TEST(context.getVariableStorage("root")[1].getIntegerValue() == 29);
        BOOST_TEST(result.getValue().getIntegerValue() == 29);
        BOOST_TEST(snapshot.getStorage()[1].getIntegerValue() == 17);
        NativeMemberExpression read(nullptr, 1, 1, "root.leaf.number", "number",
            std::make_unique<NativeMemberExpression>(nullptr, 1, 1, "root.leaf", "leaf",
                std::make_unique<IdentifierExpression>(nullptr, 1, 1, "root"), ArgumentList{}, false),
            ArgumentList{}, false);
        BOOST_REQUIRE(read.resolve(&resolution, &function));
        BOOST_TEST(read.evaluate(context).getValue().getIntegerValue() == 29);
        BOOST_TEST(field->copyCount == 0U);
        BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 99);
        field->failCopies = false;
    }
    BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore);
}

BOOST_AUTO_TEST_CASE(temporary_struct_field_operations_release_backing_storage_and_return_independent_snapshots) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto leafId = runtime.registerStruct("EvaluationTemporaryLeaf");
    const auto* leaf = runtime.getType(leafId).value();
    const auto numberId = runtime.getTypeManager().registerScriptStructVariable(leafId, "number", runtime.getIntegerType());
    BOOST_REQUIRE(numberId.isValid());
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(leafId, "text", runtime.getStringType()).isValid());
    const auto rootId = runtime.registerStruct("EvaluationTemporaryRoot");
    const auto* root = runtime.getType(rootId).value();
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(rootId, "leaf", leaf).isValid());
    runtime.getTypeManager().finalizeCompositeFieldLayout(rootId);
    auto calls = 0;
    const auto makeId = runtime.registerNativeFunction("makeEvaluationTemporary", [&](VirtualMachine* active) {
        ++calls;
        auto* storage = &active->getStorageParameter(0, 0);
        storage[0].setIntegerValue(17);
        storage[1].setStringValue("temporary receiver");
    }, {}, root, "");
    BOOST_REQUIRE(makeId.isValid());
    auto compiler = runtime.createCompiler();
    auto machine = runtime.createVirtualMachine();
    const Interpreter interpreter(*machine);
    InterpreterContext context(interpreter);
    CompilerContext resolution(compiler.get(), {}, CompilerMode::Interpreter, &context);
    const auto stringsBefore = RuntimeValue::getLiveStringCount();
    std::optional<InterpreterValue> snapshot;
    {
        {
            NativeMemberExpression expression(nullptr, 1, 1, "temporary.leaf", "leaf",
                std::make_unique<FunctionCallExpression>(nullptr, 1, 1, "makeEvaluationTemporary"),
                ArgumentList{}, false);
            BOOST_REQUIRE(expression.resolve(&resolution, nullptr));
            const auto location = expression.getStorageLocation();
            BOOST_REQUIRE(location.has_value());
            const auto result = location->withReceiver(context, [&](InterpreterReceiver& receiver) {
                BOOST_TEST(calls == 1);
#ifdef NOMAD_DEBUG
                BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore + 1);
#endif
                snapshot = receiver.getValue();
                receiver.setMemberValue(numberId, InterpreterValue(runtime.getIntegerType(), RuntimeValue{NomadInteger{29}}));
                return receiver.getMemberValue(numberId);
            });
            BOOST_TEST(result.getValue().getIntegerValue() == 29);
        }
        BOOST_TEST(calls == 1);
#ifdef NOMAD_DEBUG
        BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore + 1);
#endif
        BOOST_TEST(snapshot->getStorage()[0].getIntegerValue() == 17);
        BOOST_TEST(snapshot->getStorage()[1].getStringValue() == "temporary receiver");
        BOOST_TEST(snapshot->getStorage()[1].getObjectValue()->getReferenceCount() == 1U);
    }
    snapshot.reset();
    BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore);
}

BOOST_AUTO_TEST_CASE(object_field_scopes_retain_the_owner_after_its_variable_is_cleared) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto leafId = runtime.registerStruct("EvaluationObjectLeaf");
    const auto* leaf = runtime.getType(leafId).value();
    const auto numberId = runtime.getTypeManager().registerScriptStructVariable(leafId, "number", runtime.getIntegerType());
    BOOST_REQUIRE(numberId.isValid());
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(leafId, "text", runtime.getStringType()).isValid());
    const auto ownerId = runtime.registerClass("EvaluationObjectOwner", ClassMode::Closed);
    const auto* owner = runtime.getType(ownerId).value()->asClassType();
    const auto leafProperty = runtime.getTypeManager().registerScriptClassVariable(ownerId, "leaf", leaf);
    BOOST_REQUIRE(leafProperty.isValid());
    runtime.getTypeManager().finalizeCompositeFieldLayout(ownerId);
    auto compiler = runtime.createCompiler();
    auto machine = runtime.createVirtualMachine();
    const Interpreter interpreter(*machine);
    const auto objectsBefore = Runtime::getObjectCount();
    const auto stringsBefore = RuntimeValue::getLiveStringCount();
    {
        InterpreterContext context(interpreter);
        RuntimeValue object;
        object.setObjectValue(new ScriptObject(owner));
        {
            std::array<RuntimeValue, 2> source{
                RuntimeValue{NomadInteger{17}}, RuntimeValue{NomadString{"object field"}}
            };
            const InterpreterValue value(leaf, source);
            leaf->freeValue(source.data());
            const auto receiver = interpreter.createObjectReceiver(*owner, object.getObjectValue());
            receiver->setMemberValue(leafProperty, value);
        }
        context.setVariable("holder", owner, object);
        object.freeObjectValue();
        const auto objectsWithOwner = Runtime::getObjectCount();
        ScriptFunction function(CallableId{}, "evaluation", "", "");
        BOOST_REQUIRE(function.registerVariable("holder", owner).isValid());
        CompilerContext resolution(compiler.get(), {}, CompilerMode::Interpreter, &context);
        NativeMemberExpression expression(nullptr, 1, 1, "holder.leaf", "leaf",
            std::make_unique<IdentifierExpression>(nullptr, 1, 1, "holder"), ArgumentList{}, false);
        BOOST_REQUIRE(expression.resolve(&resolution, &function));
        std::optional<InterpreterValue> snapshot;
        const auto location = expression.getStorageLocation();
        BOOST_REQUIRE(location.has_value());
        const auto result = location->withReceiver(context, [&](InterpreterReceiver& receiver) {
            context.clearVariableValue("holder");
            BOOST_TEST(context.getVariableType("holder") == nullptr);
            BOOST_TEST(Runtime::getObjectCount() == objectsWithOwner);
            snapshot = receiver.getValue();
            receiver.setMemberValue(numberId, InterpreterValue(runtime.getIntegerType(), RuntimeValue{NomadInteger{29}}));
            return receiver.getMemberValue(numberId);
        });
        BOOST_TEST(result.getValue().getIntegerValue() == 29);
        BOOST_TEST(snapshot->getStorage()[0].getIntegerValue() == 17);
        BOOST_TEST(snapshot->getStorage()[1].getStringValue() == "object field");
        BOOST_TEST(snapshot->getStorage()[1].getObjectValue()->getReferenceCount() == 1U);
    }
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore);
}

BOOST_AUTO_TEST_CASE(zero_sized_nested_receivers_borrow_no_slots_and_keep_their_types) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto emptyId = runtime.registerStruct("EvaluationEmpty");
    const auto* empty = runtime.getType(emptyId).value();
    const auto rootId = runtime.registerStruct("EvaluationEmptyRoot");
    const auto* root = runtime.getType(rootId).value();
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(rootId, "empty", empty).isValid());
    runtime.getTypeManager().finalizeCompositeFieldLayout(rootId);
    auto compiler = runtime.createCompiler();
    auto machine = runtime.createVirtualMachine();
    const Interpreter interpreter(*machine);
    InterpreterContext context(interpreter);
    context.setVariable("root", root, std::span<const RuntimeValue>{});
    ScriptFunction function(CallableId{}, "evaluation", "", "");
    const auto variableId = function.registerVariable("root", root);
    BOOST_REQUIRE(variableId.isValid());
    BOOST_TEST(context.getMutableVariableStorageById(variableId).data() == nullptr);
    CompilerContext resolution(compiler.get(), {}, CompilerMode::Interpreter, &context);
    NativeMemberExpression expression(nullptr, 1, 1, "root.empty", "empty",
        std::make_unique<IdentifierExpression>(nullptr, 1, 1, "root"), ArgumentList{}, false);
    BOOST_REQUIRE(expression.resolve(&resolution, &function));
    const auto location = expression.getStorageLocation();
    BOOST_REQUIRE(location.has_value());
    const auto value = location->withReceiver(context, [&](InterpreterReceiver& receiver) {
        BOOST_TEST(receiver.getType() == empty);
        return receiver.getValue();
    });
    BOOST_TEST(value.getStorage().empty());
    BOOST_CHECK_THROW(static_cast<void>(context.getMutableParameterStorage(0)), NomadBug);
    BOOST_CHECK_THROW(static_cast<void>(context.getMutableReceiverStorage()), NomadBug);
}

BOOST_AUTO_TEST_CASE(native_property_failures_release_temporary_object_receivers_and_partial_results) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto ownerId = runtime.registerClass("EvaluationFailureOwner", ClassMode::Closed);
    const auto* owner = runtime.getType(ownerId).value()->asClassType();
    const auto propertyId = runtime.registerNativeClassProperty(ownerId, {
        .valueType = runtime.getStringType(), .name = "fail",
        .getter = [](VirtualMachine*, RuntimeValue& result) {
            result.setStringValue("partial result");
            throw NomadException("Scoped property failure");
        }
    });
    BOOST_REQUIRE(propertyId.isValid());
    runtime.getTypeManager().finalizeCompositeFieldLayout(ownerId);
    const auto makeId = runtime.registerNativeFunction("makeEvaluationFailure", [owner](VirtualMachine* active) {
        active->getResult().setObjectValue(new ScriptObject(owner));
    }, {}, owner, "");
    BOOST_REQUIRE(makeId.isValid());
    auto compiler = runtime.createCompiler();
    auto machine = runtime.createVirtualMachine();
    const Interpreter interpreter(*machine);
    InterpreterContext context(interpreter);
    CompilerContext resolution(compiler.get(), {}, CompilerMode::Interpreter, &context);
    NativeMemberExpression expression(nullptr, 1, 1, "temporary.fail", "fail",
        std::make_unique<FunctionCallExpression>(nullptr, 1, 1, "makeEvaluationFailure"),
        ArgumentList{}, false);
    BOOST_REQUIRE(expression.resolve(&resolution, nullptr));
    const auto objectsBefore = Runtime::getObjectCount();
    const auto stringsBefore = RuntimeValue::getLiveStringCount();
    BOOST_CHECK_THROW(static_cast<void>(expression.evaluate(context)), NomadException);
    BOOST_TEST(!context.hasError());
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore);
}

BOOST_AUTO_TEST_SUITE_END()
