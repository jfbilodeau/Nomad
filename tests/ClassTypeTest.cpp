// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/Compiler.hpp>

#include <nomad/script/BaseTypes.hpp>
#include <nomad/script/CompositeType.hpp>
#include <nomad/script/NativeCallable.hpp>
#include <nomad/script/NativeProperty.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/ScriptObject.hpp>

#include <boost/test/unit_test.hpp>

#include <array>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using namespace nomad;

static_assert(!std::is_convertible_v<NomadId, MemberVariableId>);
static_assert(!std::is_convertible_v<MemberVariableId, NomadId>);
static_assert(!std::is_convertible_v<MemberVariableId, CallableId>);
static_assert(!std::is_copy_constructible_v<Property>);
static_assert(std::is_abstract_v<CompositeType>);
static_assert(noexcept(std::declval<const CompositeType&>().getLayoutSize()));
static_assert(noexcept(std::declval<const CompositeType&>().getFieldLayouts()));
static_assert(noexcept(std::declval<const CompositeType&>().isFieldLayoutFinalized()));
static_assert(!noexcept(std::declval<const CompositeType&>().getFieldStorageSize()));
static_assert(std::is_base_of_v<Type, CompositeType>);
static_assert(std::is_base_of_v<CompositeType, ClassType>);
static_assert(!std::is_invocable_v<decltype(&CompositeType::finalizeFieldLayout), const CompositeType&>);
static_assert(std::is_invocable_v<decltype(&TypeManager::finalizeCompositeFieldLayout), TypeManager&, TypeId>);
static_assert(!std::is_invocable_v<decltype(&TypeManager::finalizeCompositeFieldLayout), const TypeManager&, TypeId>);
static_assert(!std::is_invocable_v<decltype(&TypeManager::finalizeCompositeFieldLayout), TypeManager&, NomadId>);
static_assert(!std::is_default_constructible_v<IntegerType>);
static_assert(!std::is_constructible_v<ClassType, NomadString, ClassMode>);
static_assert(!std::is_constructible_v<ClassType, Runtime*, NomadString>);
static_assert(!std::is_constructible_v<ClassType, Runtime*, NomadString, bool>);
static_assert(!std::is_constructible_v<ClassType, Runtime*, NomadString, ClassMode>);
static_assert(std::is_constructible_v<ClassType, Runtime*, TypeId, NomadString, ClassMode>);
static_assert(static_cast<int>(ClassMode::Opened) == 1);
static_assert(static_cast<int>(ClassMode::Closed) == 2);

namespace {

class FieldLayoutTestType final : public ClassType {
public:
    FieldLayoutTestType(
        Runtime* runtime,
        const TypeId id,
        NomadString name,
        const ClassMode mode,
        FieldLayoutTestType*& descriptor,
        const std::optional<NomadIndex> size
    ):
        ClassType(runtime, id, std::move(name), mode),
        m_size(size)
    {
        descriptor = this;
    }

    [[nodiscard]] NomadIndex getSize() const override {
        ++m_sizeQueryCount;
        if (!m_size.has_value()) {
            throw NomadException("Test field size is unresolved");
        }
        return *m_size;
    }

    void setSize(const NomadIndex size) {
        m_size = size;
    }

    [[nodiscard]] NomadIndex getSizeQueryCount() const {
        return m_sizeQueryCount;
    }

private:
    std::optional<NomadIndex> m_size;
    mutable NomadIndex m_sizeQueryCount = 0;
};

class InlineLayoutTestType final : public ClassType {
public:
    InlineLayoutTestType(
        Runtime* runtime,
        const TypeId id,
        NomadString name,
        const ClassMode mode,
        InlineLayoutTestType*& descriptor
    ):
        ClassType(runtime, id, std::move(name), mode)
    {
        descriptor = this;
    }

    [[nodiscard]] TypeStorage getStorage() const override {
        return TypeStorage::Struct;
    }

    [[nodiscard]] NomadIndex getSize() const override {
        if (!isFieldLayoutFinalized()) {
            throw NomadException("Test inline field layout is unresolved");
        }
        return getFieldStorageSize();
    }
};

const ClassType* createTestType(Runtime& runtime, const NomadString& name, const ClassMode mode) {
    const auto id = runtime.registerClass(name, mode);
    BOOST_REQUIRE(id.isValid());
    const auto type = runtime.getType(id);
    BOOST_REQUIRE(type.has_value());
    return static_cast<const ClassType*>(*type);
}

} // namespace

BOOST_AUTO_TEST_SUITE(class_type)

BOOST_AUTO_TEST_CASE(runtime_finalization_rejects_invalid_and_non_composite_type_ids) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* owner = createTestType(runtime, "Fields", ClassMode::Closed);
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "value", runtime.getIntegerType()).isValid());
    const auto enumId = runtime.createEnum("State", {{"Ready", 1}});
    BOOST_REQUIRE(enumId.isValid());
    for (const auto id : {TypeId::INVALID, TypeId{-2}, TypeId{NOMAD_ID_MAX},
        runtime.getVoidType()->getId(), runtime.getIntegerType()->getId(), enumId}) {
        BOOST_CHECK_THROW(runtime.getTypeManager().finalizeCompositeFieldLayout(id), NomadException);
        BOOST_TEST(!owner->isFieldLayoutFinalized());
    }
    runtime.getTypeManager().finalizeCompositeFieldLayout(owner->getId());
    BOOST_TEST(owner->isFieldLayoutFinalized());
    BOOST_TEST(owner->getFieldStorageSize() == 1U);
}

BOOST_AUTO_TEST_CASE(explicit_finalization_freezes_stored_fields_but_not_values_or_native_members) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* owner = createTestType(runtime, "Fields", ClassMode::Opened);
    const auto first = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "first", runtime.getFloatType());
    const auto second = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "second", runtime.getStringType());
    BOOST_REQUIRE(first.isValid());
    BOOST_REQUIRE(second.isValid());
    BOOST_TEST(!owner->isFieldLayoutFinalized());
    BOOST_TEST(owner->getFieldStorageSize() == 2U);
    BOOST_TEST(!owner->isFieldLayoutFinalized());

    runtime.getTypeManager().finalizeCompositeFieldLayout(owner->getId());
    BOOST_TEST(owner->isFieldLayoutFinalized());
    BOOST_TEST(owner->getFieldStorageSize() == 2U);
    BOOST_TEST(owner->getFieldOffset(first) == 0U);
    BOOST_TEST(owner->getFieldOffset(second) == 1U);
    BOOST_TEST(owner->getSize() == 1U);
    const auto fields = owner->getFieldLayouts();
    BOOST_REQUIRE(fields.size() == 2U);
    BOOST_TEST(fields[0].type == runtime.getFloatType());
    BOOST_TEST(fields[0].offset == 0U);
    BOOST_TEST(fields[0].size == 1U);
    BOOST_TEST(fields[1].type == runtime.getStringType());
    BOOST_TEST(fields[1].offset == 1U);
    BOOST_TEST(fields[1].size == 1U);
    runtime.getTypeManager().finalizeCompositeFieldLayout(owner->getId());
    BOOST_TEST(runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "first", runtime.getFloatType()) == first);
    BOOST_TEST(runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "extra", runtime.getIntegerType()).isInvalid());
    BOOST_TEST(owner->getVariable("extra") == nullptr);
    BOOST_TEST(owner->getVariableCount() == 2U);
    runtime.setVariableHasExplicitInitializer(first, true);
    BOOST_TEST(owner->getVariable(first)->hasExplicitInitializer());
    ScriptObject object(owner);
    object.setField(owner->getFieldIndex(first), RuntimeValue(NomadFloat{3.5}));
    BOOST_TEST(object.getField(owner->getFieldIndex(first)).getFloatValue() == 3.5);
    object.setField(owner->getFieldIndex(first), RuntimeValue(NomadFloat{7.0}));
    BOOST_TEST(object.getField(owner->getFieldIndex(first)).getFloatValue() == 7.0);

    auto callbackCalls = 0;
    const auto native = runtime.registerNativeClassProperty(owner->getId(), {
        .valueType = runtime.getIntegerType(),
        .name = "native",
        .getter = [&](VirtualMachine*, RuntimeValue&) { ++callbackCalls; }
    });
    const auto method = runtime.registerNativeClassMethod(owner->getId(), {
        .name = "update",
        .parameters = {},
        .returnTypeId = runtime.getVoidType()->getId(),
        .function = [&](VirtualMachine*) { ++callbackCalls; },
        .documentation = ""
    });
    const auto constructor = runtime.registerNativeClassConstructor(owner->getId(), {
        .parameters = {},
        .function = [&](VirtualMachine*) { ++callbackCalls; },
        .documentation = ""
    });
    BOOST_REQUIRE(native.isValid());
    BOOST_REQUIRE(method.isValid());
    BOOST_REQUIRE(constructor.isValid());
    BOOST_TEST(owner->isFieldLayoutFinalized());
    BOOST_TEST(owner->getVariableCount() == 2U);
    BOOST_TEST(owner->getPropertyCount() == 1U);
    BOOST_TEST(owner->getLayoutSize() == 2U);
    BOOST_TEST(owner->getFieldLayouts().size() == fields.size());
    BOOST_TEST(owner->getFieldLayouts().data() == fields.data());
    BOOST_TEST(owner->getFieldStorageSize() == 2U);
    BOOST_TEST(owner->getFieldIndex(second) == 1U);
    BOOST_TEST(owner->getFieldOffset(second) == 1U);
    BOOST_TEST(callbackCalls == 0);
}

BOOST_AUTO_TEST_CASE(finalization_distinguishes_empty_inline_layouts_from_unresolved_layouts) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    InlineLayoutTestType* empty = nullptr;
    BOOST_REQUIRE(runtime.registerClass<InlineLayoutTestType>(
        "EmptyInline", ClassMode::Closed, empty
    ).isValid());
    const auto* owner = createTestType(runtime, "Fields", ClassMode::Closed);
    const auto first = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "first", empty);
    const auto number = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "number", runtime.getIntegerType());
    const auto middle = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "middle", empty);
    const auto last = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "last", empty);
    BOOST_REQUIRE(first.isValid());
    BOOST_REQUIRE(number.isValid());
    BOOST_REQUIRE(middle.isValid());
    BOOST_REQUIRE(last.isValid());
    BOOST_TEST(!empty->isFieldLayoutFinalized());
    BOOST_CHECK_THROW((void)empty->getSize(), NomadException);
    BOOST_CHECK_THROW((void)owner->getFieldStorageSize(), NomadException);

    runtime.getTypeManager().finalizeCompositeFieldLayout(owner->getId());
    BOOST_TEST(owner->isFieldLayoutFinalized());
    BOOST_TEST(empty->isFieldLayoutFinalized());
    BOOST_TEST(!empty->isVoid());
    BOOST_TEST(empty->getSize() == 0U);
    BOOST_TEST(owner->getFieldStorageSize() == 1U);
    BOOST_TEST(owner->getFieldOffset(first) == 0U);
    BOOST_TEST(owner->getFieldOffset(number) == 0U);
    BOOST_TEST(owner->getFieldOffset(middle) == 1U);
    BOOST_TEST(owner->getFieldOffset(last) == 1U);
    BOOST_TEST(owner->getFieldIndex(last) == 3U);
    runtime.getTypeManager().finalizeCompositeFieldLayout(empty->getId());
    BOOST_TEST(empty->getSize() == 0U);
}

BOOST_AUTO_TEST_CASE(finalization_resolves_nested_inline_dependencies_before_containing_layouts) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    InlineLayoutTestType* point = nullptr;
    InlineLayoutTestType* pair = nullptr;
    BOOST_REQUIRE(runtime.registerClass<InlineLayoutTestType>(
        "PointInline", ClassMode::Closed, point
    ).isValid());
    BOOST_REQUIRE(runtime.registerClass<InlineLayoutTestType>(
        "PairInline", ClassMode::Closed, pair
    ).isValid());
    for (const auto* name : {"x", "y", "z"}) {
        BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(point->getId(), name, runtime.getFloatType()).isValid());
    }
    const auto origin = runtime.getTypeManager().registerScriptClassVariable(pair->getId(), "origin", point);
    const auto destination = runtime.getTypeManager().registerScriptClassVariable(pair->getId(), "destination", point);
    const auto label = runtime.getTypeManager().registerScriptClassVariable(pair->getId(), "label", runtime.getStringType());
    const auto* owner = createTestType(runtime, "Player", ClassMode::Closed);
    const auto name = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "name", runtime.getStringType());
    const auto location = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "location", pair);
    BOOST_REQUIRE(origin.isValid());
    BOOST_REQUIRE(destination.isValid());
    BOOST_REQUIRE(label.isValid());
    BOOST_REQUIRE(name.isValid());
    BOOST_REQUIRE(location.isValid());

    runtime.getTypeManager().finalizeCompositeFieldLayout(owner->getId());
    BOOST_TEST(point->isFieldLayoutFinalized());
    BOOST_TEST(pair->isFieldLayoutFinalized());
    BOOST_TEST(point->getSize() == 3U);
    BOOST_TEST(pair->getSize() == 7U);
    BOOST_TEST(pair->getFieldOffset(origin) == 0U);
    BOOST_TEST(pair->getFieldOffset(destination) == 3U);
    BOOST_TEST(pair->getFieldOffset(label) == 6U);
    BOOST_TEST(owner->getFieldOffset(location) == 1U);
    BOOST_TEST(owner->getFieldStorageSize() == 8U);
    BOOST_TEST(owner->getSize() == 1U);
    BOOST_TEST(runtime.getTypeManager().registerScriptClassVariable(point->getId(), "extra", runtime.getIntegerType()).isInvalid());
    runtime.getTypeManager().finalizeCompositeFieldLayout(owner->getId());
    BOOST_TEST(owner->getFieldStorageSize() == 8U);
}

BOOST_AUTO_TEST_CASE(finalization_rejects_direct_and_indirect_inline_cycles_without_committing_failed_layouts) {
    for (const auto indirect : {false, true}) {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        InlineLayoutTestType* first = nullptr;
        InlineLayoutTestType* second = nullptr;
        BOOST_REQUIRE(runtime.registerClass<InlineLayoutTestType>(
            "FirstInline", ClassMode::Closed, first
        ).isValid());
        BOOST_REQUIRE(runtime.registerClass<InlineLayoutTestType>(
            "SecondInline", ClassMode::Closed, second
        ).isValid());
        BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(first->getId(), "number", runtime.getIntegerType()).isValid());
        BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(first->getId(), "next", indirect ? second : first).isValid());
        if (indirect) {
            BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(second->getId(), "next", first).isValid());
        }
        BOOST_CHECK_EXCEPTION(runtime.getTypeManager().finalizeCompositeFieldLayout(first->getId()), NomadException, [](const NomadException& error) {
            const auto message = std::string(error.what());
            return message.find("cycle") != std::string::npos && message.find("FirstInline") != std::string::npos;
        });
        BOOST_TEST(!first->isFieldLayoutFinalized());
        BOOST_TEST(!second->isFieldLayoutFinalized());
        BOOST_CHECK_THROW((void)first->getSize(), NomadException);
        BOOST_CHECK_THROW(runtime.getTypeManager().finalizeCompositeFieldLayout(first->getId()), NomadException);
        BOOST_TEST(!first->isFieldLayoutFinalized());
        BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(first->getId(), "extra", runtime.getIntegerType()).isValid());
    }
}

BOOST_AUTO_TEST_CASE(class_references_and_native_properties_do_not_create_inline_dependencies) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    InlineLayoutTestType* point = nullptr;
    InlineLayoutTestType* nativeOnly = nullptr;
    BOOST_REQUIRE(runtime.registerClass<InlineLayoutTestType>(
        "PointInline", ClassMode::Closed, point
    ).isValid());
    BOOST_REQUIRE(runtime.registerClass<InlineLayoutTestType>(
        "NativeInline", ClassMode::Closed, nativeOnly
    ).isValid());
    const auto* owner = createTestType(runtime, "Player", ClassMode::Closed);
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "location", point).isValid());
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(point->getId(), "player", owner).isValid());
    auto getterCalls = 0;
    BOOST_REQUIRE(runtime.registerNativeClassProperty(point->getId(), {
        .valueType = nativeOnly,
        .name = "native",
        .getter = [&](VirtualMachine*, RuntimeValue&) { ++getterCalls; }
    }).isValid());

    runtime.getTypeManager().finalizeCompositeFieldLayout(owner->getId());
    BOOST_TEST(owner->isFieldLayoutFinalized());
    BOOST_TEST(point->isFieldLayoutFinalized());
    BOOST_TEST(point->getSize() == 1U);
    BOOST_TEST(owner->getFieldStorageSize() == 1U);
    BOOST_TEST(!nativeOnly->isFieldLayoutFinalized());
    BOOST_TEST(getterCalls == 0);

    InlineLayoutTestType* referenceOnly = nullptr;
    BOOST_REQUIRE(runtime.registerClass<InlineLayoutTestType>(
        "ReferenceInline", ClassMode::Closed, referenceOnly
    ).isValid());
    const auto* referencedClass = createTestType(runtime, "Referenced", ClassMode::Closed);
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(referenceOnly->getId(), "reference", referencedClass).isValid());
    runtime.getTypeManager().finalizeCompositeFieldLayout(referenceOnly->getId());
    BOOST_TEST(referenceOnly->getSize() == 1U);
    BOOST_TEST(!referencedClass->isFieldLayoutFinalized());
}

BOOST_AUTO_TEST_CASE(finalization_can_retry_unresolved_sizes_without_rolling_back_completed_dependencies) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    InlineLayoutTestType* empty = nullptr;
    FieldLayoutTestType* pending = nullptr;
    BOOST_REQUIRE(runtime.registerClass<InlineLayoutTestType>(
        "EmptyInline", ClassMode::Closed, empty
    ).isValid());
    BOOST_REQUIRE(runtime.registerClass<FieldLayoutTestType>(
        "PendingWidth", ClassMode::Closed, pending, std::nullopt
    ).isValid());
    const auto* owner = createTestType(runtime, "Fields", ClassMode::Closed);
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "empty", empty).isValid());
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "pending", pending).isValid());
    BOOST_CHECK_THROW(runtime.getTypeManager().finalizeCompositeFieldLayout(owner->getId()), NomadException);
    BOOST_TEST(!owner->isFieldLayoutFinalized());
    BOOST_TEST(empty->isFieldLayoutFinalized());
    BOOST_TEST(empty->getSize() == 0U);
    BOOST_TEST(pending->getSizeQueryCount() == 1U);
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "extra", runtime.getIntegerType()).isValid());

    pending->setSize(3);
    runtime.getTypeManager().finalizeCompositeFieldLayout(owner->getId());
    BOOST_TEST(owner->isFieldLayoutFinalized());
    BOOST_TEST(owner->getFieldStorageSize() == 4U);
    BOOST_TEST(pending->getSizeQueryCount() == 2U);
    const auto fields = owner->getFieldLayouts();
    BOOST_REQUIRE(fields.size() == 3U);
    BOOST_TEST(fields[0].type == empty);
    BOOST_TEST(fields[0].offset == 0U);
    BOOST_TEST(fields[0].size == 0U);
    BOOST_TEST(fields[1].type == pending);
    BOOST_TEST(fields[1].offset == 0U);
    BOOST_TEST(fields[1].size == 3U);
    BOOST_TEST(fields[2].type == runtime.getIntegerType());
    BOOST_TEST(fields[2].offset == 3U);
    BOOST_TEST(fields[2].size == 1U);
    BOOST_TEST(owner->getLayoutSize() == 4U);
    BOOST_TEST(pending->getSizeQueryCount() == 2U);
    runtime.getTypeManager().finalizeCompositeFieldLayout(owner->getId());
    BOOST_TEST(owner->getFieldStorageSize() == 4U);
    BOOST_TEST(owner->getFieldLayouts().data() == fields.data());
    BOOST_TEST(pending->getSizeQueryCount() == 2U);
}

BOOST_AUTO_TEST_CASE(finalization_checks_overflow_without_rejecting_maximum_offsets) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto maximumSize = std::numeric_limits<NomadIndex>::max();
    FieldLayoutTestType* maximum = nullptr;
    InlineLayoutTestType* empty = nullptr;
    BOOST_REQUIRE(runtime.registerClass<FieldLayoutTestType>(
        "MaximumWidth", ClassMode::Closed, maximum, maximumSize
    ).isValid());
    BOOST_REQUIRE(runtime.registerClass<InlineLayoutTestType>(
        "EmptyInline", ClassMode::Closed, empty
    ).isValid());
    const auto* owner = createTestType(runtime, "Fields", ClassMode::Closed);
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "maximum", maximum).isValid());
    const auto emptyField = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "empty", empty);
    BOOST_REQUIRE(emptyField.isValid());
    runtime.getTypeManager().finalizeCompositeFieldLayout(owner->getId());
    BOOST_TEST(owner->isFieldLayoutFinalized());
    BOOST_TEST(owner->getFieldStorageSize() == maximumSize);
    BOOST_TEST(owner->getFieldOffset(emptyField) == maximumSize);

    const auto* overflow = createTestType(runtime, "Overflow", ClassMode::Closed);
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(overflow->getId(), "maximum", maximum).isValid());
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(overflow->getId(), "extra", runtime.getIntegerType()).isValid());
    BOOST_CHECK_THROW(runtime.getTypeManager().finalizeCompositeFieldLayout(overflow->getId()), NomadException);
    BOOST_TEST(!overflow->isFieldLayoutFinalized());
    BOOST_CHECK_THROW(runtime.getTypeManager().finalizeCompositeFieldLayout(overflow->getId()), NomadException);
    BOOST_TEST(!overflow->isFieldLayoutFinalized());
}

BOOST_AUTO_TEST_CASE(composite_and_class_views_share_member_ownership_and_layout) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    FieldLayoutTestType* owner = nullptr;
    BOOST_REQUIRE(runtime.registerClass<FieldLayoutTestType>(
        "Fields", ClassMode::Closed, owner, NomadIndex{1}
    ).isValid());
    CompositeType* composite = owner;
    BOOST_TEST(composite->asCompositeType() == composite);
    BOOST_TEST(composite->asClassType() == owner);
    BOOST_TEST(composite->getRuntime() == &runtime);
    BOOST_TEST(composite->getId() == owner->getId());
    BOOST_TEST(composite->getTypeName() == "Fields");
    BOOST_TEST(composite->getInitializerName() == "$init");
    BOOST_TEST(!composite->isOpen());
    BOOST_TEST(composite->getVariableCount() == 0U);
    BOOST_TEST(composite->getFieldStorageSize() == 0U);
    BOOST_TEST(composite->getMethods().empty());
    BOOST_TEST(composite->getConstructors().empty());
    BOOST_TEST((composite->getStorage() == TypeStorage::Object));
    BOOST_TEST(composite->getSize() == 1U);
    BOOST_TEST(composite->needsFree());
    std::vector<Instruction> instructions;
    Compiler compiler(&runtime, instructions);
    const auto firstInstruction = compiler.getOpCodeSize();
    composite->emitInitResult(compiler);
    composite->emitFreeResult(compiler);
    BOOST_REQUIRE(instructions.size() == firstInstruction + 2);
    BOOST_TEST(instructions[firstInstruction].fn ==
        runtime.getInstructionFn(runtime.getInstructionId(OpCodes::op_object_init_r)));
    BOOST_TEST(instructions[firstInstruction + 1].fn ==
        runtime.getInstructionFn(runtime.getInstructionId(OpCodes::op_object_free_r)));

    const auto stored = runtime.getTypeManager().registerVariable(composite,
        std::make_unique<Variable>(runtime.getTypeManager().getNextMemberVariableId(), composite, "stored", runtime.getStringType()));
    BOOST_REQUIRE(stored.isValid());
    auto callbackCalls = 0;
    const auto native = runtime.registerNativeClassProperty(owner->getId(), {
        .valueType = runtime.getIntegerType(),
        .name = "native",
        .getter = [&](VirtualMachine*, RuntimeValue&) { ++callbackCalls; }
    });
    const auto method = runtime.registerNativeClassMethod(owner->getId(), {
        .name = "update",
        .parameters = {},
        .returnTypeId = runtime.getVoidType()->getId(),
        .function = [&](VirtualMachine*) { ++callbackCalls; },
        .documentation = ""
    });
    const auto constructor = runtime.registerNativeClassConstructor(owner->getId(), {
        .parameters = {},
        .function = [&](VirtualMachine*) { ++callbackCalls; },
        .documentation = ""
    });
    BOOST_REQUIRE(native.isValid());
    BOOST_REQUIRE(method.isValid());
    BOOST_REQUIRE(constructor.isValid());
    BOOST_TEST(composite->getVariables() == owner->getVariables());
    BOOST_TEST(composite->getMethods() == owner->getMethods());
    BOOST_TEST(composite->getConstructors() == owner->getConstructors());
    BOOST_REQUIRE(composite->getMethods().size() == 1U);
    BOOST_REQUIRE(composite->getConstructors().size() == 1U);
    BOOST_TEST(composite->getMethods().front() == runtime.getMethod(method));
    BOOST_TEST(composite->getMethod("update") == runtime.getMethod(method));
    BOOST_TEST(composite->getMethod("stored") == nullptr);
    BOOST_TEST(composite->getMethod("Fields") == nullptr);
    BOOST_TEST(composite->getConstructors().front() == runtime.getConstructor(constructor));
    const auto* variable = composite->getVariable(stored);
    BOOST_REQUIRE(variable != nullptr);
    BOOST_TEST(variable == runtime.getVariable(stored));
    BOOST_TEST(variable->getOwnerType() == composite);
    BOOST_TEST(variable->getClassType() == owner);
    const auto* property = composite->getProperty(native);
    BOOST_REQUIRE(property != nullptr);
    BOOST_TEST(property == runtime.getProperty(native));
    BOOST_TEST(property->getOwnerType() == composite);
    BOOST_TEST(property->getClassType() == owner);
    BOOST_TEST(composite->getVariableCount() == 1U);
    BOOST_TEST(composite->getPropertyCount() == 1U);
    BOOST_TEST(composite->getFieldIndex(stored) == 0U);
    BOOST_TEST(composite->getFieldOffset(stored) == 0U);
    BOOST_TEST(composite->getFieldStorageSize() == 1U);
    BOOST_TEST(callbackCalls == 0);

    Variable unowned(MemberVariableId{}, nullptr, "unowned", runtime.getIntegerType());
    BOOST_TEST(unowned.getOwnerType() == nullptr);
    BOOST_TEST(unowned.getClassType() == nullptr);
}

BOOST_AUTO_TEST_CASE(method_name_lookup_uses_the_owner_catalog_and_keeps_first_declarations_after_growth) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto ownerId = runtime.registerClass("MethodLookup", ClassMode::Closed);
    BOOST_REQUIRE(ownerId.isValid());
    auto* owner = runtime.getTypeManager().getMutableCompositeType(ownerId);
    BOOST_REQUIRE(owner != nullptr);
    auto callbackCalls = 0;
    const auto registerOwnedMethod = [&](const NomadString& name, std::vector<Parameter> parameters) {

        return runtime.registerMethod(
            owner,
            std::make_unique<NativeMethod>(
                runtime.getNextCallableId(),
                name,
                owner,
                [&](VirtualMachine*) { ++callbackCalls; },
                std::move(parameters),
                runtime.getVoidType(),
                NomadString{}
            )
        );
    };

    BOOST_TEST(owner->getMethod("inspect") == nullptr);
    const auto first = registerOwnedMethod("inspect", {});
    const auto second = registerOwnedMethod("inspect", {
        defParameter("value", runtime.getIntegerType(), "")
    });
    const auto scripted = runtime.registerScriptClassMethod(ownerId, "scripted", {}, "lookup.nomad", "");
    BOOST_REQUIRE(first.isValid());
    BOOST_REQUIRE(second.isValid());
    BOOST_REQUIRE(scripted.isValid());
    const auto* original = runtime.getMethod(first);
    BOOST_TEST(owner->getMethod("inspect") == original);
    BOOST_TEST(owner->getMethod(NomadStringView{"xxinspectzz"}.substr(2, 7)) == original);
    BOOST_TEST(owner->getMethod("scripted") == runtime.getMethod(scripted));
    BOOST_TEST(!runtime.getNativeMemberId(owner, "inspect").has_value());
    BOOST_TEST(owner->getInitializer() == nullptr);
    const auto initializer = registerOwnedMethod(owner->getInitializerName(), {});
    BOOST_REQUIRE(initializer.isValid());
    BOOST_TEST(owner->getInitializer() == runtime.getMethod(initializer));

    for (auto index = 0; index < 32; ++index) {
        BOOST_REQUIRE(registerOwnedMethod("additional" + std::to_string(index), {}).isValid());
    }

    BOOST_TEST(owner->getMethod("inspect") == original);
    BOOST_TEST(owner->getMethod("scripted") == runtime.getMethod(scripted));
    BOOST_TEST(owner->getInitializer() == runtime.getMethod(initializer));
    BOOST_TEST(owner->getMethod("missing") == nullptr);
    BOOST_TEST(callbackCalls == 0);
}

BOOST_AUTO_TEST_CASE(field_layout_separates_logical_indices_from_physical_slots) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    FieldLayoutTestType* emptyType = nullptr;
    FieldLayoutTestType* pointType = nullptr;
    BOOST_REQUIRE(runtime.registerClass<FieldLayoutTestType>(
        "EmptyWidth", ClassMode::Closed, emptyType, NomadIndex{0}
    ).isValid());
    BOOST_REQUIRE(runtime.registerClass<FieldLayoutTestType>(
        "PointWidth", ClassMode::Closed, pointType, NomadIndex{3}
    ).isValid());
    const auto* owner = createTestType(runtime, "Fields", ClassMode::Opened);
    auto callbackCalls = 0;
    const auto nativeBefore = runtime.registerNativeClassProperty(owner->getId(), {
        .valueType = pointType,
        .name = "nativeBefore",
        .getter = [&](VirtualMachine*, RuntimeValue&) { ++callbackCalls; },
        .setter = [&](VirtualMachine*, const RuntimeValue&) { ++callbackCalls; }
    });
    const auto first = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "first", emptyType);
    const auto point = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "point", pointType);
    const auto nativeBetween = runtime.registerNativeClassProperty(owner->getId(), {
        .valueType = runtime.getIntegerType(),
        .name = "nativeBetween",
        .getter = [&](VirtualMachine*, RuntimeValue&) { ++callbackCalls; }
    });
    const auto text = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "text", runtime.getStringType());
    const auto middle = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "middle", emptyType);
    const auto number = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "number", runtime.getIntegerType());
    const auto last = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "last", emptyType);
    const auto nativeAfter = runtime.registerNativeClassProperty(owner->getId(), {
        .valueType = emptyType,
        .name = "nativeAfter",
        .getter = [&](VirtualMachine*, RuntimeValue&) { ++callbackCalls; }
    });
    const auto fields = std::array{first, point, text, middle, number, last};
    const auto offsets = std::array<NomadIndex, 6>{0, 0, 3, 4, 4, 5};
    for (auto index = NomadIndex{0}; index < fields.size(); ++index) {
        BOOST_REQUIRE(fields[index].isValid());
        BOOST_TEST(owner->getFieldIndex(fields[index]) == index);
        BOOST_TEST(owner->getFieldOffset(fields[index]) == offsets[index]);
    }
    for (const auto id : {nativeBefore, nativeBetween, nativeAfter}) {
        BOOST_REQUIRE(id.isValid());
    }
    BOOST_TEST(owner->getVariableCount() == 6U);
    BOOST_TEST(owner->getPropertyCount() == 3U);
    BOOST_TEST(owner->getFieldStorageSize() == 5U);
    BOOST_TEST(owner->getSize() == 1U);

    const auto* pointProperty = owner->getVariable(point);
    const auto appended = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "appended", pointType);
    BOOST_REQUIRE(appended.isValid());
    BOOST_TEST(owner->getFieldIndex(appended) == 6U);
    BOOST_TEST(owner->getFieldOffset(appended) == 5U);
    BOOST_TEST(owner->getFieldStorageSize() == 8U);
    BOOST_TEST(owner->getVariableCount() == 7U);
    BOOST_TEST(owner->getVariable("point")->getId() == point);
    BOOST_TEST(owner->getVariable(point) == pointProperty);
    for (auto index = NomadIndex{0}; index < fields.size(); ++index) {
        BOOST_TEST(owner->getFieldIndex(fields[index]) == index);
        BOOST_TEST(owner->getFieldOffset(fields[index]) == offsets[index]);
    }
    BOOST_TEST(callbackCalls == 0);
}

BOOST_AUTO_TEST_CASE(empty_and_native_only_field_layouts_use_no_storage) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* owner = createTestType(runtime, "Fields", ClassMode::Closed);
    BOOST_TEST(owner->getVariableCount() == 0U);
    BOOST_TEST(owner->getFieldStorageSize() == 0U);
    BOOST_TEST(owner->getSize() == 1U);
    auto getterCalls = 0;
    const auto native = runtime.registerNativeClassProperty(owner->getId(), {
        .valueType = runtime.getIntegerType(),
        .name = "native",
        .getter = [&](VirtualMachine*, RuntimeValue&) { ++getterCalls; }
    });
    BOOST_REQUIRE(native.isValid());
    BOOST_TEST(owner->getVariableCount() == 0U);
    BOOST_TEST(owner->getPropertyCount() == 1U);
    BOOST_TEST(owner->getFieldStorageSize() == 0U);
    BOOST_TEST(owner->getSize() == 1U);
    BOOST_TEST(getterCalls == 0);
}

BOOST_AUTO_TEST_CASE(field_layout_queries_follow_size_resolution) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    FieldLayoutTestType* pendingType = nullptr;
    BOOST_REQUIRE(runtime.registerClass<FieldLayoutTestType>(
        "PendingWidth", ClassMode::Closed, pendingType, std::nullopt
    ).isValid());
    const auto* owner = createTestType(runtime, "Fields", ClassMode::Closed);
    const auto first = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "first", runtime.getIntegerType());
    const auto pending = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "pending", pendingType);
    const auto following = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "following", runtime.getFloatType());
    const auto native = runtime.registerNativeClassProperty(owner->getId(), {
        .valueType = pendingType,
        .name = "native",
        .getter = [](VirtualMachine*, RuntimeValue&) {}
    });
    BOOST_REQUIRE(first.isValid());
    BOOST_REQUIRE(pending.isValid());
    BOOST_REQUIRE(following.isValid());
    BOOST_REQUIRE(native.isValid());
    BOOST_TEST(owner->getFieldOffset(first) == 0U);
    BOOST_TEST(owner->getFieldOffset(pending) == 1U);
    BOOST_CHECK_THROW((void)owner->getFieldOffset(following), NomadException);
    BOOST_CHECK_THROW((void)owner->getFieldStorageSize(), NomadException);
    for (const auto id : {MemberVariableId::INVALID, MemberVariableId{NOMAD_ID_MAX}}) {
        BOOST_CHECK_EXCEPTION((void)owner->getFieldOffset(id), NomadException, [](const NomadException& error) {
            return std::string(error.what()).find("property ID does not identify a stored field") != std::string::npos;
        });
    }

    pendingType->setSize(0);
    BOOST_TEST(owner->getFieldOffset(following) == 1U);
    BOOST_TEST(owner->getFieldStorageSize() == 2U);
    pendingType->setSize(3);
    BOOST_TEST(owner->getFieldOffset(following) == 4U);
    BOOST_TEST(owner->getFieldStorageSize() == 5U);
    BOOST_TEST(owner->getFieldIndex(following) == 2U);
    BOOST_TEST(owner->getVariable("pending")->getId() == pending);
}

BOOST_AUTO_TEST_CASE(field_layout_checks_overflow_without_rejecting_representable_sizes) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto maximumSize = std::numeric_limits<NomadIndex>::max();
    FieldLayoutTestType* maximumType = nullptr;
    FieldLayoutTestType* emptyType = nullptr;
    BOOST_REQUIRE(runtime.registerClass<FieldLayoutTestType>(
        "MaximumWidth", ClassMode::Closed, maximumType, maximumSize
    ).isValid());
    BOOST_REQUIRE(runtime.registerClass<FieldLayoutTestType>(
        "EmptyWidth", ClassMode::Closed, emptyType, NomadIndex{0}
    ).isValid());
    const auto* owner = createTestType(runtime, "Fields", ClassMode::Closed);
    const auto maximum = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "maximum", maximumType);
    const auto empty = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "empty", emptyType);
    BOOST_REQUIRE(maximum.isValid());
    BOOST_REQUIRE(empty.isValid());
    BOOST_TEST(owner->getFieldOffset(maximum) == 0U);
    BOOST_TEST(owner->getFieldOffset(empty) == maximumSize);
    BOOST_TEST(owner->getFieldStorageSize() == maximumSize);

    const auto overflow = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "overflow", runtime.getIntegerType());
    BOOST_REQUIRE(overflow.isValid());
    BOOST_TEST(owner->getFieldOffset(overflow) == maximumSize);
    BOOST_CHECK_THROW((void)owner->getFieldStorageSize(), NomadException);
    const auto following = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "following", runtime.getIntegerType());
    BOOST_REQUIRE(following.isValid());
    BOOST_CHECK_THROW((void)owner->getFieldOffset(following), NomadException);
}

BOOST_AUTO_TEST_CASE(field_offsets_reject_invalid_and_foreign_property_ids) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* owner = createTestType(runtime, "Fields", ClassMode::Closed);
    const auto* other = createTestType(runtime, "Other", ClassMode::Closed);
    BOOST_CHECK_THROW((void)owner->getFieldOffset(MemberVariableId::INVALID), NomadException);
    const auto first = runtime.getTypeManager().registerScriptClassVariable(owner->getId(), "first", runtime.getIntegerType());
    const auto foreign = runtime.getTypeManager().registerScriptClassVariable(other->getId(), "foreign", runtime.getIntegerType());
    BOOST_REQUIRE(first.isValid());
    BOOST_REQUIRE(foreign.isValid());
    BOOST_TEST(owner->getFieldOffset(first) == 0U);
    for (const auto id : {MemberVariableId::INVALID, MemberVariableId{-2}, MemberVariableId{NOMAD_ID_MAX - 1},
        MemberVariableId{NOMAD_ID_MAX}, foreign}) {
        BOOST_CHECK_THROW((void)owner->getFieldOffset(id), NomadException);
        BOOST_TEST(owner->getFieldIndex(id) == NOMAD_INVALID_INDEX);
    }
}

BOOST_AUTO_TEST_CASE(class_conversion_returns_the_original_descriptor_for_classes_and_derived_types) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const Type* opened = createTestType(runtime, "Opened", ClassMode::Opened);
    const Type* closed = createTestType(runtime, "Closed", ClassMode::Closed);
    BOOST_TEST(opened->asClassType() == opened);
    BOOST_TEST(closed->asClassType() == closed);
    BOOST_TEST(opened->asCompositeType() == opened);
    BOOST_TEST(closed->asCompositeType() == closed);
    BOOST_TEST(opened->asCompositeType()->isOpen());
    BOOST_TEST(!closed->asCompositeType()->isOpen());
    const Type* stringType = runtime.getStringType();
    BOOST_TEST(stringType->asClassType() == runtime.getStringType());
    BOOST_TEST(stringType->asCompositeType() == runtime.getStringType());
    const auto* fileNameType = runtime.getFileNameType();
    BOOST_TEST(fileNameType->asClassType() == fileNameType);
    BOOST_TEST(fileNameType->asCompositeType() == fileNameType);
}

BOOST_AUTO_TEST_CASE(class_conversion_returns_null_for_non_class_descriptors) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto enumId = runtime.createEnum("State", {{"Ready", 1}});
    BOOST_REQUIRE(enumId.isValid());
    for (const auto* type : {
        runtime.getVoidType(), runtime.getIntegerType(), runtime.getFloatType(), runtime.getBooleanType(),
        runtime.getType(enumId).value()
    }) {
        BOOST_REQUIRE(type != nullptr);
        BOOST_TEST_CONTEXT(type->getTypeName()) {
            BOOST_TEST(type->asClassType() == nullptr);
            BOOST_TEST(type->asCompositeType() == nullptr);
        }
    }
}

BOOST_AUTO_TEST_CASE(open_type_registers_and_reuses_property_ids) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* type = createTestType(runtime, "Point", ClassMode::Opened);
    BOOST_TEST(type->isOpen());
    const auto xId = runtime.getTypeManager().registerScriptClassVariable(type->getId(), "x", runtime.getFloatType());
    const auto yId = runtime.getTypeManager().registerScriptClassVariable(type->getId(), "y", runtime.getFloatType());
    BOOST_REQUIRE(xId.isValid());
    BOOST_REQUIRE(yId.isValid());
    BOOST_TEST(xId != yId);
    BOOST_TEST(runtime.getTypeManager().registerScriptClassVariable(type->getId(), "x", runtime.getFloatType()) == xId);
    BOOST_TEST(type->getVariableCount() == 2u);

    const auto* xProperty = type->getVariable("x");
    BOOST_REQUIRE(xProperty != nullptr);
    BOOST_TEST(xProperty->getValueType() == runtime.getFloatType());
    BOOST_TEST(xProperty->getId() == xId);
    BOOST_TEST(type->getVariable(yId)->getName() == "y");
    BOOST_TEST(type->getVariable(MemberVariableId::INVALID) == nullptr);
    BOOST_TEST(runtime.getVariable(xId) == xProperty);
}

BOOST_AUTO_TEST_CASE(closed_type_can_register_declared_properties) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* type = createTestType(runtime, "ClosedPoint", ClassMode::Closed);
    BOOST_TEST(!type->isOpen());
    BOOST_TEST(runtime.getTypeManager().registerScriptClassVariable(type->getId(), "x", runtime.getFloatType()).isValid());
    BOOST_TEST(type->getVariableCount() == 1u);
}

BOOST_AUTO_TEST_CASE(explicit_initializer_metadata_is_owned_by_each_stored_property) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* type = createTestType(runtime, "Fields", ClassMode::Opened);
    const auto firstId = runtime.getTypeManager().registerScriptClassVariable(type->getId(), "first", runtime.getIntegerType());
    const auto secondId = runtime.getTypeManager().registerScriptClassVariable(type->getId(), "second", runtime.getStringType());
    BOOST_REQUIRE(firstId.isValid());
    BOOST_REQUIRE(secondId.isValid());
    const auto* first = runtime.getVariable(firstId);
    const auto* second = runtime.getVariable(secondId);
    BOOST_TEST(!first->hasExplicitInitializer());
    BOOST_TEST(!second->hasExplicitInitializer());
    runtime.setVariableHasExplicitInitializer(firstId, true);
    BOOST_TEST(first->hasExplicitInitializer());
    BOOST_TEST(!second->hasExplicitInitializer());
    BOOST_TEST(runtime.getTypeManager().registerScriptClassVariable(type->getId(), "first", runtime.getIntegerType()) == firstId);
    BOOST_TEST(first->hasExplicitInitializer());
    runtime.setVariableHasExplicitInitializer(firstId, false);
    BOOST_TEST(!first->hasExplicitInitializer());

    const auto nativeId = runtime.registerNativeClassProperty(type->getId(), {
        .valueType = runtime.getIntegerType(),
        .name = "native",
        .getter = [](VirtualMachine*, RuntimeValue& result) { result.setIntegerValue(42); }
    });
    BOOST_REQUIRE(nativeId.isValid());
    BOOST_TEST(type->getVariable("native") == nullptr);
    BOOST_REQUIRE(type->getProperty(nativeId) != nullptr);
    for (const auto id : {MemberVariableId::INVALID, MemberVariableId{-2}, MemberVariableId{NOMAD_ID_MAX}}) {
        BOOST_CHECK_THROW(runtime.setVariableHasExplicitInitializer(id, true), NomadBug);
    }
}

BOOST_AUTO_TEST_CASE(property_type_cannot_be_redefined) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* type = createTestType(runtime, "Point", ClassMode::Opened);
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(type->getId(), "x", runtime.getFloatType()).isValid());
    BOOST_TEST(runtime.getTypeManager().registerScriptClassVariable(type->getId(), "x", runtime.getIntegerType()).isInvalid());
    BOOST_TEST(type->getVariableCount() == 1u);
    BOOST_TEST(type->getVariable("x")->getValueType() == runtime.getFloatType());
}

BOOST_AUTO_TEST_CASE(null_property_type_is_rejected) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* type = createTestType(runtime, "Point", ClassMode::Opened);
    BOOST_TEST(runtime.getTypeManager().registerScriptClassVariable(type->getId(), "x", nullptr).isInvalid());
    BOOST_TEST(type->getVariableCount() == 0u);
    BOOST_TEST(type->getVariable("x") == nullptr);
}

BOOST_AUTO_TEST_CASE(variables_and_native_properties_have_separate_stable_type_owned_catalogs) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto* first = createTestType(runtime, "First", ClassMode::Opened);
    const auto* second = createTestType(runtime, "Second", ClassMode::Opened);
    const auto scriptId = runtime.getTypeManager().registerScriptClassVariable(first->getId(), "value", runtime.getFloatType());
    const auto nativeId = runtime.registerNativeClassProperty(second->getId(), {
        .valueType = runtime.getIntegerType(),
        .name = "value",
        .getter = [](VirtualMachine*, RuntimeValue& result) { result.setIntegerValue(42); },
        .setter = {},
        .documentation = "Native value"
    });
    BOOST_REQUIRE(scriptId.isValid());
    BOOST_REQUIRE(nativeId.isValid());
    BOOST_TEST(MemberReference{scriptId} != MemberReference{nativeId});
    const auto* scriptProperty = runtime.getVariable(scriptId);
    const auto* nativeProperty = runtime.getNativeProperty(nativeId);
    BOOST_REQUIRE(scriptProperty != nullptr);
    BOOST_REQUIRE(nativeProperty != nullptr);
    BOOST_TEST(first->getVariable(scriptId) == scriptProperty);
    BOOST_TEST(second->getProperty(nativeId) == nativeProperty);
    BOOST_TEST(first->getProperty(nativeId) == nullptr);
    BOOST_TEST(runtime.getProperty(nativeId) == nativeProperty);
    BOOST_TEST((runtime.getMemberType(scriptId) == MemberType::Variable));
    BOOST_TEST(nativeProperty->getDoc() == "Native value");
    BOOST_TEST(first->getVariables() == std::vector<const Variable*>({scriptProperty}));
    BOOST_TEST(std::holds_alternative<PropertyId>(runtime.getNativeMemberId(second, "value").value()));
    const auto info = runtime.getNativePropertyInfo(nativeId);
    BOOST_REQUIRE(info.has_value());
    BOOST_TEST(info->id == nativeId);
    BOOST_TEST(!runtime.getNativePropertyInfo(scriptId).has_value());

    for (auto index = 0; index < 64; ++index) {
        BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(first->getId(), "extra" + std::to_string(index), runtime.getFloatType()).isValid());
    }
    BOOST_TEST(runtime.getVariable(scriptId) == scriptProperty);
    BOOST_TEST(runtime.getNativeProperty(nativeId) == nativeProperty);
    BOOST_TEST(first->getVariable(scriptId) == scriptProperty);
    for (const auto id : {MemberVariableId::INVALID, MemberVariableId{-2}, MemberVariableId{NOMAD_ID_MAX - 1}, MemberVariableId{NOMAD_ID_MAX}}) {
        BOOST_TEST(runtime.getVariable(id) == nullptr);
        BOOST_TEST(first->getVariable(id) == nullptr);
    }
    for (const auto id : {PropertyId::INVALID, PropertyId{-2}, PropertyId{NOMAD_ID_MAX - 1}, PropertyId{NOMAD_ID_MAX}}) {
        BOOST_TEST(runtime.getProperty(id) == nullptr);
        BOOST_TEST(runtime.getNativeProperty(id) == nullptr);
        BOOST_TEST(second->getProperty(id) == nullptr);
    }
}

BOOST_AUTO_TEST_CASE(properties_require_registered_owners_and_types_and_reject_member_collisions) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto otherOwner = Runtime::create();
    auto& other = *otherOwner;
    const auto* type = createTestType(runtime, "Point", ClassMode::Opened);
    for (const auto id : {TypeId::INVALID, TypeId{-2}, TypeId{NOMAD_ID_MAX}, runtime.getIntegerType()->getId()}) {
        BOOST_TEST(runtime.getTypeManager().registerScriptClassVariable(id, "value", runtime.getIntegerType()).isInvalid());
    }
    BOOST_TEST(runtime.getTypeManager().registerScriptClassVariable(type->getId(), "value", other.getIntegerType()).isInvalid());
    BOOST_TEST(runtime.getTypeManager().registerScriptClassVariable(type->getId(), "value", runtime.getVoidType()).isInvalid());
    const auto method = runtime.registerNativeClassMethod(type->getId(), {
        .name = "move",
        .parameters = {},
        .returnTypeId = runtime.getTypeId("void"),
        .function = [](VirtualMachine*) {},
        .documentation = ""
    });
    BOOST_REQUIRE(method.isValid());
    BOOST_TEST(runtime.getTypeManager().registerScriptClassVariable(type->getId(), "move", runtime.getFloatType()).isInvalid());
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptClassVariable(type->getId(), "x", runtime.getFloatType()).isValid());
    BOOST_TEST(runtime.registerNativeClassMethod(type->getId(), {
        .name = "x",
        .parameters = {},
        .returnTypeId = runtime.getTypeId("void"),
        .function = [](VirtualMachine*) {},
        .documentation = ""
    }).isInvalid());
    const auto typeId = type->getId();
    BOOST_TEST(runtime.registerNativeClassProperty(typeId, {
        .valueType = runtime.getIntegerType(),
        .name = "x",
        .getter = [](VirtualMachine*, RuntimeValue&) {},
        .setter = {},
        .documentation = ""
    }).isInvalid());
    const auto nativeId = runtime.registerNativeClassProperty(typeId, {
        .valueType = runtime.getIntegerType(),
        .name = "native",
        .getter = [](VirtualMachine*, RuntimeValue&) {},
        .setter = {},
        .documentation = ""
    });
    BOOST_REQUIRE(nativeId.isValid());
    BOOST_TEST(runtime.getTypeManager().registerScriptClassVariable(type->getId(), "native", runtime.getIntegerType()).isInvalid());
    BOOST_TEST(type->getVariableCount() == 1u);
    BOOST_TEST(type->getPropertyCount() == 1u);
    BOOST_TEST(runtime.getTypeManager().registerVariable(
        nullptr, std::make_unique<Variable>(runtime.getTypeManager().getNextMemberVariableId(), type, "standalone", runtime.getIntegerType())
    ).isInvalid());
}

BOOST_AUTO_TEST_CASE(type_owned_native_property_callbacks_are_destroyed_once) {
    auto destructions = 0;
    std::weak_ptr<int> observer;
    {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        const auto* type = createTestType(runtime, "Owner", ClassMode::Opened);
        auto probe = std::shared_ptr<int>(new int{42}, [&destructions](int* value) {
            ++destructions;
            delete value;
        });
        observer = probe;
        const auto id = runtime.registerNativeClassProperty(type->getId(), {
            .valueType = runtime.getIntegerType(),
            .name = "value",
            .getter = [probe](VirtualMachine*, RuntimeValue& value) { value.setIntegerValue(*probe); },
            .setter = {},
            .documentation = ""
        });
        BOOST_REQUIRE(id.isValid());
        probe.reset();
        BOOST_TEST(!observer.expired());
        BOOST_TEST(destructions == 0);
    }
    BOOST_TEST(observer.expired());
    BOOST_TEST(destructions == 1);
}

BOOST_AUTO_TEST_CASE(native_class_types_use_explicit_modes_without_special_subclasses) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    ClassType nativeType(&runtime, TypeId::INVALID, "NativeType", ClassMode::Closed);
    ClassType openNativeType(&runtime, TypeId::INVALID, "OpenNativeType", ClassMode::Opened);

    BOOST_TEST(!nativeType.isOpen());
    BOOST_TEST(openNativeType.isOpen());
}

BOOST_AUTO_TEST_SUITE_END()
