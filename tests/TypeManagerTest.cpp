// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <ReentrantRegistrationType.hpp>

#include <nomad/log/Logger.hpp>
#include <nomad/log/MemorySink.hpp>

#include <nomad/script/Delegate.hpp>
#include <nomad/script/EnumType.hpp>
#include <nomad/script/Hub.hpp>
#include <nomad/script/NativeCallable.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/RuntimeValueGuard.hpp>
#include <nomad/script/ScriptCallable.hpp>
#include <nomad/script/StructType.hpp>
#include <nomad/script/TypeManager.hpp>

#include <boost/scope_exit.hpp>
#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using namespace nomad;

static_assert(!std::is_copy_constructible_v<TypeManager>);
static_assert(!std::is_move_constructible_v<TypeManager>);
static_assert(std::is_same_v<decltype(std::declval<Runtime&>().getTypeManager()), TypeManager&>);
static_assert(std::is_same_v<decltype(std::declval<const Runtime&>().getTypeManager()), const TypeManager&>);

namespace {

class LifetimeType final : public ClassType {
public:
    LifetimeType(
        Runtime* runtime,
        TypeId id,
        NomadString name,
        ClassMode mode,
        bool& destroyed,
        NomadIndex& released
    ):
        ClassType(runtime, id, std::move(name), mode),
        m_destroyed(destroyed),
        m_released(released)
    {}

    ~LifetimeType() override {
        m_destroyed = true;
    }

    void freeValue(RuntimeValue* value) const noexcept override {
        BOOST_TEST(!m_destroyed);
        ++m_released;
        ClassType::freeValue(value);
    }

private:
    bool& m_destroyed;
    NomadIndex& m_released;
};

} // namespace

BOOST_AUTO_TEST_SUITE(type_manager)

BOOST_AUTO_TEST_CASE(catalog_only_class_names_are_opaque_and_never_join_hubs) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    const auto hubId = runtime.registerHub("opaque", HubMode::Opened);
    BOOST_REQUIRE(hubId.isValid());
    const auto constantId = runtime.registerHubConstant(
        hubId, "taken", RuntimeValue{NomadInteger{42}}, runtime.getIntegerType()
    );
    BOOST_REQUIRE(constantId.isValid());
    for (const auto* name : {"", "$special-purpose", "opaque", "opaque.taken", "opaque.private", "with spaces"}) {
        const auto id = manager.registerClass(name, ClassMode::Closed);
        BOOST_TEST(id.isValid());
        if (id.isValid()) {
            BOOST_TEST(manager.getType(id).value()->getTypeName() == name);
            BOOST_TEST(manager.registerClass(name, ClassMode::Closed).isInvalid());
        }
    }

    const auto* hub = runtime.getHub(hubId);
    BOOST_TEST(hub->getMember("private") == nullptr);
    BOOST_REQUIRE(runtime.registerHub("unrelated", HubMode::Opened).isValid());
    BOOST_TEST(hub->getMember("private") == nullptr);
    BOOST_REQUIRE(hub->getMember("taken") != nullptr);
    BOOST_TEST(std::get<ConstantId>(*hub->getMember("taken")) == constantId);
}

BOOST_AUTO_TEST_CASE(catalog_only_declarations_do_not_publish_enum_values_or_type_families) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    const auto hubId = runtime.registerHub("catalogOnly", HubMode::Opened);
    BOOST_REQUIRE(hubId.isValid());
    const auto enumId = manager.createEnum("catalogOnly.State", {{"Ready", 1}});
    BOOST_REQUIRE(enumId.isValid());
    const auto* type = manager.getType(enumId).value()->asEnum();
    BOOST_REQUIRE(type != nullptr);
    BOOST_TEST(runtime.getConstantId("catalogOnly.State.Ready").isInvalid());
    BOOST_TEST(runtime.getBinaryOperatorResultType(BinaryOperator::EqualEqual, type, type) == nullptr);
    const auto* opaqueId = manager.registerOpaqueIdType("catalogOnly.Token", "");
    BOOST_REQUIRE(opaqueId != nullptr);
    BOOST_REQUIRE(manager.registerParameterizedType(
        "catalogOnly.Box",
        1,
        [](Runtime* owner, const TypeId id, const std::vector<const Type*>& arguments) {

            return std::make_unique<ClassType>(owner, id, "catalogOnly.Box<int>", ClassMode::Closed, arguments);
        }
    ));
    BOOST_REQUIRE(manager.getParameterizedType("catalogOnly.Box", {runtime.getIntegerType()}) != nullptr);
    BOOST_REQUIRE(manager.registerNativeParameterizedConstructor(
        "catalogOnly.Make",
        1,
        [](const NomadString&, const std::vector<const Type*>&) {}
    ));
    BOOST_TEST(runtime.getHub(hubId)->getMembers().empty());
    BOOST_REQUIRE(runtime.registerHub("anotherHub", HubMode::Opened).isValid());
    BOOST_TEST(runtime.getHub(hubId)->getMembers().empty());
}

BOOST_AUTO_TEST_CASE(catalog_only_events_keep_opaque_names_without_hub_publication) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    const auto hubId = runtime.registerHub("eventCatalog", HubMode::Opened);
    BOOST_REQUIRE(hubId.isValid());
    const auto constantId = runtime.registerHubConstant(
        hubId,
        "taken",
        RuntimeValue{NomadInteger{37}},
        runtime.getIntegerType()
    );
    BOOST_REQUIRE(constantId.isValid());
    BOOST_TEST(manager.getFirstDelegateId() == DelegateId::INVALID);
    BOOST_TEST(manager.getDelegateId("missing") == DelegateId::INVALID);
    for (const auto id : {DelegateId::INVALID, DelegateId{-2}, DelegateId{0}, DelegateId{NOMAD_ID_MAX}}) {
        BOOST_TEST(manager.getDelegateDefinition(id) == nullptr);
    }

    auto expectedId = NomadId{0};
    for (const auto* name : {"", "$opaque", "eventCatalog", "eventCatalog.taken", "eventCatalog.private", "with spaces"}) {
        const auto typeId = TypeId{toNomadId(manager.getTypeCount())};
        std::vector<DelegateParameter> parameters{{"value", runtime.getIntegerType()->getId(), "int"}};
        const auto id = manager.createDelegate(name, parameters);
        BOOST_REQUIRE(id == DelegateId{expectedId});
        const auto* declaration = manager.getDelegateDefinition(id);
        BOOST_REQUIRE(declaration != nullptr);
        BOOST_TEST(runtime.getDelegateDefinition(id) == declaration);
        BOOST_TEST(runtime.getDelegateId(name) == id);
        BOOST_TEST(declaration->name == name);
        BOOST_TEST(declaration->doc.empty());
        BOOST_REQUIRE(declaration->parameters.size() == 1U);
        const auto* type = manager.getType(typeId).value()->asDelegate();
        BOOST_REQUIRE(type != nullptr);
        BOOST_TEST(type->getDelegateName() == name);
        parameters.front() = {"changed", TypeId::INVALID, "changed"};
        BOOST_TEST(declaration->parameters.front().name == "value");
        BOOST_TEST(declaration->parameters.front().typeId == runtime.getIntegerType()->getId());
        BOOST_TEST(declaration->parameters.front().typeName == "int");
        RuntimeValue value;
        const RuntimeValueGuard valueOwner(*type, &value);
        type->initValue(&value);
        NomadString text;
        type->toString(&value, text);
        BOOST_TEST(text == NomadString{name} + " value:int");
        const auto typeCount = manager.getTypeCount();
        BOOST_TEST(manager.createDelegate(name, {}).isInvalid());
        BOOST_TEST(manager.getTypeCount() == typeCount);
        BOOST_TEST(manager.getDelegateDefinition(id) == declaration);
        ++expectedId;
    }

    BOOST_REQUIRE(runtime.registerHub("eventCatalog.child", HubMode::Opened).isValid());
    BOOST_REQUIRE(runtime.registerHub("eventUnrelated", HubMode::Opened).isValid());
    const auto* hub = runtime.getHub(hubId);
    BOOST_TEST(hub->getMember("private") == nullptr);
    BOOST_REQUIRE(hub->getMember("taken") != nullptr);
    BOOST_TEST(std::get<ConstantId>(*hub->getMember("taken")) == constantId);
    BOOST_TEST(hub->getMembers().size() == 1U);
}

BOOST_AUTO_TEST_CASE(public_events_share_catalog_ids_without_adopting_private_declarations) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    const auto first = runtime.registerDelegate(
        "eventOwnership.first",
        {{"value", runtime.getIntegerType()->getId(), "int"}}
    );
    const auto privateId = manager.createDelegate("eventOwnership.private", {});
    const auto child = runtime.registerDelegate("eventOwnership.child.changed", {});
    BOOST_REQUIRE(first == DelegateId{0});
    BOOST_REQUIRE(privateId == DelegateId{1});
    BOOST_REQUIRE(child == DelegateId{2});
    const auto* declaration = manager.getDelegateDefinition(first);
    BOOST_REQUIRE(declaration != nullptr);
    const auto* parameterAddress = &declaration->parameters.front();
    BOOST_TEST(runtime.getFirstDelegateId() == manager.getFirstDelegateId());
    BOOST_TEST(runtime.getNextDelegateId(first) == privateId);
    BOOST_TEST(runtime.registerDelegate("eventOwnership.private", {}).isInvalid());
    const auto ownerId = runtime.registerHub("eventOwnership", HubMode::Opened);
    BOOST_REQUIRE(ownerId.isValid());
    const auto childId = runtime.registerHub("eventOwnership.child", HubMode::Opened);
    BOOST_REQUIRE(childId.isValid());
    const auto* owner = runtime.getHub(ownerId);
    const auto* childHub = runtime.getHub(childId);
    BOOST_TEST(owner->getMember("private") == nullptr);
    BOOST_TEST(owner->getMember("child.changed") == nullptr);
    BOOST_REQUIRE(owner->getMember("first") != nullptr);
    BOOST_REQUIRE(childHub->getMember("changed") != nullptr);
    BOOST_TEST(std::get<DelegateId>(*owner->getMember("first")) == first);
    BOOST_TEST(std::get<DelegateId>(*childHub->getMember("changed")) == child);

    auto last = child;
    for (auto index = 0; index < 64; ++index) {
        const auto name = "eventOwnership.extra" + std::to_string(index);
        last = index % 2 == 0 ? manager.createDelegate(name, {}) : runtime.registerDelegate(name, {});
        BOOST_REQUIRE(last == DelegateId{toNomadId(index + 3)});
    }

    BOOST_REQUIRE(runtime.registerHub("eventOwnershipGrowth", HubMode::Opened).isValid());
    BOOST_TEST(manager.getDelegateDefinition(first) == declaration);
    BOOST_TEST(runtime.getDelegateDefinition(first) == declaration);
    BOOST_TEST(&declaration->parameters.front() == parameterAddress);
    BOOST_TEST(declaration->parameters.front().name == "value");
    for (auto index = 0; index < 64; ++index) {
        const auto* member = owner->getMember("extra" + std::to_string(index));
        if (index % 2 == 0) {
            BOOST_TEST(member == nullptr);
        } else {
            BOOST_REQUIRE(member != nullptr);
            BOOST_TEST(std::get<DelegateId>(*member) == DelegateId{toNomadId(index + 3)});
        }
    }

    auto count = NomadIndex{0};
    for (auto id = manager.getFirstDelegateId(); id.isValid(); id = manager.getNextDelegateId(id)) {
        BOOST_REQUIRE(count < 67U);
        BOOST_TEST(id == DelegateId{toNomadId(count)});
        BOOST_TEST(runtime.getDelegateDefinition(id) == manager.getDelegateDefinition(id));
        BOOST_TEST(runtime.getNextDelegateId(id) == manager.getNextDelegateId(id));
        ++count;
    }

    BOOST_TEST(count == 67U);
    BOOST_TEST(runtime.getNextDelegateId(last) == DelegateId::INVALID);
}

BOOST_AUTO_TEST_CASE(catalog_only_creation_paths_accept_empty_type_and_family_names) {
    {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        BOOST_REQUIRE(runtime.getTypeManager().registerStruct("").isValid());
        BOOST_TEST(runtime.getTypeManager().getTypeByName("")->isStruct());
    }

    {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        BOOST_REQUIRE(runtime.getTypeManager().createEnum("", {{"Ready", 1}}).isValid());
        BOOST_TEST(runtime.getTypeManager().getTypeByName("")->asEnum() != nullptr);
        BOOST_TEST(runtime.getConstantId(".Ready").isInvalid());
    }

    {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        BOOST_REQUIRE(runtime.getTypeManager().registerOpaqueIdType("", "") != nullptr);
    }

    {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        auto& manager = runtime.getTypeManager();
        BOOST_REQUIRE(manager.registerParameterizedType(
            "",
            1,
            [](Runtime* owner, const TypeId id, const std::vector<const Type*>& arguments) {

                return std::make_unique<ClassType>(owner, id, "", ClassMode::Closed, arguments);
            }
        ));
        const auto* type = manager.getParameterizedType("", {runtime.getIntegerType()});
        BOOST_REQUIRE(type != nullptr);
        BOOST_TEST(type->getTypeName().empty());
        BOOST_TEST(manager.getParameterizedType("", {runtime.getIntegerType()}) == type);
    }

    {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        auto& manager = runtime.getTypeManager();
        BOOST_REQUIRE(manager.registerNativeParameterizedConstructor(
            "",
            1,
            [&](const NomadString& name, const std::vector<const Type*>&) {
                const auto id = manager.registerClass(name, ClassMode::Closed);
                BOOST_REQUIRE(id.isValid());
                BOOST_REQUIRE(runtime.registerNativeClassConstructor(id, {
                    .parameters = {},
                    .function = [](VirtualMachine*) {},
                    .documentation = ""
                }).isValid());
            }
        ));
        BOOST_TEST(manager.getParameterizedConstructorName("", {runtime.getIntegerType()}) == "<int>");
    }
}

BOOST_AUTO_TEST_CASE(catalog_only_member_templates_do_not_change_runtime_signatures) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    const auto factory = [](Runtime* owner, const TypeId id, const std::vector<const Type*>& arguments) {

        return std::make_unique<ClassType>(owner, id, "CatalogTemplate<int>", ClassMode::Closed, arguments);
    };
    BOOST_REQUIRE(manager.registerParameterizedType("CatalogFirst", 1, factory));
    BOOST_REQUIRE(manager.registerParameterizedType("CatalogSecond", 1, factory));
    BOOST_REQUIRE(manager.registerMemberTemplate("CatalogFirst", "catalogMember", {MemberType::Property, {}}));
    BOOST_TEST(!runtime.getMemberSignature("catalogMember").has_value());
    BOOST_TEST(manager.registerMemberTemplate(
        "CatalogSecond",
        "catalogMember",
        {MemberType::Method, {defParameter("value", nullptr, "")}}
    ));
    BOOST_TEST(!runtime.getMemberSignature("catalogMember").has_value());
    const auto first = manager.getMemberTemplateSignature("CatalogFirst", "catalogMember");
    const auto second = manager.getMemberTemplateSignature("CatalogSecond", "catalogMember");
    BOOST_REQUIRE(first.has_value() && second.has_value());
    BOOST_TEST((first->type == MemberType::Property));
    BOOST_TEST((second->type == MemberType::Method));
    BOOST_REQUIRE(second->parameters.size() == 1U);
    BOOST_REQUIRE(runtime.registerParameterizedType("Public", 1, factory));
    BOOST_REQUIRE(runtime.registerMemberTemplate(
        "Public", "catalogMember", MemberType::Method,
        {defTemplateParameter("publicValue", TypeParameterIndex{0}, "")}
    ));
    BOOST_REQUIRE(runtime.getMemberSignature("catalogMember").has_value());
    BOOST_REQUIRE(runtime.getMemberSignature("catalogMember")->parameters.size() == 1U);
    BOOST_TEST(runtime.getMemberSignature("catalogMember")->parameters.front().name == "publicValue");
}

BOOST_AUTO_TEST_CASE(public_template_signature_precedence_survives_family_catalog_growth) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto factory = [](Runtime* owner, const TypeId id, const std::vector<const Type*>& arguments) {

        return std::make_unique<ClassType>(owner, id, "SignatureOrder<int>", ClassMode::Closed, arguments);
    };
    BOOST_REQUIRE(runtime.registerParameterizedType("First", 1, factory));
    BOOST_REQUIRE(runtime.registerParameterizedType("Second", 1, factory));
    BOOST_REQUIRE(runtime.registerMemberTemplate(
        "Second", "orderedMember", MemberType::Method,
        {defTemplateParameter("laterFamily", TypeParameterIndex{0}, "")}
    ));
    BOOST_REQUIRE(runtime.registerMemberTemplate(
        "First", "orderedMember", MemberType::Method,
        {defTemplateParameter("earlierFamily", runtime.getIntegerType(), "")}
    ));
    for (auto index = 0; index < 64; ++index) {
        BOOST_REQUIRE(runtime.registerParameterizedType("Additional" + std::to_string(index), 1, factory));
    }

    const auto signature = runtime.getMemberSignature("orderedMember");
    BOOST_REQUIRE(signature.has_value());
    BOOST_REQUIRE(signature->parameters.size() == 1U);
    BOOST_TEST(signature->parameters.front().name == "earlierFamily");
    BOOST_TEST(signature->parameters.front().type == runtime.getIntegerType());
}

BOOST_AUTO_TEST_CASE(catalog_member_templates_reject_invalid_local_metadata_without_publication) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto otherOwner = Runtime::create();
    auto& other = *otherOwner;
    auto& manager = runtime.getTypeManager();
    BOOST_REQUIRE(manager.registerParameterizedType(
        "Catalog",
        1,
        [](Runtime* owner, const TypeId id, const std::vector<const Type*>& arguments) {

            return std::make_unique<ClassType>(owner, id, "Catalog<int>", ClassMode::Closed, arguments);
        }
    ));
    for (const auto& signature : std::vector<MemberSignature>{
        {MemberType::Unknown, {}},
        {MemberType::Property, {defParameter("value", nullptr, "")}},
        {MemberType::Method, {defParameter("value", other.getIntegerType(), "")}},
        {MemberType::Method, {defParameter("", nullptr, "")}}
    }) {
        BOOST_TEST(!manager.registerMemberTemplate("Catalog", "candidate", signature));
        BOOST_TEST(!manager.getMemberTemplateSignature("Catalog", "candidate").has_value());
        BOOST_TEST(!runtime.getMemberSignature("candidate").has_value());
    }

    BOOST_REQUIRE(manager.registerMemberTemplate("Catalog", "candidate", {MemberType::Property, {}}));
    BOOST_TEST(!manager.registerMemberTemplate("Catalog", "candidate", {MemberType::Method, {}}));
    const auto signature = manager.getMemberTemplateSignature("Catalog", "candidate");
    BOOST_REQUIRE(signature.has_value());
    BOOST_TEST((signature->type == MemberType::Property));
    BOOST_TEST(!manager.getMemberTemplateSignature("Missing", "candidate").has_value());
    BOOST_TEST(!runtime.getMemberSignature("candidate").has_value());
}

BOOST_AUTO_TEST_CASE(property_catalog_publishes_only_accepted_declarations) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    const auto ownerId = runtime.registerClass("PropertyOwner", ClassMode::Closed);
    const auto otherId = runtime.registerClass("OtherPropertyOwner", ClassMode::Closed);
    auto* owner = manager.getMutableCompositeType(ownerId);
    auto* other = manager.getMutableCompositeType(otherId);
    BOOST_REQUIRE(owner != nullptr && other != nullptr);
    const auto initialCount = manager.getVariables().size();
    const auto callableCount = runtime.getCallableCount();
    BOOST_TEST(manager.registerVariable(other, std::make_unique<Variable>(
        manager.getNextMemberVariableId(), owner, "wrongOwner", runtime.getIntegerType()
    )).isInvalid());
    BOOST_TEST(manager.registerVariable(owner, std::make_unique<Variable>(
        manager.getNextMemberVariableId(), owner, "invalidType", runtime.getVoidType()
    )).isInvalid());
    BOOST_TEST(manager.getVariables().size() == initialCount);
    const auto firstId = manager.registerVariable(owner, std::make_unique<Variable>(
            manager.getNextMemberVariableId(), owner, "first", runtime.getIntegerType()
    ));
    BOOST_REQUIRE(firstId.isValid());
    BOOST_TEST(toNomadIndex(firstId.id) == initialCount);
    BOOST_TEST(manager.getVariable(firstId) == owner->getVariable("first"));
    BOOST_TEST(manager.getVariable(firstId) == runtime.getVariable(firstId));
    BOOST_TEST(manager.registerVariable(owner, std::make_unique<Variable>(
            manager.getNextMemberVariableId(), owner, "first", runtime.getIntegerType()
    )).isInvalid());
    const auto secondId = manager.registerVariable(other, std::make_unique<Variable>(
        manager.getNextMemberVariableId(), other, "second", runtime.getIntegerType()
    ));
    BOOST_REQUIRE(secondId.isValid());
    BOOST_TEST(toNomadIndex(secondId.id) == initialCount + 1);
    BOOST_TEST(runtime.getCallableCount() == callableCount);
    BOOST_TEST(manager.getVariables().size() == initialCount + 2);
    BOOST_TEST(manager.getVariable(MemberVariableId{toNomadId(initialCount + 2)}) == nullptr);
}

BOOST_AUTO_TEST_CASE(runtime_composes_the_catalog_and_preserves_lookup_identity) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    const Runtime& constRuntime = runtime;
    BOOST_TEST(&manager == &constRuntime.getTypeManager());
    BOOST_TEST(&manager.getRuntime() == &runtime);
    const auto* integer = runtime.getIntegerType();
    BOOST_TEST(manager.getTypeId("int") == integer->getId());
    BOOST_TEST(manager.getTypeByName("int") == integer);
    BOOST_REQUIRE(manager.getType(integer->getId()).has_value());
    BOOST_TEST(*manager.getType(integer->getId()) == *runtime.getType(integer->getId()));
    BOOST_TEST(manager.ownsType(integer));
    BOOST_TEST(!manager.ownsType(nullptr));
    const auto otherOwner = Runtime::create();
    auto& other = *otherOwner;
    BOOST_TEST(!manager.ownsType(other.getIntegerType()));
    BOOST_TEST(!manager.getType(TypeId::INVALID).has_value());
    BOOST_TEST(manager.getTypeByName("Missing") == nullptr);
    BOOST_TEST(manager.getTypeId("Missing").isInvalid());
    const auto classId = runtime.registerClass("CatalogClass", ClassMode::Closed);
    const auto structId = runtime.registerStruct("CatalogStruct");
    BOOST_REQUIRE(classId.isValid() && structId.isValid());
    const auto* originalClass = manager.getTypeByName("CatalogClass");
    const auto* originalStruct = manager.getTypeByName("CatalogStruct");
    for (auto index = NomadIndex{0}; index < 64; ++index) {
        BOOST_REQUIRE(runtime.registerStruct("Additional" + std::to_string(index)).isValid());
    }
    BOOST_TEST(manager.getTypeByName("CatalogClass") == originalClass);
    BOOST_TEST(manager.getTypeByName("CatalogStruct") == originalStruct);
    BOOST_TEST(*manager.getType(classId) == originalClass);
    BOOST_TEST(*manager.getType(structId) == originalStruct);
    std::vector<const Type*> runtimeTypes;
    std::vector<const Type*> managerTypes;
    runtime.getTypes(runtimeTypes);
    manager.getTypes(managerTypes);
    BOOST_TEST(runtimeTypes == managerTypes, boost::test_tools::per_element());
    manager.getTypes(managerTypes);
    BOOST_TEST(managerTypes.size() == runtimeTypes.size() * 2);
}

BOOST_AUTO_TEST_CASE(reserved_ids_are_absent_until_registered_and_invalid_descriptors_are_rejected) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    const auto previousCount = manager.getTypeCount();
    const auto id = manager.reserveTypeId();
    BOOST_TEST(manager.getTypeCount() == previousCount + 1);
    BOOST_TEST(!manager.getType(id).has_value());
    std::vector<const Type*> types;
    manager.getTypes(types);
    BOOST_TEST(types.size() == previousCount);
    BOOST_TEST(manager.registerType(nullptr).isInvalid());
    BOOST_TEST(manager.registerType(std::make_unique<ClassType>(
        &runtime, TypeId::INVALID, "Invalid", ClassMode::Closed
    )).isInvalid());
    const auto otherOwner = Runtime::create();
    auto& other = *otherOwner;
    BOOST_TEST(manager.registerType(std::make_unique<ClassType>(
        &other, id, "Foreign", ClassMode::Closed
    )).isInvalid());
    auto descriptor = std::make_unique<ClassType>(&runtime, id, "CatalogOnly", ClassMode::Closed);
    const auto* original = descriptor.get();
    BOOST_REQUIRE(manager.registerType(std::move(descriptor)).isValid());
    BOOST_REQUIRE(manager.getType(id).has_value());
    BOOST_TEST(*manager.getType(id) == original);
    BOOST_TEST(runtime.getTypeByName("CatalogOnly") == original);
    BOOST_TEST(manager.registerType(std::make_unique<ClassType>(
        &runtime, id, "Replacement", ClassMode::Closed
    )).isInvalid());
    BOOST_TEST(*manager.getType(id) == original);
    const auto duplicateId = manager.reserveTypeId();
    BOOST_TEST(manager.registerType(std::make_unique<ClassType>(
        &runtime, duplicateId, "CatalogOnly", ClassMode::Closed
    )).isInvalid());
    BOOST_TEST(!manager.getType(duplicateId).has_value());
}

BOOST_AUTO_TEST_CASE(manager_finalizes_nested_composites_and_validates_mutable_owner_access) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    const auto innerId = runtime.registerStruct("Inner");
    const auto outerId = runtime.registerStruct("Outer");
    const auto* inner = manager.getTypeByName("Inner")->asStructType();
    const auto* outer = manager.getTypeByName("Outer")->asStructType();
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(innerId, "value", runtime.getIntegerType()).isValid());
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(outerId, "inner", inner).isValid());
    manager.finalizeCompositeFieldLayout(outerId);
    BOOST_TEST(inner->isFieldLayoutFinalized());
    BOOST_TEST(outer->isFieldLayoutFinalized());
    BOOST_TEST(outer->getSize() == 1U);
    BOOST_TEST(manager.getMutableCompositeType(outerId) == outer);
    BOOST_TEST(manager.getMutableCompositeType(runtime.getIntegerType()->getId()) == nullptr);
    BOOST_TEST(manager.getMutableCompositeType(TypeId::INVALID) == nullptr);
    BOOST_CHECK_THROW(manager.finalizeCompositeFieldLayout(TypeId::INVALID), NomadException);
    BOOST_CHECK_THROW(manager.finalizeCompositeFieldLayout(runtime.getIntegerType()->getId()), NomadException);
    const auto classId = runtime.registerClass("Class", ClassMode::Closed);
    const auto* classType = manager.getTypeByName("Class")->asClassType();
    BOOST_TEST(manager.getMutableClassType(classType) == classType);
    const auto otherOwner = Runtime::create();
    auto& other = *otherOwner;
    const auto* foreignClassType = other.getStringType()->asClassType();
    BOOST_REQUIRE(foreignClassType != nullptr);
    BOOST_TEST(manager.getMutableClassType(foreignClassType) == nullptr);
    BOOST_TEST(manager.getMutableClassType(nullptr) == nullptr);
    runtime.getTypeManager().finalizeCompositeFieldLayout(classId);
    BOOST_TEST(classType->isFieldLayoutFinalized());
}

BOOST_AUTO_TEST_CASE(type_descriptors_outlive_runtime_owned_value_cleanup) {
    bool destroyed = false;
    NomadIndex released = 0;
    {
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        const auto id = runtime.registerClass<LifetimeType>(
            "Lifetime", ClassMode::Closed, destroyed, released
        );
        BOOST_REQUIRE(id.isValid());
        const auto* type = runtime.getTypeManager().getTypeByName("Lifetime");
        RuntimeValue value;
        BOOST_REQUIRE(runtime.registerConstant("owned", value, type).isValid());
        auto context = std::make_unique<SimpleVariableContext>();
        const auto variableId = context->registerVariable("held", type);
        context->setValue(variableId, value);
        runtime.registerVariableContext("lifetime", "lifetime.", std::move(context));
        BOOST_TEST(!destroyed);
        released = 0;
    }
    BOOST_TEST(destroyed);
    BOOST_TEST(released >= 2U);
}

BOOST_AUTO_TEST_CASE(script_property_apis_enforce_owner_categories_and_value_contracts) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto otherOwner = Runtime::create();
    auto& other = *otherOwner;
    auto& manager = runtime.getTypeManager();
    const auto classId = runtime.registerClass("Fields", ClassMode::Closed);
    const auto structId = runtime.registerStruct("Record");
    BOOST_REQUIRE(classId.isValid() && structId.isValid());
    BOOST_TEST(manager.registerScriptClassVariable(structId, "wrong", runtime.getIntegerType()).isInvalid());
    BOOST_TEST(manager.registerScriptStructVariable(classId, "wrong", runtime.getIntegerType()).isInvalid());
    for (const auto ownerId : {classId, structId}) {
        const auto registerField = [&](const TypeId id, const NomadString& name, const Type* valueType) {
            return ownerId == classId ?
                manager.registerScriptClassVariable(id, name, valueType) :
                manager.registerScriptStructVariable(id, name, valueType);
        };
        BOOST_TEST(registerField(TypeId::INVALID, "value", runtime.getIntegerType()).isInvalid());
        BOOST_TEST(registerField(runtime.getIntegerType()->getId(), "value", runtime.getIntegerType()).isInvalid());
        const auto reservedId = manager.reserveTypeId();
        BOOST_TEST(registerField(reservedId, "value", runtime.getIntegerType()).isInvalid());
        BOOST_TEST(registerField(ownerId, "value", nullptr).isInvalid());
        BOOST_TEST(registerField(ownerId, "value", other.getIntegerType()).isInvalid());
        BOOST_TEST(registerField(ownerId, "value", runtime.getVoidType()).isInvalid());
        BOOST_REQUIRE(runtime.getFunctionNameType()->isInternal());
        BOOST_TEST(registerField(ownerId, "value", runtime.getFunctionNameType()).isInvalid());
        const auto* owner = manager.getType(ownerId).value()->asCompositeType();
        BOOST_TEST(owner->getVariableCount() == 0U);
        const auto fieldId = registerField(ownerId, "value", runtime.getIntegerType());
        BOOST_REQUIRE(fieldId.isValid());
        const auto* property = runtime.getVariable(fieldId);
        BOOST_REQUIRE(property != nullptr);
        BOOST_TEST(property->getOwnerType() == owner);
        BOOST_TEST(property->getValueType() == runtime.getIntegerType());
        BOOST_TEST(!property->hasExplicitInitializer());
        BOOST_TEST(registerField(ownerId, "value", runtime.getIntegerType()) == fieldId);
        BOOST_TEST(registerField(ownerId, "value", runtime.getFloatType()).isInvalid());
        BOOST_TEST(owner->getVariableCount() == 1U);
        BOOST_TEST(owner->getFieldIndex(fieldId) == 0U);
        manager.finalizeCompositeFieldLayout(ownerId);
        BOOST_TEST(registerField(ownerId, "later", runtime.getIntegerType()).isInvalid());
        BOOST_TEST(registerField(ownerId, "value", runtime.getIntegerType()) == fieldId);
        BOOST_TEST(owner->getVariableCount() == 1U);
        BOOST_TEST(owner->getFieldOffset(fieldId) == 0U);
        BOOST_TEST(owner->getFieldStorageSize() == 1U);
        runtime.setVariableHasExplicitInitializer(fieldId, true);
        BOOST_TEST(property->hasExplicitInitializer());
    }
}

BOOST_AUTO_TEST_CASE(script_field_registration_does_not_validate_identifier_syntax) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    const auto classId = runtime.registerClass("Fields", ClassMode::Closed);
    const auto structId = runtime.registerStruct("Record");
    for (const auto* name : {"", "invalid.name", "1field", "bad name", "field@hidden", "not-a-field"}) {
        const auto classField = manager.registerScriptClassVariable(classId, name, runtime.getIntegerType());
        const auto structField = manager.registerScriptStructVariable(structId, name, runtime.getIntegerType());
        BOOST_REQUIRE(classField.isValid() && structField.isValid());
        BOOST_TEST(runtime.getVariable(classField)->getName() == name);
        BOOST_TEST(runtime.getVariable(structField)->getName() == name);
        BOOST_TEST(runtime.getTypeManager().registerScriptClassVariable(classId, name, runtime.getIntegerType()) == classField);
        BOOST_TEST(runtime.getTypeManager().registerScriptStructVariable(structId, name, runtime.getIntegerType()) == structField);
    }
}

BOOST_AUTO_TEST_CASE(script_fields_reject_native_and_script_member_collisions) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    const auto classId = runtime.registerClass("Members", ClassMode::Opened);
    BOOST_REQUIRE(classId.isValid());
    const auto* owner = manager.getTypeByName("Members")->asClassType();
    const auto nativeProperty = runtime.registerNativeClassProperty(classId, {
        .valueType = runtime.getIntegerType(),
        .name = "nativeProperty",
        .getter = [](VirtualMachine*, RuntimeValue&) {}
    });
    const auto nativeMethod = runtime.registerNativeClassMethod(classId, {
        .name = "nativeMethod",
        .parameters = {},
        .returnTypeId = runtime.getVoidType()->getId(),
        .function = [](VirtualMachine*) {},
        .documentation = ""
    });
    const auto scriptMethod = runtime.registerScriptClassMethod(classId, "scriptMethod", {}, "", "");
    BOOST_REQUIRE(nativeProperty.isValid() && nativeMethod.isValid() && scriptMethod.isValid());
    const auto unindexedMethod = runtime.registerMethod(
        manager.getMutableCompositeType(classId),
        std::make_unique<NativeMethod>(
            runtime.getNextCallableId(),
            "unindexedMethod",
            owner,
            [](VirtualMachine*) {},
            std::vector<Parameter>{},
            runtime.getVoidType(),
            ""
        )
    );
    BOOST_REQUIRE(unindexedMethod.isValid());
    auto& logger = log::getLogger();
    logger.flush();
    const auto previousLevel = logger.getLogLevel();
    MemorySinkConfiguration sinkConfiguration;
    sinkConfiguration.level = LogLevel::Debug;
    const auto sinkId = logger.createMemorySink(sinkConfiguration);
    BOOST_SCOPE_EXIT_ALL(&) {
        logger.removeSink(sinkId);
        logger.setLogLevel(previousLevel);
    };

    logger.setLogLevel(LogLevel::Debug);
    auto* sink = static_cast<MemorySink*>(logger.getSink(sinkId));
    BOOST_REQUIRE(sink != nullptr);
    const auto nextVariableId = manager.getNextMemberVariableId();
    for (const auto* name : {"nativeProperty", "nativeMethod", "scriptMethod", "unindexedMethod"}) {
        sink->clear();
        BOOST_TEST(manager.registerScriptClassVariable(classId, name, runtime.getIntegerType()).isInvalid());
        BOOST_TEST(manager.getNextMemberVariableId() == nextVariableId);
        logger.flush();
        BOOST_REQUIRE(sink->getEntries().size() == 1U);
        BOOST_TEST((sink->getEntries().front().level == LogLevel::Error));
        if (NomadStringView{name} != "nativeProperty") {
            BOOST_TEST(sink->getEntries().front().message.find(
                "Cannot register variable: invalid owner, value type, duplicate definition, or finalized layout"
            ) != NomadString::npos);
        }
    }

    BOOST_TEST(owner->getVariableCount() == 0U);
    BOOST_TEST(owner->getPropertyCount() == 1U);
    BOOST_TEST(owner->getFieldStorageSize() == 0U);
    BOOST_TEST(runtime.getNativeProperty(nativeProperty) != nullptr);
    const auto fieldId = manager.registerScriptClassVariable(classId, "stored", runtime.getIntegerType());
    BOOST_REQUIRE(fieldId.isValid());
    BOOST_TEST(runtime.registerNativeClassProperty(classId, {
        .valueType = runtime.getIntegerType(),
        .name = "stored",
        .getter = [](VirtualMachine*, RuntimeValue&) {}
    }).isInvalid());
    BOOST_TEST(owner->getVariableCount() == 1U);
    BOOST_TEST(owner->getFieldIndex(fieldId) == 0U);
}

BOOST_AUTO_TEST_CASE(native_member_registration_does_not_validate_identifier_syntax) {
    for (const auto* name : {"", "invalid.name", "1member", "bad name", "member@hidden"}) {
        const auto methodRuntimeOwner = Runtime::create();
        auto& methodRuntime = *methodRuntimeOwner;
        const auto methodOwner = methodRuntime.registerClass("Methods", ClassMode::Closed);
        const auto methodId = methodRuntime.registerNativeClassMethod(methodOwner, {
            .name = name,
            .parameters = {},
            .returnTypeId = methodRuntime.getVoidType()->getId(),
            .function = [](VirtualMachine*) {},
            .documentation = ""
        });
        BOOST_REQUIRE(methodId.isValid());
        BOOST_TEST(methodRuntime.getNativeMethod(methodId)->getShortName() == name);
        const auto propertyRuntimeOwner = Runtime::create();
        auto& propertyRuntime = *propertyRuntimeOwner;
        const auto propertyOwner = propertyRuntime.registerClass("Properties", ClassMode::Closed);
        const auto propertyId = propertyRuntime.registerNativeClassProperty(propertyOwner, {
            .valueType = propertyRuntime.getIntegerType(),
            .name = name,
            .getter = [](VirtualMachine*, RuntimeValue&) {}
        });
        BOOST_REQUIRE(propertyId.isValid());
        BOOST_TEST(propertyRuntime.getProperty(propertyId)->getName() == name);
    }
}

BOOST_AUTO_TEST_CASE(explicit_script_fields_support_nested_and_empty_struct_storage) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    const auto emptyId = runtime.registerStruct("Empty");
    const auto pointId = runtime.registerStruct("Point");
    const auto classId = runtime.registerClass("Player", ClassMode::Closed);
    const auto* empty = manager.getTypeByName("Empty");
    const auto* point = manager.getTypeByName("Point");
    const auto x = manager.registerScriptStructVariable(pointId, "x", runtime.getFloatType());
    const auto y = manager.registerScriptStructVariable(pointId, "y", runtime.getFloatType());
    const auto emptyField = manager.registerScriptStructVariable(pointId, "empty", empty);
    const auto name = manager.registerScriptClassVariable(classId, "name", runtime.getStringType());
    const auto location = manager.registerScriptClassVariable(classId, "location", point);
    BOOST_REQUIRE(x.isValid() && y.isValid() && emptyField.isValid() && name.isValid() && location.isValid());
    const auto* owner = manager.getTypeByName("Player")->asClassType();
    manager.finalizeCompositeFieldLayout(classId);
    BOOST_TEST(empty->getSize() == 0U);
    BOOST_TEST(point->getSize() == 2U);
    BOOST_TEST(point->asStructType()->getFieldIndex(emptyField) == 2U);
    BOOST_TEST(point->asStructType()->getFieldOffset(emptyField) == 2U);
    BOOST_TEST(owner->getFieldOffset(location) == 1U);
    BOOST_TEST(owner->getFieldStorageSize() == 3U);
    BOOST_TEST(owner->getSize() == 1U);
    BOOST_TEST(owner->getVariableCount() == 2U);
}

BOOST_AUTO_TEST_CASE(class_callables_share_runtime_ids_without_changing_layout_or_running_callbacks) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    const auto ownerId = runtime.registerClass("CallableOwner", ClassMode::Closed);
    const auto createdId = runtime.registerClass("Created", ClassMode::Closed);
    const auto* owner = manager.getTypeByName("CallableOwner")->asClassType();
    BOOST_REQUIRE(manager.registerScriptClassVariable(ownerId, "value", runtime.getIntegerType()).isValid());
    manager.finalizeCompositeFieldLayout(ownerId);
    const auto before = runtime.getCallableCount();
    auto callbacks = 0;
    const NativeMethodDefinition methodDefinition{
        .name = "managedMethod",
        .parameters = {},
        .returnTypeId = runtime.getVoidType()->getId(),
        .function = [&](VirtualMachine*) { ++callbacks; },
        .documentation = "Managed method."
    };
    const NativeConstructorDefinition constructorDefinition{
        .parameters = {},
        .function = [&](VirtualMachine*) { ++callbacks; },
        .documentation = "Managed constructor."
    };
    const auto methodId = runtime.registerNativeClassMethod(ownerId, methodDefinition);
    const auto constructorId = runtime.registerNativeClassConstructor(ownerId, createdId, constructorDefinition);
    const auto scriptMethodId = runtime.registerScriptClassMethod(ownerId, "scriptMethod", {}, "owner.nomad", "return 1");
    const auto scriptConstructorId = runtime.registerScriptClassConstructor(ownerId,
        {defParameter("value", runtime.getIntegerType(), "")}, "owner.nomad", "this.value = value");
    BOOST_REQUIRE(methodId.isValid() && constructorId.isValid() && scriptMethodId.isValid() && scriptConstructorId.isValid());
    BOOST_TEST(runtime.getCallableCount() == before + 4);
    for (const auto id : {methodId, constructorId, scriptMethodId, scriptConstructorId}) {
        BOOST_TEST(runtime.getFunction(id) == nullptr);
        BOOST_TEST(runtime.getCallable(id) != nullptr);
    }
    BOOST_TEST(runtime.getNativeMethod(methodId)->getClassType() == owner);
    BOOST_TEST(runtime.getNativeConstructor(constructorId)->getConstructedType() == manager.getTypeByName("Created"));
    BOOST_TEST(runtime.getNativeConstructor(constructorId)->getReturnType() == manager.getTypeByName("Created"));
    BOOST_TEST(!runtime.getNativeConstructor(constructorId)->getCallStorageLayout().receiverOffset.has_value());
    BOOST_TEST(runtime.getNativeConstructor(constructorId)->getClassType() == owner);
    BOOST_TEST(runtime.getNativeMemberId(owner, "managedMethod").value() == MemberReference{methodId});
    BOOST_TEST(runtime.getNativeMemberOverloadCount("managedMethod") == 1U);
    BOOST_TEST(runtime.getScriptCallable(scriptMethodId)->getSourceCode() == "return 1");
    BOOST_TEST(runtime.getScriptCallable(scriptConstructorId)->getPath() == "owner.nomad");
    BOOST_TEST(owner->getMethods().size() == 2U);
    BOOST_TEST(owner->getConstructors().size() == 2U);
    BOOST_TEST(owner->getFieldStorageSize() == 1U);
    BOOST_TEST(callbacks == 0);
    BOOST_CHECK_THROW(runtime.catalogNativeMethod(methodId), NomadException);
    BOOST_CHECK_THROW(runtime.catalogNativeMethod(scriptMethodId), NomadException);
    BOOST_CHECK_THROW(runtime.catalogNativeMethod(constructorId), NomadException);
    BOOST_CHECK_THROW(runtime.catalogNativeMethod(CallableId::INVALID), NomadException);
    BOOST_TEST(runtime.registerNativeClassMethod(ownerId, methodDefinition).isInvalid());
    BOOST_TEST(runtime.registerNativeClassConstructor(ownerId, createdId, constructorDefinition).isInvalid());
    BOOST_TEST(runtime.registerScriptClassMethod(ownerId, "scriptMethod", {}, "", "").isInvalid());
    BOOST_TEST(runtime.registerScriptClassConstructor(ownerId,
        {defParameter("value", runtime.getIntegerType(), "")}, "", "").isInvalid());
    BOOST_TEST(runtime.getCallableCount() == before + 4);
    runtime.getNativeMethod(methodId)->getFn()(nullptr);
    runtime.getNativeConstructor(constructorId)->getFn()(nullptr);
    BOOST_TEST(callbacks == 2);
}

BOOST_AUTO_TEST_CASE(class_callable_registration_rejects_invalid_owners_and_constructor_definitions) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    const auto ownerId = runtime.registerClass("ConstructorOwner", ClassMode::Closed);
    const auto structId = runtime.registerStruct("NotAClass");
    NativeConstructorDefinition definition{
        .parameters = {},
        .function = [](VirtualMachine*) {},
        .documentation = ""
    };
    const auto before = runtime.getCallableCount();
    for (const auto invalidId : {TypeId::INVALID, structId, runtime.getIntegerType()->getId(), manager.reserveTypeId()}) {
        BOOST_TEST(runtime.registerNativeClassConstructor(invalidId, definition).isInvalid());
        BOOST_TEST(runtime.registerNativeClassConstructor(ownerId, invalidId, definition).isInvalid());
        BOOST_TEST(runtime.registerScriptClassConstructor(invalidId, {}, "", "").isInvalid());
        BOOST_TEST(runtime.registerScriptClassMethod(invalidId, "method", {}, "", "").isInvalid());
        BOOST_TEST(runtime.registerNativeClassMethod(invalidId, {
            .name = "method",
            .parameters = {},
            .returnTypeId = runtime.getVoidType()->getId(),
            .function = [](VirtualMachine*) {},
            .documentation = ""
        }).isInvalid());
    }
    definition.function = {};
    BOOST_TEST(runtime.registerNativeClassConstructor(ownerId, definition).isInvalid());
    definition.function = [](VirtualMachine*) {};
    for (const auto invalidId : {TypeId::INVALID, runtime.getVoidType()->getId()}) {
        definition.parameters = {{invalidId, "value", ""}};
        BOOST_TEST(runtime.registerNativeClassConstructor(ownerId, definition).isInvalid());
    }
    BOOST_TEST(runtime.getCallableCount() == before);
    definition.parameters = {};
    const auto id = runtime.registerNativeClassConstructor(ownerId, definition);
    BOOST_REQUIRE(id.isValid());
    BOOST_TEST(runtime.getNativeConstructor(id)->getConstructedType() == manager.getTypeByName("ConstructorOwner"));
    BOOST_TEST(runtime.registerNativeClassConstructor(ownerId, definition).isInvalid());
    BOOST_TEST(runtime.getCallableCount() == before + 1);
}

BOOST_AUTO_TEST_CASE(class_registration_preflight_returns_invalid_ids_without_logging) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    BOOST_REQUIRE(runtime.registerClass("Existing", ClassMode::Closed).isValid());
    BOOST_REQUIRE(runtime.registerHub("Reserved", HubMode::Opened).isValid());
    const auto typeCount = manager.getTypeCount();
    auto& logger = log::getLogger();
    logger.flush();
    const auto previousLevel = logger.getLogLevel();
    MemorySinkConfiguration sinkConfiguration;
    sinkConfiguration.level = LogLevel::Debug;
    const auto sinkId = logger.createMemorySink(sinkConfiguration);
    BOOST_SCOPE_EXIT_ALL(&) {
        logger.removeSink(sinkId);
        logger.setLogLevel(previousLevel);
    };

    logger.setLogLevel(LogLevel::Debug);
    auto* sink = static_cast<MemorySink*>(logger.getSink(sinkId));
    BOOST_REQUIRE(sink != nullptr);
    BOOST_TEST(runtime.registerClass("", ClassMode::Closed).isInvalid());
    BOOST_TEST(runtime.registerClass("InvalidMode", static_cast<ClassMode>(0)).isInvalid());
    BOOST_TEST(runtime.registerClass("Existing", ClassMode::Closed).isInvalid());
    BOOST_TEST(runtime.registerClass("Reserved", ClassMode::Closed).isInvalid());
    BOOST_TEST(manager.getTypeCount() == typeCount);
    logger.flush();
    BOOST_TEST(sink->getEntries().empty());
}

BOOST_AUTO_TEST_CASE(class_publication_conflicts_return_invalid_ids_without_logging) {
    for (const auto createHubConflict : {false, true}) {
        auto destroyed = false;
        const auto runtimeOwner = Runtime::create();
        auto& runtime = *runtimeOwner;
        auto& manager = runtime.getTypeManager();
        const NomadString name = createHubConflict ? "HubConflict" : "TypeConflict";
        TypeId reservedId;
        TypeId conflictingTypeId;
        HubId conflictingHubId;
        auto& logger = log::getLogger();
        logger.flush();
        const auto previousLevel = logger.getLogLevel();
        MemorySinkConfiguration sinkConfiguration;
        sinkConfiguration.level = LogLevel::Debug;
        const auto sinkId = logger.createMemorySink(sinkConfiguration);
        BOOST_SCOPE_EXIT_ALL(&) {
            logger.removeSink(sinkId);
            logger.setLogLevel(previousLevel);
        };

        logger.setLogLevel(LogLevel::Debug);
        auto* sink = static_cast<MemorySink*>(logger.getSink(sinkId));
        BOOST_REQUIRE(sink != nullptr);
        const auto id = runtime.registerClass<nomad::test::ReentrantRegistrationType>(
            name,
            ClassMode::Closed,
            [&](Runtime* owner, const TypeId candidateId, const NomadString& registeredName) {
                reservedId = candidateId;
                BOOST_TEST(!owner->getType(candidateId).has_value());
                if (createHubConflict) {
                    conflictingHubId = owner->registerHub(registeredName, HubMode::Opened);
                    BOOST_REQUIRE(conflictingHubId.isValid());
                } else {
                    conflictingTypeId = owner->registerClass(registeredName, ClassMode::Closed);
                    BOOST_REQUIRE(conflictingTypeId.isValid());
                }
            },
            destroyed
        );
        BOOST_TEST(id.isInvalid());
        BOOST_TEST(destroyed);
        BOOST_REQUIRE(reservedId.isValid());
        BOOST_TEST(!manager.getType(reservedId).has_value());
        if (createHubConflict) {
            BOOST_TEST(runtime.getHubId(name) == conflictingHubId);
            BOOST_TEST(manager.getTypeId(name).isInvalid());
        } else {
            BOOST_TEST(manager.getTypeId(name) == conflictingTypeId);
            BOOST_TEST(conflictingTypeId != reservedId);
        }

        logger.flush();
        BOOST_TEST(sink->getEntries().empty());
    }
}

BOOST_AUTO_TEST_CASE(runtime_type_registration_publishes_hub_members_and_rejects_conflicts) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    const auto hubId = runtime.registerHub("types", HubMode::Closed);
    BOOST_REQUIRE(hubId.isValid());
    const auto classId = runtime.registerClass("types.Player", ClassMode::Opened, "Player documentation.");
    const auto structId = runtime.registerStruct("types.Point", "Point documentation.");
    BOOST_REQUIRE(classId.isValid() && structId.isValid());
    const auto* classType = manager.getTypeByName("types.Player");
    const auto* structType = manager.getTypeByName("types.Point");
    BOOST_TEST(classType->getDocumentation() == "Player documentation.");
    BOOST_TEST(structType->getDocumentation() == "Point documentation.");
    BOOST_TEST(classType->asClassType()->isOpen());
    BOOST_TEST(structType->asStructType() != nullptr);
    BOOST_TEST(std::get<const Type*>(*runtime.getHub(hubId)->getMember("Player")) == classType);
    BOOST_TEST(std::get<const Type*>(*runtime.getHub(hubId)->getMember("Point")) == structType);
    BOOST_REQUIRE(runtime.registerHubConstant(hubId, "constant",
        RuntimeValue(NomadInteger{1}), runtime.getIntegerType()).isValid());
    BOOST_REQUIRE(runtime.registerHubVariable(hubId, "variable").isValid());
    BOOST_REQUIRE(runtime.registerHubScriptFunction(hubId, "function", "", "").isValid());
    const auto count = manager.getTypeCount();
    for (const auto* name : {"", "int", "types", "types.Player", "types.Point",
        "types.constant", "types.variable", "types.function"}) {
        BOOST_TEST(runtime.registerClass(name, ClassMode::Closed).isInvalid());
        BOOST_TEST(runtime.registerStruct(name).isInvalid());
    }
    BOOST_TEST(runtime.registerClass("types.Invalid", static_cast<ClassMode>(0)).isInvalid());
    BOOST_TEST(manager.getTypeCount() == count);
    BOOST_TEST(runtime.registerClass("types.Player", ClassMode::Opened).isInvalid());
    BOOST_TEST(runtime.registerStruct("types.Point").isInvalid());
    BOOST_TEST(runtime.getTypeByName("types.Player") == classType);
    BOOST_TEST(runtime.getTypeByName("types.Point") == structType);
    const auto lateId = runtime.registerStruct("late.Record");
    BOOST_REQUIRE(lateId.isValid());
    const auto* late = manager.getTypeByName("late.Record");
    const auto lateHub = runtime.registerHub("late", HubMode::Opened);
    BOOST_REQUIRE(lateHub.isValid());
    BOOST_TEST(std::get<const Type*>(*runtime.getHub(lateHub)->getMember("Record")) == late);
}

BOOST_AUTO_TEST_CASE(full_type_registration_validates_reservations_and_namespace_before_publication) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto otherOwner = Runtime::create();
    auto& other = *otherOwner;
    auto& manager = runtime.getTypeManager();
    const auto hubId = runtime.registerHub("catalog", HubMode::Opened);
    BOOST_REQUIRE(hubId.isValid());
    const auto id = manager.reserveTypeId();
    BOOST_TEST(runtime.registerType(nullptr).isInvalid());
    BOOST_TEST(runtime.registerType(std::make_unique<ClassType>(
        &other, id, "catalog.Foreign", ClassMode::Closed)).isInvalid());
    BOOST_TEST(runtime.registerType(std::make_unique<ClassType>(
        &runtime, TypeId::INVALID, "catalog.Invalid", ClassMode::Closed)).isInvalid());
    BOOST_TEST(runtime.getHub(hubId)->getMembers().empty());
    auto type = std::make_unique<ClassType>(&runtime, id, "catalog.Registered", ClassMode::Closed);
    const auto* original = type.get();
    BOOST_REQUIRE(runtime.registerType(std::move(type)).isValid());
    BOOST_TEST(*manager.getType(id) == original);
    BOOST_TEST(std::get<const Type*>(*runtime.getHub(hubId)->getMember("Registered")) == original);
    BOOST_TEST(runtime.registerType(std::make_unique<ClassType>(
        &runtime, id, "catalog.Replacement", ClassMode::Closed)).isInvalid());
    BOOST_TEST(runtime.getHub(hubId)->getMember("Replacement") == nullptr);
    BOOST_CHECK_THROW(runtime.publishTypeHub(*original), NomadException);
    const auto unusedId = manager.reserveTypeId();
    BOOST_TEST(runtime.registerType(std::make_unique<ClassType>(
        &runtime, unusedId, "catalog.Registered", ClassMode::Closed)).isInvalid());
    BOOST_TEST(!manager.getType(unusedId).has_value());
    BOOST_TEST(std::get<const Type*>(*runtime.getHub(hubId)->getMember("Registered")) == original);
    BOOST_TEST(runtime.registerType(std::make_unique<ClassType>(
        &runtime, unusedId, "catalog", ClassMode::Closed)).isInvalid());
    BOOST_TEST(!manager.getType(unusedId).has_value());
    BOOST_TEST(!runtime.canRegisterTypeName("catalog"));
    BOOST_TEST(!runtime.canRegisterTypeName("catalog.Registered"));
    BOOST_TEST(runtime.canRegisterTypeName("catalog.Available"));
}

BOOST_AUTO_TEST_CASE(parameterized_families_keep_templates_namespace_and_specialization_identity) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    const auto hubId = runtime.registerHub("families", HubMode::Closed);
    BOOST_REQUIRE(hubId.isValid());
    auto factoryCalls = 0;
    auto initializerCalls = 0;
    BOOST_REQUIRE(runtime.registerParameterizedType("families.Box", 1,
        [&](Runtime* owner, TypeId id, const std::vector<const Type*>& arguments) {
            ++factoryCalls;
            BOOST_TEST(owner == &runtime);
            BOOST_TEST(!manager.getType(id).has_value());
            return std::make_unique<ClassType>(owner, id,
                "families.Box<" + arguments.front()->getTypeName() + ">", ClassMode::Closed, arguments);
        },
        [&](Runtime* owner, TypeId id) {
            ++initializerCalls;
            BOOST_TEST(owner == &runtime);
            BOOST_TEST(manager.getType(id).has_value());
            const auto* type = manager.getType(id).value();
            const auto name = type->getTypeName().substr(NomadString{"families."}.size());
            const auto* member = runtime.getHub(hubId)->getMember(name);
            BOOST_REQUIRE(member != nullptr);
            BOOST_TEST(std::get<const Type*>(*member) == type);
        }
    ));
    BOOST_TEST(manager.getParameterizedTypeArgumentCount("families.Box").value() == 1U);
    BOOST_TEST(runtime.getTypeManager().getParameterizedTypeArgumentCount("families.Box").value() == 1U);
    BOOST_TEST(std::get<HubTypeFamily>(*runtime.getHub(hubId)->getMember("Box")).argumentCount == 1U);
    BOOST_REQUIRE(manager.registerConstructorTemplate("families.Box",
        {defTemplateParameter("value", TypeParameterIndex{0}, "")}));
    BOOST_TEST(runtime.getTypeManager().getConstructorTemplate("families.Box")->size() == 1U);
    const auto inferred = manager.inferConstructorTypeArguments("families.Box", {runtime.getIntegerType()});
    BOOST_REQUIRE(inferred.isResolved());
    BOOST_TEST(inferred.typeArguments.front() == runtime.getIntegerType());
    BOOST_REQUIRE(runtime.registerMemberTemplate("families.Box", "managedValue", MemberType::Property));
    BOOST_TEST(manager.getMemberTemplateSignature("families.Box", "managedValue").has_value());
    BOOST_TEST(runtime.getMemberSignature("managedValue").has_value());
    const auto* integerBox = manager.getParameterizedType("families.Box", {runtime.getIntegerType()});
    BOOST_REQUIRE(integerBox != nullptr);
    BOOST_TEST(runtime.getTypeManager().getParameterizedType("families.Box", {runtime.getIntegerType()}) == integerBox);
    BOOST_TEST(factoryCalls == 1);
    BOOST_TEST(initializerCalls == 1);
    const auto* floatBox = manager.getParameterizedType("families.Box", {runtime.getFloatType()});
    BOOST_REQUIRE(floatBox != nullptr);
    BOOST_TEST(floatBox != integerBox);
    BOOST_TEST(factoryCalls == 2);
    BOOST_TEST(initializerCalls == 2);
    std::vector<NomadString> names{"existing"};
    manager.getParameterizedTypeNames(names);
    BOOST_TEST(names.front() == "existing");
    const auto containsBoxFamily = std::ranges::find(names, "families.Box") != names.end();
    BOOST_TEST(containsBoxFamily);
    BOOST_CHECK_THROW(runtime.publishTypeFamilyHub("families.Box", 2), NomadException);
    BOOST_CHECK_THROW(runtime.publishTypeFamilyHub("families.Box", 1), NomadException);
    BOOST_CHECK_THROW(runtime.publishTypeFamilyHub("Missing", 1), NomadException);
    BOOST_TEST(manager.getParameterizedType("families.Box", {}) == nullptr);
    BOOST_TEST(!manager.registerConstructorTemplate("families.Box", {}));
    BOOST_TEST(!runtime.registerMemberTemplate("families.Box", "managedValue", MemberType::Property));
    BOOST_TEST(!runtime.registerMemberTemplate("Missing", "absent", MemberType::Property));
    BOOST_TEST(!manager.getMemberTemplateSignature("Missing", "absent").has_value());
    const auto lateFactory = [](Runtime* owner, TypeId id, const std::vector<const Type*>& arguments) {
        return std::make_unique<ClassType>(owner, id, "late.Box<int>", ClassMode::Closed, arguments);
    };
    BOOST_REQUIRE(runtime.registerParameterizedType("late.Box", 1, lateFactory));
    const auto lateHub = runtime.registerHub("late", HubMode::Opened);
    BOOST_REQUIRE(lateHub.isValid());
    BOOST_TEST(std::get<HubTypeFamily>(*runtime.getHub(lateHub)->getMember("Box")).argumentCount == 1U);
}

BOOST_AUTO_TEST_CASE(public_family_namespace_conflicts_reject_the_descriptor_before_initialization) {
    auto destroyed = false;
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto hubId = runtime.registerHub("families", HubMode::Opened);
    BOOST_REQUIRE(hubId.isValid());
    TypeId reservedId;
    ConstantId conflictId;
    auto initializerCalls = 0;
    BOOST_REQUIRE(runtime.registerParameterizedType(
        "families.Box",
        1,
        [&](Runtime* owner, const TypeId id, const std::vector<const Type*>&) {
            reservedId = id;

            return std::make_unique<nomad::test::ReentrantRegistrationType>(
                owner,
                id,
                "families.Box<int>",
                ClassMode::Closed,
                [&](Runtime* active, TypeId, const NomadString&) {
                    conflictId = active->registerHubConstant(
                        hubId, "Box<int>", RuntimeValue{NomadInteger{42}}, active->getIntegerType()
                    );
                    BOOST_REQUIRE(conflictId.isValid());
                },
                destroyed
            );
        },
        [&](Runtime*, TypeId) { ++initializerCalls; }
    ));
    BOOST_TEST(runtime.getTypeManager().getParameterizedType("families.Box", {runtime.getIntegerType()}) == nullptr);
    BOOST_REQUIRE(reservedId.isValid());
    BOOST_TEST(!runtime.getType(reservedId).has_value());
    BOOST_TEST(destroyed);
    BOOST_TEST(initializerCalls == 0);
    const auto* member = runtime.getHub(hubId)->getMember("Box<int>");
    BOOST_REQUIRE(member != nullptr);
    BOOST_TEST(std::get<ConstantId>(*member) == conflictId);
}

BOOST_AUTO_TEST_CASE(struct_method_registration_shares_catalogs_and_preserves_owner_category_checks) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto structId = runtime.registerStruct("MethodStruct");
    const auto classId = runtime.registerClass("MethodClass", ClassMode::Closed);
    const auto* type = runtime.getTypeByName("MethodStruct");
    const auto definition = NativeMethodDefinition{
        .name = "structMethod",
        .parameters = {{runtime.getIntegerType()->getId(), "number", ""}},
        .returnTypeId = runtime.getIntegerType()->getId(),
        .function = [](VirtualMachine*) {},
        .documentation = "Struct method."
    };
    const auto before = runtime.getCallableCount();
    BOOST_TEST(runtime.registerNativeClassMethod(structId, definition).isInvalid());
    BOOST_TEST(runtime.registerNativeStructMethod(classId, definition).isInvalid());
    BOOST_TEST(runtime.registerScriptClassMethod(structId, "scriptMethod", {}, "", "").isInvalid());
    BOOST_TEST(runtime.registerScriptStructMethod(classId, "scriptMethod", {}, "", "").isInvalid());
    BOOST_TEST(runtime.registerNativeStructMethod(runtime.getIntegerType()->getId(), definition).isInvalid());
    BOOST_TEST(runtime.registerScriptStructMethod(TypeId::INVALID, "scriptMethod", {}, "", "").isInvalid());
    BOOST_TEST(runtime.getCallableCount() == before);
    const auto nativeId = runtime.registerNativeStructMethod(structId, definition);
    const auto scriptId = runtime.registerScriptStructMethod(structId, "scriptMethod",
        {defParameter("number", runtime.getIntegerType(), "")}, "struct.nomad", "return number");
    BOOST_REQUIRE(nativeId.isValid());
    BOOST_REQUIRE(scriptId.isValid());
    BOOST_TEST(runtime.getNativeMethod(nativeId)->getClassType() == type);
    BOOST_TEST(runtime.getScriptCallable(scriptId)->getClassType() == type);
    BOOST_TEST(runtime.getNativeMemberId(type, "structMethod").value() == MemberReference{nativeId});
    BOOST_TEST(runtime.resolveMethod(type, "structMethod", {runtime.getIntegerType()}).id == nativeId);
    BOOST_TEST(runtime.resolveMethod(type, "scriptMethod", {runtime.getIntegerType()}).id == scriptId);
    BOOST_TEST(type->asCompositeType()->getMethods().size() == 2U);
    BOOST_CHECK_THROW(runtime.catalogNativeMethod(nativeId), NomadException);
    BOOST_TEST(runtime.registerNativeStructMethod(structId, definition).isInvalid());
    BOOST_TEST(runtime.registerScriptStructMethod(structId, "scriptMethod",
        {defParameter("number", runtime.getIntegerType(), "")}, "", "").isInvalid());
    auto invalid = definition;
    invalid.name = "invalidStructMethod";
    invalid.returnTypeId = TypeId::INVALID;
    BOOST_TEST(runtime.registerNativeStructMethod(structId, invalid).isInvalid());
    invalid.returnTypeId = definition.returnTypeId;
    invalid.function = {};
    BOOST_TEST(runtime.registerNativeStructMethod(structId, invalid).isInvalid());
    BOOST_TEST(runtime.getCallableCount() == before + 2);
}

BOOST_AUTO_TEST_CASE(struct_constructor_registration_uses_void_borrowed_destination_metadata) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto structId = runtime.registerStruct("ConstructedStruct");
    const auto emptyId = runtime.registerStruct("ConstructedEmpty");
    const auto classId = runtime.registerClass("ConstructorClass", ClassMode::Closed);
    const auto* type = runtime.getTypeByName("ConstructedStruct");
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(structId, "number", runtime.getIntegerType()).isValid());
    BOOST_REQUIRE(runtime.getTypeManager().registerScriptStructVariable(structId, "text", runtime.getStringType()).isValid());
    runtime.getTypeManager().finalizeCompositeFieldLayout(structId);
    runtime.getTypeManager().finalizeCompositeFieldLayout(emptyId);
    auto calls = 0;
    const auto definition = NativeConstructorDefinition{
        .parameters = {{runtime.getIntegerType()->getId(), "number", ""}},
        .function = [&](VirtualMachine*) { ++calls; },
        .documentation = "Struct construction."
    };
    const auto before = runtime.getCallableCount();
    BOOST_TEST(runtime.registerNativeClassConstructor(structId, definition).isInvalid());
    BOOST_TEST(runtime.registerNativeStructConstructor(classId, definition).isInvalid());
    BOOST_TEST(runtime.registerScriptClassConstructor(structId, {}, "", "").isInvalid());
    BOOST_TEST(runtime.registerScriptStructConstructor(classId, {}, "", "").isInvalid());
    BOOST_TEST(runtime.registerNativeStructConstructor(TypeId::INVALID, definition).isInvalid());
    BOOST_TEST(runtime.registerScriptStructConstructor(TypeId::INVALID, {}, "", "").isInvalid());
    BOOST_TEST(runtime.registerNativeClassConstructor(structId, classId, definition).isInvalid());
    BOOST_TEST(runtime.getCallableCount() == before);
    const auto nativeId = runtime.registerNativeStructConstructor(structId, definition);
    const auto scriptId = runtime.registerScriptStructConstructor(structId, {}, "constructor.nomad", "this.number = 1");
    const auto emptyConstructorId = runtime.registerScriptStructConstructor(emptyId, {}, "", "");
    const auto emptyNativeId = runtime.registerNativeStructConstructor(emptyId, definition);
    const auto aggregateId = runtime.registerScriptStructConstructor(structId,
        {defParameter("copy", type, ""), defParameter("number", runtime.getIntegerType(), "")}, "", "");
    BOOST_REQUIRE(nativeId.isValid());
    BOOST_REQUIRE(scriptId.isValid());
    BOOST_REQUIRE(emptyConstructorId.isValid());
    BOOST_REQUIRE(emptyNativeId.isValid());
    BOOST_REQUIRE(aggregateId.isValid());
    for (const auto id : {nativeId, scriptId}) {
        const auto* constructor = runtime.getConstructor(id);
        BOOST_REQUIRE(constructor != nullptr);
        BOOST_TEST(constructor->getConstructedType() == type);
        BOOST_TEST(constructor->getClassType() == type);
        BOOST_TEST(constructor->getReturnType() == runtime.getVoidType());
        const auto layout = constructor->getCallStorageLayout();
        BOOST_REQUIRE(layout.receiverOffset.has_value());
        BOOST_TEST(*layout.receiverOffset == constructor->getParameterStorageSize());
        BOOST_TEST(!layout.returnOffset.has_value());
        BOOST_TEST(layout.stackSlotCount == layout.argumentSlotCount + 1);
    }
    const auto emptyLayout = runtime.getConstructor(emptyConstructorId)->getCallStorageLayout();
    BOOST_TEST(!emptyLayout.receiverOffset.has_value());
    BOOST_TEST(!emptyLayout.returnOffset.has_value());
    BOOST_TEST(emptyLayout.stackSlotCount == 0U);
    const auto emptyNativeLayout = runtime.getConstructor(emptyNativeId)->getCallStorageLayout();
    BOOST_TEST(runtime.getConstructor(emptyNativeId)->getReturnType() == runtime.getVoidType());
    BOOST_TEST(runtime.getConstructor(emptyNativeId)->getConstructedType() == runtime.getTypeByName("ConstructedEmpty"));
    BOOST_TEST(!emptyNativeLayout.receiverOffset.has_value());
    BOOST_TEST(!emptyNativeLayout.returnOffset.has_value());
    BOOST_TEST(emptyNativeLayout.argumentSlotCount == 1U);
    BOOST_TEST(emptyNativeLayout.stackSlotCount == 1U);
    BOOST_TEST(runtime.resolveConstructor(type, {runtime.getIntegerType()}).id == nativeId);
    BOOST_TEST(runtime.resolveConstructor(type, {}).id == scriptId);
    const auto aggregateLayout = runtime.getConstructor(aggregateId)->getCallStorageLayout();
    BOOST_TEST(aggregateLayout.argumentSlotCount == 3U);
    BOOST_REQUIRE(aggregateLayout.receiverOffset.has_value());
    BOOST_TEST(*aggregateLayout.receiverOffset == 3U);
    BOOST_TEST(aggregateLayout.stackSlotCount == 4U);
    BOOST_TEST(type->asCompositeType()->getConstructors().size() == 3U);
    const auto nativeCatalog = runtime.getConstructors(type);
    BOOST_REQUIRE(nativeCatalog.size() == 1U);
    BOOST_TEST(nativeCatalog.front()->getId() == nativeId);
    BOOST_TEST(runtime.registerNativeStructConstructor(structId, definition).isInvalid());
    BOOST_TEST(runtime.registerScriptStructConstructor(structId,
        {defParameter("number", runtime.getIntegerType(), "")}, "", "").isInvalid());
    auto invalid = definition;
    invalid.function = {};
    BOOST_TEST(runtime.registerNativeStructConstructor(structId, invalid).isInvalid());
    invalid = definition;
    invalid.parameters[0].typeId = runtime.getVoidType()->getId();
    BOOST_TEST(runtime.registerNativeStructConstructor(structId, invalid).isInvalid());
    invalid.parameters[0].typeId = TypeId::INVALID;
    BOOST_TEST(runtime.registerNativeStructConstructor(structId, invalid).isInvalid());
    invalid = definition;
    invalid.parameters[0].name = "this";
    BOOST_TEST(runtime.registerNativeStructConstructor(structId, invalid).isInvalid());
    BOOST_TEST(runtime.registerScriptStructConstructor(structId,
        {defParameter("this", runtime.getIntegerType(), "")}, "", "").isInvalid());
    BOOST_TEST(calls == 0);
    BOOST_TEST(runtime.getCallableCount() == before + 5);
}

BOOST_AUTO_TEST_CASE(parameterized_callbacks_can_grow_family_catalog_and_initializer_registers_callables) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    const auto additionalFactory = [](Runtime* owner, TypeId id, const std::vector<const Type*>& arguments) {
        return std::make_unique<ClassType>(owner, id, "Additional<int>", ClassMode::Closed, arguments);
    };
    auto factoryCalls = 0;
    auto initializerCalls = 0;
    BOOST_REQUIRE(runtime.registerParameterizedType("Growing", 1,
        [&](Runtime* owner, TypeId id, const std::vector<const Type*>& arguments) {
            ++factoryCalls;
            for (auto index = 0; index < 64; ++index) {
                BOOST_REQUIRE(runtime.registerParameterizedType(
                    "FactoryFamily" + std::to_string(index), 1, additionalFactory));
            }
            return std::make_unique<ClassType>(owner, id, "Growing<int>", ClassMode::Closed, arguments);
        },
        [&](Runtime*, TypeId id) {
            ++initializerCalls;
            for (auto index = 0; index < 64; ++index) {
                BOOST_REQUIRE(runtime.registerParameterizedType(
                    "InitializerFamily" + std::to_string(index), 1, additionalFactory));
            }
            BOOST_REQUIRE(runtime.registerNativeClassMethod(id, {
                .name = "growingMethod",
                .parameters = {},
                .returnTypeId = runtime.getVoidType()->getId(),
                .function = [](VirtualMachine*) {},
                .documentation = ""
            }).isValid());
        }
    ));
    const auto* type = manager.getParameterizedType("Growing", {runtime.getIntegerType()});
    BOOST_REQUIRE(type != nullptr);
    BOOST_TEST(runtime.getTypeManager().getParameterizedType("Growing", {runtime.getIntegerType()}) == type);
    BOOST_TEST(factoryCalls == 1);
    BOOST_TEST(initializerCalls == 1);
    BOOST_TEST(runtime.getNativeMemberOverloadCount("growingMethod") == 1U);
    BOOST_TEST(manager.getParameterizedTypeArgumentCount("InitializerFamily63").value() == 1U);
}

BOOST_AUTO_TEST_CASE(runtime_enum_creation_preserves_constants_and_equality_operations) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    const auto hubId = runtime.registerHub("values", HubMode::Closed);
    BOOST_REQUIRE(hubId.isValid());
    const auto id = runtime.createEnum("values.Level", {{"Low", 3}, {"High", 9}}, "Levels.");
    BOOST_REQUIRE(id.isValid());
    const auto* type = manager.getTypeByName("values.Level")->asEnum();
    BOOST_REQUIRE(type != nullptr);
    BOOST_TEST(type->getDocumentation() == "Levels.");
    BOOST_TEST(type->getValueCount() == 2U);
    BOOST_TEST(std::get<const Type*>(*runtime.getHub(hubId)->getMember("Level")) == type);
    const auto lowId = runtime.getConstantId("values.Level.Low");
    BOOST_REQUIRE(lowId.isValid());
    BOOST_TEST(runtime.getConstantType(lowId) == type);
    RuntimeValue low;
    runtime.getConstantValue(lowId, low);
    BOOST_TEST(low.getIntegerValue() == 3);
    BOOST_TEST(runtime.getBinaryOperatorResultType(BinaryOperator::EqualEqual, type, type) == runtime.getBooleanType());
    BOOST_TEST(runtime.getBinaryOperatorResultType(BinaryOperator::BangEqual, type, type) == runtime.getBooleanType());
    RuntimeValue result;
    BOOST_REQUIRE(runtime.foldBinary(BinaryOperator::EqualEqual, type, low, type, RuntimeValue(NomadInteger{3}), result));
    BOOST_TEST(result.getBooleanValue());
    BOOST_REQUIRE(runtime.foldBinary(BinaryOperator::BangEqual, type, low, type, RuntimeValue(NomadInteger{9}), result));
    BOOST_TEST(result.getBooleanValue());
    const auto count = manager.getTypeCount();
    BOOST_TEST(runtime.createEnum("values.Level", {{"Replacement", 1}}).isInvalid());
    for (const auto& definitions : std::vector<std::vector<EnumValueDefinition>>{
        {}, {{"", 1}}, {{"Same", 1}, {"Same", 2}}, {{"First", 1}, {"Second", 1}}
    }) {
        BOOST_TEST(runtime.createEnum("values.Invalid", definitions).isInvalid());
    }
    BOOST_TEST(manager.getTypeCount() == count);
    BOOST_TEST(runtime.getConstantId("values.Invalid.First").isInvalid());
    BOOST_REQUIRE(runtime.registerConstant("values.Blocked.Reserved",
        RuntimeValue(NomadInteger{42}), runtime.getIntegerType()).isValid());
    BOOST_TEST(runtime.createEnum("values.Blocked", {{"First", 1}, {"Reserved", 2}}).isInvalid());
    BOOST_TEST(manager.getTypeByName("values.Blocked") == nullptr);
    BOOST_TEST(runtime.getConstantId("values.Blocked.First").isInvalid());
    BOOST_CHECK_THROW(runtime.registerEnumOperators(nullptr), NomadException);
    const auto otherOwner = Runtime::create();
    auto& other = *otherOwner;
    const auto otherId = other.createEnum("Foreign", {{"One", 1}});
    BOOST_REQUIRE(otherId.isValid());
    BOOST_CHECK_THROW(runtime.registerEnumOperators(other.getTypeByName("Foreign")->asEnum()), NomadException);
}

BOOST_AUTO_TEST_CASE(predicate_type_requires_its_own_boolean_catalog_entry_without_logging) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    TypeManager manager(runtime);
    auto& logger = log::getLogger();
    logger.flush();
    const auto previousLevel = logger.getLogLevel();
    MemorySinkConfiguration sinkConfiguration;
    sinkConfiguration.level = LogLevel::Debug;
    const auto sinkId = logger.createMemorySink(sinkConfiguration);
    BOOST_SCOPE_EXIT_ALL(&) {
        logger.removeSink(sinkId);
        logger.setLogLevel(previousLevel);
    };

    logger.setLogLevel(LogLevel::Debug);
    auto* sink = static_cast<MemorySink*>(logger.getSink(sinkId));
    BOOST_REQUIRE(sink != nullptr);
    const auto initialCount = manager.getTypeCount();
    BOOST_CHECK_THROW(static_cast<void>(manager.getPredicateType()), NomadException);
    BOOST_TEST(manager.getTypeCount() == initialCount);
    const auto booleanId = manager.registerType(
        std::make_unique<BooleanType>(&runtime, manager.reserveTypeId())
    );
    BOOST_REQUIRE(booleanId.isValid());
    const auto* booleanType = manager.getType(booleanId).value();
    BOOST_TEST(booleanType != runtime.getBooleanType());
    const auto* predicateType = manager.getPredicateType();
    BOOST_REQUIRE(predicateType != nullptr);
    BOOST_REQUIRE(predicateType->asCallback() != nullptr);
    BOOST_TEST(predicateType->asCallback()->getReturnType() == booleanType);
    BOOST_TEST(manager.ownsType(predicateType));
    BOOST_TEST(manager.getCallbackType({}, booleanType) == predicateType);
    const auto registeredCount = manager.getTypeCount();
    BOOST_TEST(manager.getPredicateType() == predicateType);
    BOOST_TEST(manager.getTypeCount() == registeredCount);
    logger.flush();
    BOOST_TEST(sink->getEntries().empty());
}

BOOST_AUTO_TEST_CASE(runtime_opaque_ids_and_callback_signatures_preserve_identity) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    const auto hubId = runtime.registerHub("handles", HubMode::Closed);
    BOOST_REQUIRE(hubId.isValid());
    const auto* handle = runtime.registerOpaqueIdType("handles.Token", "Opaque token.");
    BOOST_REQUIRE(handle != nullptr);
    BOOST_TEST(handle->getRuntime() == &runtime);
    BOOST_TEST(handle->getDocumentation() == "Opaque token.");
    BOOST_TEST(std::get<const Type*>(*runtime.getHub(hubId)->getMember("Token")) == handle);
    BOOST_TEST(runtime.registerOpaqueIdType("handles.Token", "") == nullptr);
    BOOST_TEST(runtime.registerOpaqueIdType("", "") == nullptr);
    BOOST_TEST(runtime.registerOpaqueIdType("handles", "") == nullptr);
    BOOST_TEST(runtime.registerOpaqueIdType("int", "") == nullptr);
    const auto* first = manager.getCallbackType({}, runtime.getVoidType());
    const auto* second = manager.getCallbackType({}, runtime.getBooleanType());
    const auto* third = manager.getCallbackType({runtime.getIntegerType()}, runtime.getVoidType());
    BOOST_REQUIRE(first != nullptr && second != nullptr && third != nullptr);
    BOOST_TEST(first != second);
    BOOST_TEST(first != third);
    BOOST_TEST(second != third);
    BOOST_TEST(first->getTypeName() == second->getTypeName());
    BOOST_TEST(runtime.getTypeManager().getCallbackType({}, runtime.getVoidType()) == first);
    BOOST_TEST(manager.getCallbackType({runtime.getIntegerType()}, runtime.getVoidType()) == third);
    BOOST_TEST(manager.getPredicateType() == second);
    BOOST_TEST(runtime.getTypeManager().getPredicateType() == second);
    BOOST_TEST(*manager.getType(first->getId()) == first);
    BOOST_TEST(third->asCallback()->getParameterType(0) == runtime.getIntegerType());
    const auto count = manager.getTypeCount();
    BOOST_TEST(manager.getCallbackType({}, runtime.getBooleanType()) == second);
    BOOST_TEST(manager.getTypeCount() == count);
}

BOOST_AUTO_TEST_CASE(constructor_families_publish_names_and_cache_across_catalog_growth) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    const auto hubId = runtime.registerHub("constructors", HubMode::Closed);
    BOOST_REQUIRE(hubId.isValid());
    auto calls = 0;
    BOOST_REQUIRE(runtime.registerNativeParameterizedConstructor("constructors.Create", 1,
        [&](const NomadString& name, const std::vector<const Type*>& arguments) {
            ++calls;
            if (calls == 1) {
                for (auto index = 0; index < 64; ++index) {
                    BOOST_REQUIRE(runtime.registerNativeParameterizedConstructor(
                        "AdditionalConstructor" + std::to_string(index), 1,
                        [](const NomadString&, const std::vector<const Type*>&) {}));
                }
            }
            const auto ownerId = runtime.registerClass(name, ClassMode::Closed);
            BOOST_REQUIRE(ownerId.isValid());
            BOOST_REQUIRE(runtime.registerNativeClassConstructor(ownerId, {
                .parameters = {{arguments.front()->getId(), "value", ""}},
                .function = [](VirtualMachine*) {},
                .documentation = ""
            }).isValid());
        }
    ));
    BOOST_TEST(manager.getParameterizedConstructorArgumentCount("constructors.Create").value() == 1U);
    BOOST_TEST(runtime.getTypeManager().getParameterizedConstructorArgumentCount("constructors.Create").value() == 1U);
    BOOST_TEST(std::get<HubTypeFamily>(*runtime.getHub(hubId)->getMember("Create")).argumentCount == 1U);
    BOOST_CHECK_THROW(runtime.publishTypeFamilyHub("constructors.Create", 2), NomadException);
    BOOST_CHECK_THROW(runtime.publishTypeFamilyHub("constructors.Create", 1), NomadException);
    BOOST_TEST(manager.getParameterizedConstructorName("constructors.Create",
        {runtime.getIntegerType()}) == "constructors.Create<int>");
    const auto* original = manager.getTypeByName("constructors.Create<int>");
    BOOST_REQUIRE(original != nullptr);
    BOOST_TEST(runtime.getTypeManager().getParameterizedConstructorName("constructors.Create",
        {runtime.getIntegerType()}) == "constructors.Create<int>");
    BOOST_TEST(manager.getTypeByName("constructors.Create<int>") == original);
    BOOST_TEST(calls == 1);
    BOOST_TEST(manager.getParameterizedConstructorName("constructors.Create",
        {runtime.getFloatType()}) == "constructors.Create<float>");
    BOOST_TEST(calls == 2);
    BOOST_TEST(manager.getParameterizedConstructorArgumentCount("AdditionalConstructor63").value() == 1U);
    std::vector<NomadString> names{"existing"};
    manager.getParameterizedConstructorNames(names);
    BOOST_TEST(names.front() == "existing");
    const auto containsFamily = std::ranges::find(names, "constructors.Create") != names.end();
    BOOST_TEST(containsFamily);
    BOOST_REQUIRE(runtime.registerNativeParameterizedConstructor("late.Create", 1,
        [](const NomadString&, const std::vector<const Type*>&) {}));
    const auto lateHub = runtime.registerHub("late", HubMode::Opened);
    BOOST_REQUIRE(lateHub.isValid());
    BOOST_TEST(std::get<HubTypeFamily>(*runtime.getHub(lateHub)->getMember("Create")).argumentCount == 1U);
    BOOST_TEST(!runtime.registerNativeParameterizedConstructor("late.Create", 1,
        [](const NomadString&, const std::vector<const Type*>&) {}));
    BOOST_TEST(!runtime.registerParameterizedType("late.Create", 1,
        [](Runtime* owner, TypeId id, const std::vector<const Type*>& arguments) {
            return std::make_unique<ClassType>(owner, id, "late.Create<int>", ClassMode::Closed, arguments);
        }));
}

BOOST_AUTO_TEST_CASE(constructor_family_initialization_retries_failures_and_accepts_script_constructors) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    auto& manager = runtime.getTypeManager();
    auto attempts = 0;
    BOOST_REQUIRE(runtime.registerNativeParameterizedConstructor("Retry", 1,
        [&](const NomadString& name, const std::vector<const Type*>&) {
            ++attempts;
            if (attempts == 1) {
                return;
            }
            if (attempts == 2) {
                const auto ownerId = runtime.registerClass(name, ClassMode::Closed);
                BOOST_REQUIRE(ownerId.isValid());
                BOOST_REQUIRE(runtime.registerScriptClassConstructor(ownerId, {}, "test.nomad", "").isValid());
                throw NomadException("Initialization failed");
            }
        }
    ));
    BOOST_TEST(manager.getParameterizedConstructorName("Retry", {runtime.getIntegerType()}).empty());
    BOOST_CHECK_THROW(static_cast<void>(manager.getParameterizedConstructorName(
        "Retry", {runtime.getIntegerType()})), NomadException);
    BOOST_TEST(manager.getParameterizedConstructorName("Retry", {runtime.getIntegerType()}) == "Retry<int>");
    BOOST_TEST(runtime.getTypeManager().getParameterizedConstructorName("Retry", {runtime.getIntegerType()}) == "Retry<int>");
    BOOST_TEST(attempts == 3);
    const auto otherOwner = Runtime::create();
    auto& other = *otherOwner;
    BOOST_TEST(manager.getParameterizedConstructorName("Retry", {other.getIntegerType()}).empty());
    BOOST_TEST(manager.getParameterizedConstructorName("Retry", {runtime.getVoidType()}).empty());
    BOOST_TEST(manager.getParameterizedConstructorName("Retry", {nullptr}).empty());
    BOOST_TEST(manager.getParameterizedConstructorName("Retry", {}).empty());
    BOOST_TEST(manager.getParameterizedConstructorName("Missing", {runtime.getIntegerType()}).empty());
    BOOST_TEST(attempts == 3);
}

BOOST_AUTO_TEST_CASE(runtime_indexers_and_iterables_preserve_catalogs_and_registration_boundaries) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    const auto otherOwner = Runtime::create();
    auto& other = *otherOwner;
    auto& manager = runtime.getTypeManager();
    const auto ownerId = runtime.registerClass("ManagedSequence", ClassMode::Closed);
    const auto structId = runtime.registerStruct("NotASequence");
    BOOST_REQUIRE(ownerId.isValid());
    BOOST_REQUIRE(structId.isValid());
    const auto* owner = manager.getTypeByName("ManagedSequence")->asClassType();
    const auto* integer = runtime.getIntegerType();
    const auto* iterator = manager.getIteratorType(integer);
    BOOST_TEST(runtime.getTypeManager().getIteratorType(integer) == iterator);
    BOOST_CHECK_THROW(static_cast<void>(manager.getIteratorType(nullptr)), NomadException);
    BOOST_CHECK_THROW(static_cast<void>(manager.getIteratorType(other.getIntegerType())), NomadException);
    const NativeIndexerDefinition indexer{
        integer->getId(), {integer->getId()}, [](VirtualMachine*) {}, {}, "Indexed values."
    };
    const auto indexerCount = runtime.getNativeIndexers().size();
    BOOST_TEST(runtime.registerNativeClassIndexer(structId, indexer).isInvalid());
    BOOST_TEST(runtime.registerNativeClassIndexer(TypeId::INVALID, indexer).isInvalid());
    BOOST_TEST(runtime.registerNativeClassIndexer(ownerId, {
        runtime.getVoidType()->getId(), {integer->getId()}, [](VirtualMachine*) {}, {}, ""
    }).isInvalid());
    BOOST_TEST(runtime.getNativeIndexers().size() == indexerCount);
    manager.finalizeCompositeFieldLayout(ownerId);
    const auto indexerId = runtime.registerNativeClassIndexer(ownerId, indexer);
    BOOST_REQUIRE(indexerId.isValid());
    BOOST_TEST(runtime.getNativeIndexerId(owner, 1) == indexerId);
    BOOST_TEST(runtime.getNativeIndexers().back() == owner->getNativeIndexer(1));
    BOOST_TEST(runtime.registerNativeClassIndexer(ownerId, indexer).isInvalid());
    const NativeInterableDefinition iterable{
        integer->getId(), {"managedIterator", {}, iterator->getId(), [](VirtualMachine*) {}, "Fresh cursor."}
    };
    BOOST_CHECK_THROW(runtime.registerNativeClassIterable(structId, iterable), NomadException);
    auto invalid = iterable;
    invalid.factory.returnTypeId = integer->getId();
    BOOST_CHECK_THROW(runtime.registerNativeClassIterable(ownerId, invalid), NomadException);
    BOOST_TEST(owner->getMethods().empty());
    BOOST_TEST(!manager.getIterableInfo(owner).has_value());
    runtime.registerNativeClassIterable(ownerId, iterable);
    const auto association = manager.getIterableInfo(owner);
    BOOST_REQUIRE(association.has_value());
    BOOST_TEST(association->valueType == integer);
    BOOST_TEST(association->iteratorType == iterator);
    BOOST_TEST(runtime.getTypeManager().getIterableInfo(owner)->factoryId == association->factoryId);
    BOOST_TEST(runtime.getNativeMethod(association->factoryId)->getShortName() == "managedIterator");
    BOOST_TEST(!manager.getIterableInfo(nullptr).has_value());
    BOOST_TEST(!manager.getIterableInfo(other.getIntegerType()).has_value());
    BOOST_TEST(!manager.getIterableInfo(manager.getTypeByName("NotASequence")).has_value());
    const auto callableCount = runtime.getCallableCount();
    BOOST_CHECK_THROW(runtime.registerNativeClassIterable(ownerId, iterable), NomadException);
    BOOST_TEST(runtime.getCallableCount() == callableCount);
}

BOOST_AUTO_TEST_SUITE_END()
