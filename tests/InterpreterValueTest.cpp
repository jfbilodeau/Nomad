// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/interpreter/InterpreterValue.hpp>

#include <nomad/interpreter/Interpreter.hpp>
#include <nomad/interpreter/InterpreterStorage.hpp>

#include <nomad/script/ClassType.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptObject.hpp>
#include <nomad/script/Type.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <boost/test/unit_test.hpp>

#include <array>
#include <stdexcept>
#include <type_traits>
#include <utility>

using namespace nomad;

static_assert(std::is_nothrow_move_constructible_v<InterpreterValue>);
static_assert(std::is_nothrow_move_assignable_v<InterpreterValue>);
static_assert(std::is_same_v<decltype(std::declval<InterpreterValue&>().getStorage()),
    std::span<const RuntimeValue>>);
static_assert(std::is_same_v<decltype(std::declval<InterpreterValue&>().getValue()), const RuntimeValue&>);

namespace {

class ThrowingCopyType final : public ClassType {
public:
    using ClassType::ClassType;

    void copyValue(const RuntimeValue* source, RuntimeValue* destination) const override {
        ClassType::copyValue(source, destination);
        freeValue(destination);
        throw NomadException("Interpreter value copy failed");
    }
};

} // namespace

BOOST_AUTO_TEST_SUITE(interpreter_values)

BOOST_AUTO_TEST_CASE(scalars_copy_and_move_owned_references_in_single_slot_storage) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto stringsBefore = RuntimeValue::getLiveStringCount();
    const auto objectsBefore = Runtime::getObjectCount();
    for (auto index = 0; index < 3; ++index) {
        RuntimeValue source{NomadString{"scalar"}};
        {
            InterpreterValue value(runtime.getStringType(), source);
            BOOST_REQUIRE_EQUAL(value.getStorage().size(), 1U);
            BOOST_TEST(value.getStorage().data() == &value.getValue());
            BOOST_TEST(source.getObjectValue()->getReferenceCount() == 2U);
            InterpreterValue copy(value);
            BOOST_TEST(copy.getStorage().data() != value.getStorage().data());
            BOOST_TEST(source.getObjectValue()->getReferenceCount() == 3U);
            const auto* copyAddress = copy.getStorage().data();
            InterpreterValue moved(std::move(copy));
            BOOST_TEST(moved.getStorage().data() == copyAddress);
            BOOST_TEST(copy.getType() == nullptr);
            BOOST_TEST(copy.getStorage().empty());
            BOOST_TEST(moved.getValue().getStringValue() == "scalar");
            BOOST_TEST(source.getObjectValue()->getReferenceCount() == 3U);
            value = moved;
            BOOST_TEST(source.getObjectValue()->getReferenceCount() == 3U);
            const auto* alias = &value;
            value = *alias;
            BOOST_TEST(source.getObjectValue()->getReferenceCount() == 3U);
            const auto* valueAddress = value.getStorage().data();
            moved = std::move(value);
            BOOST_TEST(moved.getStorage().data() == valueAddress);
            BOOST_TEST(value.getType() == nullptr);
            BOOST_TEST(source.getObjectValue()->getReferenceCount() == 2U);
        }
        BOOST_TEST(source.getObjectValue()->getReferenceCount() == 1U);
        source.freeObjectValue();
        BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore);
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    }
}

BOOST_AUTO_TEST_CASE(empty_and_moved_values_have_no_scalar_slot) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto emptyId = runtime.registerStruct("EmptyScalarSlot");
    runtime.getTypeManager().finalizeCompositeFieldLayout(emptyId);
    const auto* empty = runtime.getTypeByName("EmptyScalarSlot");
    InterpreterValue value(runtime.getVoidType(), RuntimeValue{});
    BOOST_TEST(value.getType()->isVoid());
    BOOST_TEST(value.getStorage().empty());
    BOOST_TEST(value.getStorage().data() == nullptr);
    BOOST_CHECK_THROW(static_cast<void>(value.getValue()), std::invalid_argument);
    value = InterpreterValue(empty, std::span<const RuntimeValue>{});
    BOOST_TEST(value.getType() == empty);
    BOOST_TEST(!value.getType()->isVoid());
    BOOST_TEST(value.getStorage().empty());
    BOOST_TEST(value.getStorage().data() == nullptr);
    BOOST_CHECK_THROW(static_cast<void>(value.getValue()), std::invalid_argument);
    value = InterpreterValue(runtime.getIntegerType(), RuntimeValue{NomadInteger{5}});
    const auto* address = value.getStorage().data();
    InterpreterValue moved(std::move(value));
    BOOST_TEST(moved.getStorage().data() == address);
    BOOST_TEST(moved.getValue().getIntegerValue() == 5);
    BOOST_TEST(value.getType() == nullptr);
    BOOST_TEST(value.getStorage().empty());
    BOOST_TEST(value.getStorage().data() == nullptr);
    BOOST_CHECK_THROW(static_cast<void>(value.getValue()), std::invalid_argument);
}

BOOST_AUTO_TEST_CASE(storage_transitions_preserve_empty_types_and_single_slot_struct_addresses) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto singleId = runtime.registerStruct("SingleSlot");
    const auto emptyId = runtime.registerStruct("EmptySlots");
    const auto* single = runtime.getTypeByName("SingleSlot");
    const auto* empty = runtime.getTypeByName("EmptySlots");
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(singleId, "text", runtime.getStringType()).isValid());
    runtime.getTypeManager().finalizeCompositeFieldLayout(singleId);
    runtime.getTypeManager().finalizeCompositeFieldLayout(emptyId);
    const auto stringsBefore = RuntimeValue::getLiveStringCount();
    const auto objectsBefore = Runtime::getObjectCount();
    for (auto index = 0; index < 3; ++index) {
        std::array<RuntimeValue, 1> source{RuntimeValue{NomadString{"field"}}};
        {
            InterpreterValue scalar(runtime.getIntegerType(), RuntimeValue{NomadInteger{7}});
            InterpreterValue aggregate(single, source);
            const auto* address = aggregate.getStorage().data();
            BOOST_CHECK_THROW(static_cast<void>(aggregate.getValue()), std::invalid_argument);
            BOOST_CHECK_THROW((InterpreterValue{single, source[0]}), std::invalid_argument);
            scalar = std::move(aggregate);
            BOOST_TEST(scalar.getType() == single);
            BOOST_TEST(scalar.getStorage().data() == address);
            BOOST_TEST(aggregate.getType() == nullptr);
            BOOST_TEST(aggregate.getStorage().empty());
            aggregate = InterpreterValue(runtime.getIntegerType(), RuntimeValue{NomadInteger{11}});
            scalar = aggregate;
            BOOST_TEST(scalar.getValue().getIntegerValue() == 11);
            BOOST_TEST(source[0].getObjectValue()->getReferenceCount() == 1U);
            InterpreterValue value(single, source);
            scalar = value;
            BOOST_TEST(scalar.getStorage().data() != value.getStorage().data());
            BOOST_TEST(scalar.getStorage()[0].getStringValue() == "field");
            scalar = InterpreterValue(empty, std::span<const RuntimeValue>{});
            BOOST_TEST(scalar.getType() == empty);
            BOOST_TEST(scalar.getStorage().empty());
            BOOST_TEST(scalar.getStorage().data() == nullptr);
            BOOST_CHECK_THROW(static_cast<void>(scalar.getValue()), std::invalid_argument);
            value = scalar;
            BOOST_TEST(source[0].getObjectValue()->getReferenceCount() == 1U);
            BOOST_TEST(value.getType() == empty);
            InterpreterValue emptyMove(std::move(value));
            BOOST_TEST(emptyMove.getType() == empty);
            BOOST_TEST(emptyMove.getStorage().empty());
            value = InterpreterValue(runtime.getVoidType(), RuntimeValue{});
            scalar = value;
            BOOST_TEST(scalar.getType()->isVoid());
            BOOST_TEST(scalar.getStorage().empty());
            BOOST_TEST(scalar.getStorage().data() == nullptr);
            scalar = InterpreterValue(single, source);
            BOOST_TEST(scalar.getStorage()[0].getStringValue() == "field");
            scalar = InterpreterValue(runtime.getBooleanType(), RuntimeValue{true});
            BOOST_TEST(scalar.getValue().getBooleanValue());
        }
        BOOST_TEST(source[0].getObjectValue()->getReferenceCount() == 1U);
        single->freeValue(source.data());
        BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore);
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    }
}

BOOST_AUTO_TEST_CASE(failed_scalar_and_array_copies_release_partial_ownership) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    const auto fieldId = manager.registerClass<ThrowingCopyType>("ThrowingCopy", ClassMode::Closed);
    const auto* field = runtime.getTypeByName("ThrowingCopy");
    BOOST_REQUIRE(fieldId.isValid());
    const auto aggregateId = runtime.registerStruct("FailingAggregateCopy");
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(aggregateId, "text", runtime.getStringType()).isValid());
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(aggregateId, "failing", field).isValid());
    runtime.getTypeManager().finalizeCompositeFieldLayout(aggregateId);
    const auto* aggregate = runtime.getTypeByName("FailingAggregateCopy");
    const auto stringsBefore = RuntimeValue::getLiveStringCount();
    const auto objectsBefore = Runtime::getObjectCount();
    for (auto index = 0; index < 3; ++index) {
        std::array<RuntimeValue, 2> source{
            RuntimeValue{NomadString{"first"}},
            RuntimeValue{NomadString{"second"}}
        };
        BOOST_CHECK_THROW((InterpreterValue{field, source[1]}), NomadException);
        BOOST_TEST(source[1].getObjectValue()->getReferenceCount() == 1U);
        BOOST_CHECK_THROW((InterpreterValue{aggregate, source}), NomadException);
        BOOST_TEST(source[0].getObjectValue()->getReferenceCount() == 1U);
        BOOST_TEST(source[1].getObjectValue()->getReferenceCount() == 1U);
        aggregate->freeValue(source.data());
        BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore);
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    }
}

BOOST_AUTO_TEST_CASE(stored_property_updates_preserve_snapshots_and_validate_the_complete_path) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto machine = runtime.createVirtualMachine();
    const auto emptyId = runtime.registerStruct("PropertyEmpty");
    const auto leafId = runtime.registerStruct("PropertyLeaf");
    const auto rootId = runtime.registerStruct("PropertyRoot");
    const auto* empty = runtime.getTypeByName("PropertyEmpty");
    const auto* leaf = runtime.getTypeByName("PropertyLeaf");
    const auto* root = runtime.getTypeByName("PropertyRoot");
    const auto numberId = runtime.getTypeManager().registerScriptStructVariable(leafId, "number", runtime.getIntegerType());
    const auto textId = runtime.getTypeManager().registerScriptStructVariable(leafId, "text", runtime.getStringType());
    const auto emptyPropertyId = runtime.getTypeManager().registerScriptStructVariable(rootId, "empty", empty);
    const auto leafPropertyId = runtime.getTypeManager().registerScriptStructVariable(rootId, "leaf", leaf);
    BOOST_REQUIRE(numberId.isValid() && textId.isValid() &&
        emptyPropertyId.isValid() && leafPropertyId.isValid());
    runtime.getTypeManager().finalizeCompositeFieldLayout(rootId);
    const auto stringsBefore = RuntimeValue::getLiveStringCount();
    {
        std::array<RuntimeValue, 2> source{
            RuntimeValue{NomadInteger{17}}, RuntimeValue{NomadString{"original"}}};
        const InterpreterValue value(root, source);
        root->freeValue(source.data());
        const InterpreterValue snapshot(value);
        const Interpreter interpreter(*machine);
        InterpreterStorage storage(root, value.getStorage());
        const auto receiverStorage = storage.getMutableStorage();
        const auto& rootType = *root->asStructType();
        const auto textPath = "leaf.text";
        RuntimeValue text{NomadString{"updated"}};
        const InterpreterValue replacement(runtime.getStringType(), text);
        text.freeObjectValue();
        interpreter.setVariable(rootType, receiverStorage, textPath, replacement);
        const InterpreterValue updatedText(root, storage.getStorage());
        BOOST_TEST(updatedText.getStorage()[1].getStringValue() == "updated");
        BOOST_TEST(value.getStorage()[1].getStringValue() == "original");
        BOOST_TEST(snapshot.getStorage()[1].getStringValue() == "original");
        const auto numberPath = "leaf.number";
        const InterpreterValue number(runtime.getIntegerType(), RuntimeValue{NomadInteger{31}});
        interpreter.setVariable(rootType, receiverStorage, numberPath, number);
        const InterpreterValue updatedNumber(root, storage.getStorage());
        BOOST_TEST(updatedNumber.getStorage()[0].getIntegerValue() == 31);
        BOOST_TEST(updatedNumber.getStorage()[1].getStringValue() == "updated");
        BOOST_TEST(updatedText.getStorage()[0].getIntegerValue() == 17);
        BOOST_TEST(snapshot.getStorage()[0].getIntegerValue() == 17);
        const InterpreterValue emptyValue(empty, std::span<const RuntimeValue>{});
        interpreter.setVariable(rootType, receiverStorage, emptyPropertyId, emptyValue);
        BOOST_TEST(storage.getStorage()[0].getIntegerValue() == 31);
        const auto leafValue = interpreter.getVariable(value, leafPropertyId);
        BOOST_TEST(leafValue.getType() == leaf);
        BOOST_TEST(leafValue.getStorage().data() != value.getStorage().data());
        BOOST_TEST(interpreter.getVariable(leafValue, numberId).getValue().getIntegerValue() == 17);
        BOOST_TEST(interpreter.getVariable(value, numberPath).getValue().getIntegerValue() == 17);
        BOOST_TEST(interpreter.getVariable(updatedNumber, textPath).getValue().getStringValue() == "updated");
        BOOST_TEST(interpreter.getVariable(value, emptyPropertyId).getStorage().data() == nullptr);
        BOOST_TEST(interpreter.getVariable(value, "empty").getType() == empty);
        interpreter.setVariable(rootType, receiverStorage, leafPropertyId, leafValue);
        const InterpreterValue replacedLeaf(root, storage.getStorage());
        BOOST_TEST(interpreter.getVariable(replacedLeaf, numberPath).getValue().getIntegerValue() == 17);
        for (const auto* path : {"", ".", ".leaf", "leaf.", "leaf..text", "missing", "leaf.missing"}) {
            BOOST_CHECK_THROW(static_cast<void>(interpreter.getVariable(value, path)), std::invalid_argument);
            BOOST_CHECK_THROW(interpreter.setVariable(rootType, receiverStorage, path, number),
                std::invalid_argument);
        }
        BOOST_CHECK_THROW(interpreter.setVariable(rootType, receiverStorage, textPath, number), std::invalid_argument);
        BOOST_CHECK_THROW(interpreter.setVariable(rootType, receiverStorage, numberId, number),
            std::invalid_argument);
        BOOST_CHECK_THROW(static_cast<void>(interpreter.getVariable(value, numberId)), std::invalid_argument);
        BOOST_CHECK_THROW(static_cast<void>(interpreter.getVariable(value, MemberVariableId::INVALID)),
            std::invalid_argument);
        BOOST_CHECK_THROW(interpreter.setVariable(rootType, receiverStorage, MemberVariableId::INVALID, number),
            std::invalid_argument);
        const auto scalarTraversal = "leaf.number.text";
        BOOST_CHECK_THROW(interpreter.setVariable(rootType, receiverStorage, scalarTraversal, replacement),
            std::invalid_argument);
        BOOST_CHECK_THROW(static_cast<void>(interpreter.getVariable(value, scalarTraversal)), std::invalid_argument);
        BOOST_TEST(value.getStorage()[0].getIntegerValue() == 17);
    }
    BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore);
}

BOOST_AUTO_TEST_CASE(updated_storage_snapshots_outlive_the_interpreter_and_inputs) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto ownerId = runtime.registerClass("ValueOwner", ClassMode::Closed);
    runtime.getTypeManager().finalizeCompositeFieldLayout(ownerId);
    const auto* owner = runtime.getTypeByName("ValueOwner")->asClassType();
    const auto rootId = runtime.registerStruct("ReturnedValue");
    const auto* root = runtime.getTypeByName("ReturnedValue");
    const auto numberId = runtime.getTypeManager().registerScriptStructVariable(rootId, "number", runtime.getIntegerType());
    BOOST_REQUIRE(numberId.isValid());
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(rootId, "text", runtime.getStringType()).isValid());
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(rootId, "owner", owner).isValid());
    runtime.getTypeManager().finalizeCompositeFieldLayout(rootId);
    const auto stringsBefore = RuntimeValue::getLiveStringCount();
    const auto objectsBefore = Runtime::getObjectCount();
    for (auto index = 0; index < 3; ++index) {
        {
            const auto result = [&] {
                auto machine = runtime.createVirtualMachine();
                const Interpreter interpreter(*machine);
                std::array<RuntimeValue, 3> source{
                    RuntimeValue{NomadInteger{17}}, RuntimeValue{NomadString{"retained"}}, RuntimeValue{}};
                source[2].setObjectValue(new ScriptObject(owner));
                const InterpreterValue initial(root, source);
                root->freeValue(source.data());
                const InterpreterValue number(runtime.getIntegerType(), RuntimeValue{NomadInteger{31}});
                InterpreterStorage storage(root, initial.getStorage());
                interpreter.setVariable(*root->asStructType(), storage.getMutableStorage(), numberId, number);

                return InterpreterValue(root, storage.getStorage());
            }();
            BOOST_TEST(result.getStorage()[0].getIntegerValue() == 31);
            BOOST_TEST(result.getStorage()[1].getStringValue() == "retained");
            BOOST_TEST(result.getStorage()[1].getObjectValue()->getReferenceCount() == 1U);
            BOOST_TEST(result.getStorage()[2].getObjectValue()->getReferenceCount() == 1U);
            const InterpreterValue copy(result);
            BOOST_TEST(copy.getStorage().data() != result.getStorage().data());
            BOOST_TEST(copy.getStorage()[2].getObjectValue() == result.getStorage()[2].getObjectValue());
        }
        BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore);
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    }
}

BOOST_AUTO_TEST_CASE(property_reads_outlive_their_struct_and_preserve_reference_semantics) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto machine = runtime.createVirtualMachine();
    const auto ownerId = runtime.registerClass("ReadValueOwner", ClassMode::Closed);
    runtime.getTypeManager().finalizeCompositeFieldLayout(ownerId);
    const auto* owner = runtime.getTypeByName("ReadValueOwner")->asClassType();
    const auto leafId = runtime.registerStruct("ReadValueLeaf");
    const auto rootId = runtime.registerStruct("ReadValueRoot");
    const auto* leaf = runtime.getTypeByName("ReadValueLeaf");
    const auto* root = runtime.getTypeByName("ReadValueRoot");
    const auto textId = runtime.getTypeManager().registerScriptStructVariable(leafId, "text", runtime.getStringType());
    const auto ownerPropertyId = runtime.getTypeManager().registerScriptStructVariable(leafId, "owner", owner);
    const auto leafPropertyId = runtime.getTypeManager().registerScriptStructVariable(rootId, "leaf", leaf);
    BOOST_REQUIRE(textId.isValid() && ownerPropertyId.isValid() && leafPropertyId.isValid());
    runtime.getTypeManager().finalizeCompositeFieldLayout(rootId);
    const auto stringsBefore = RuntimeValue::getLiveStringCount();
    const auto objectsBefore = Runtime::getObjectCount();
    for (auto index = 0; index < 3; ++index) {
        {
            const auto leafValue = [&] {
                std::array<RuntimeValue, 2> source{RuntimeValue{NomadString{"field snapshot"}}, RuntimeValue{}};
                source[1].setObjectValue(new ScriptObject(owner));
                const InterpreterValue value(root, source);
                root->freeValue(source.data());
                return Interpreter{*machine}.getVariable(value, "leaf");
            }();
            const auto text = Interpreter{*machine}.getVariable(leafValue, textId);
            const auto object = Interpreter{*machine}.getVariable(leafValue, "owner");
            BOOST_TEST(text.getValue().getStringValue() == "field snapshot");
            BOOST_TEST(object.getValue().getObjectValue() == leafValue.getStorage()[1].getObjectValue());
            BOOST_TEST(text.getValue().getObjectValue()->getReferenceCount() == 2U);
            BOOST_TEST(object.getValue().getObjectValue()->getReferenceCount() == 2U);
            BOOST_CHECK_THROW(static_cast<void>(Interpreter{*machine}.getVariable(leafValue, "owner.number")),
                std::invalid_argument);
        }
        BOOST_TEST(RuntimeValue::getLiveStringCount() == stringsBefore);
        BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    }
}

BOOST_AUTO_TEST_CASE(empty_root_property_operations_preserve_types_without_slot_pointers) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto machine = runtime.createVirtualMachine();
    const auto emptyId = runtime.registerStruct("EmptyPropertyValue");
    const auto rootId = runtime.registerStruct("EmptyPropertyRoot");
    const auto* empty = runtime.getTypeByName("EmptyPropertyValue");
    const auto* root = runtime.getTypeByName("EmptyPropertyRoot");
    const auto propertyId = runtime.getTypeManager().registerScriptStructVariable(rootId, "empty", empty);
    BOOST_REQUIRE(propertyId.isValid());
    runtime.getTypeManager().finalizeCompositeFieldLayout(rootId);
    const InterpreterValue value(root, std::span<const RuntimeValue>{});
    const InterpreterValue emptyValue(empty, std::span<const RuntimeValue>{});
    const Interpreter interpreter(*machine);
    const auto byId = interpreter.getVariable(value, propertyId);
    const auto byName = interpreter.getVariable(value, "empty");
    BOOST_TEST(byId.getType() == empty);
    BOOST_TEST(byName.getType() == empty);
    BOOST_TEST(byId.getStorage().data() == nullptr);
    BOOST_TEST(byName.getStorage().data() == nullptr);
    interpreter.setVariable(*root->asStructType(), {}, propertyId, emptyValue);
    interpreter.setVariable(*root->asStructType(), {}, "empty", emptyValue);
    BOOST_TEST(value.getType() == root);
    BOOST_TEST(value.getStorage().data() == nullptr);
}

BOOST_AUTO_TEST_CASE(context_property_selectors_update_bindings_without_overwriting_results) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto leafId = runtime.registerStruct("ContextPropertyLeaf");
    const auto rootId = runtime.registerStruct("ContextPropertyRoot");
    const auto* leaf = runtime.getTypeByName("ContextPropertyLeaf");
    const auto* root = runtime.getTypeByName("ContextPropertyRoot");
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(leafId, "number", runtime.getIntegerType()).isValid());
    const auto leafPropertyId = runtime.getTypeManager().registerScriptStructVariable(rootId, "leaf", leaf);
    BOOST_REQUIRE(leafPropertyId.isValid());
    runtime.getTypeManager().finalizeCompositeFieldLayout(rootId);
    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);
    const std::array<RuntimeValue, 1> source{RuntimeValue{NomadInteger{17}}};
    context.setVariable("root", root, source);
    context.setResult(runtime.getIntegerType(), RuntimeValue{NomadInteger{99}});
    const InterpreterValue number(runtime.getIntegerType(), RuntimeValue{NomadInteger{31}});
    context.setVariableProperty("root", "leaf.number", number);
    BOOST_TEST(context.getVariableStorage("root")[0].getIntegerValue() == 31);
    const InterpreterValue leafValue(leaf, source);
    context.setVariableProperty("root", leafPropertyId, leafValue);
    BOOST_TEST(context.getVariableStorage("root")[0].getIntegerValue() == 17);
    BOOST_CHECK_THROW(context.setVariableProperty("root", MemberVariableId::INVALID, number), std::invalid_argument);
    BOOST_CHECK_THROW(context.setVariableProperty("root", "leaf..number", number), std::invalid_argument);
    BOOST_CHECK_THROW(context.setVariableProperty("missing", "leaf.number", number), std::invalid_argument);
    BOOST_CHECK_THROW(context.setReceiverProperty(leafPropertyId, leafValue), NomadBug);
    BOOST_CHECK_THROW(context.setReceiverProperty("leaf", leafValue), NomadBug);
    BOOST_TEST(context.getVariableStorage("root")[0].getIntegerValue() == 17);
    BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 99);
}

BOOST_AUTO_TEST_SUITE_END()
