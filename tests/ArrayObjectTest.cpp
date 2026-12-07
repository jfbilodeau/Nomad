// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <LanguageTestFixture.hpp>

#include <nomad/collections/Array1Type.hpp>
#include <nomad/collections/Array1dObject.hpp>
#include <nomad/collections/Array2Type.hpp>
#include <nomad/collections/Array2dObject.hpp>
#include <nomad/collections/Array3Type.hpp>
#include <nomad/collections/Array3dObject.hpp>
#include <nomad/collections/ArrayType.hpp>
#include <nomad/collections/ListObject.hpp>
#include <nomad/collections/ListType.hpp>

#include <nomad/log/Logger.hpp>
#include <nomad/log/MemorySink.hpp>

#include <nomad/script/BaseTypes.hpp>
#include <nomad/script/Reference.hpp>
#include <nomad/script/Runtime.hpp>

#include <boost/test/unit_test.hpp>

#include <array>
#include <limits>
#include <memory>
#include <type_traits>

using namespace nomad;

namespace {

class ArrayValue final : public RuntimeValue {
public:
    template<typename Array, typename... Indices>
    ArrayValue(const Array& array, Indices... indices):
        m_type(array.getElementType())
    {
        array.getValue(indices..., *this);
    }

    ~ArrayValue() {
        if (m_type->needsFree()) {
            m_type->freeValue(this);
        }
    }

    ArrayValue(const ArrayValue&) = delete;
    ArrayValue& operator=(const ArrayValue&) = delete;

private:
    const Type* m_type;
};

class TrackedArrayElement final : public NomadObject {
public:
    explicit TrackedArrayElement(NomadIndex& destroyed);
    ~TrackedArrayElement() override;

private:
    NomadIndex& m_destroyed;
};

TrackedArrayElement::TrackedArrayElement(NomadIndex& destroyed):
    m_destroyed(destroyed)
{}

TrackedArrayElement::~TrackedArrayElement() {
    ++m_destroyed;
}

class FailingElementType final : public ClassType {
public:
    explicit FailingElementType(Runtime* runtime, TypeId id): ClassType(runtime, id, "FailingElement", ClassMode::Closed) {}

    [[nodiscard]] NomadString getTypeName() const override;
    void toString(const RuntimeValue* value, NomadString& text) const override;
    void initValue(RuntimeValue* value) const override;
    void freeValue(RuntimeValue* value) const noexcept override;
    void copyValue(const RuntimeValue* source, RuntimeValue* destination) const override;

    mutable NomadIndex initialized = 0;
    mutable NomadIndex destroyed = 0;
    mutable NomadIndex freed = 0;
    NomadIndex failInitialization = 0;
    bool failCopy = false;
};

NomadString FailingElementType::getTypeName() const {
    return "FailingElement";
}

void FailingElementType::toString(const RuntimeValue*, NomadString& text) const {
    text = getTypeName();
}

void FailingElementType::initValue(RuntimeValue* value) const {
    value->setObjectValue(new TrackedArrayElement(destroyed));
    if (++initialized == failInitialization) {
        freeValue(value);
        throw NomadException("Element initialization failed");
    }
}

void FailingElementType::freeValue(RuntimeValue* value) const noexcept {
    ++freed;
    ClassType::freeValue(value);
}

void FailingElementType::copyValue(const RuntimeValue* source, RuntimeValue* destination) const {
    ClassType::copyValue(source, destination);
    if (failCopy) {
        freeValue(destination);
        throw NomadException("Element copy failed");
    }
}

} // namespace

BOOST_AUTO_TEST_SUITE(array_objects)

BOOST_AUTO_TEST_CASE(invalid_indices_log_errors_and_return_fresh_owned_defaults) {
    Runtime runtime;
    struct LogCapture {
        LogSinkId sinkId = log::createMemorySink();
        MemorySink& sink = *static_cast<MemorySink*>(log::getSink(sinkId));
        LogCapture() {
            log::flush();
            sink.clear();
        }
        ~LogCapture() { log::removeSink(sinkId); }
    } capture;
    IntegerType integers(&runtime, TypeId::INVALID);
    ListType lists(&runtime, TypeId::INVALID, "List<int>", ClassMode::Closed, &integers);
    const auto before = NomadObject::getLiveObjectCount();
    {
        Array1dObject array(&lists, 1);
        const ArrayValue first(array, -1);
        first.asObject<ListObject>()->append(RuntimeValue(NomadInteger{7}));
        const ArrayValue second(array, -1);
        BOOST_TEST(second.asObject<ListObject>()->getCount() == 0u);
        BOOST_TEST(first.asObject<ListObject>()->getCount() == 1u);
        array.setValue(1, RuntimeValue{});
        BOOST_TEST(ArrayValue(array, 0).asObject<ListObject>()->getCount() == 0u);
        BOOST_TEST(array.getCount() == 1u);
    }
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
    log::flush();
    const auto& entries = capture.sink.getEntries();
    BOOST_REQUIRE(entries.size() == 3u);
    for (const auto& entry : entries) {
        BOOST_CHECK(entry.level == LogLevel::Error);
        BOOST_TEST(entry.message.find("out of bounds for dimension 1 of size 1") != NomadString::npos);
    }
}

BOOST_AUTO_TEST_CASE(invalid_read_default_initialization_failure_releases_partial_values) {
    Runtime runtime;
    FailingElementType elements(&runtime, TypeId::INVALID);
    {
        Array1dObject array(&elements);
        elements.failInitialization = 1;
        BOOST_CHECK_THROW(ArrayValue(array, 0), NomadException);
        BOOST_TEST(elements.destroyed == 1u);
        BOOST_TEST(elements.freed == 1u);
        elements.failInitialization = 0;
        BOOST_TEST(ArrayValue(array, 0).getObjectValue() != nullptr);
    }
    BOOST_TEST(elements.destroyed == 2u);
}

BOOST_AUTO_TEST_CASE(read_results_own_values_after_array_destruction_for_every_rank) {
    Runtime runtime;
    IntegerType integers(&runtime, TypeId::INVALID);
    ListType lists(&runtime, TypeId::INVALID, "List<int>", ClassMode::Closed, &integers);
    const auto before = NomadObject::getLiveObjectCount();
    std::array<RuntimeValue, 6> results;
    {
        Array1dObject line(&lists, 1);
        Array2dObject grid(&lists, 1, 1);
        Array3dObject volume(&lists, 1, 1, 1);
        line.getValue(0, results[0]);
        grid.getValue(0, 0, results[1]);
        volume.getValue(0, 0, 0, results[2]);
        line.getValue(-1, results[3]);
        grid.getValue(0, -1, results[4]);
        volume.getValue(0, 0, -1, results[5]);
        BOOST_CHECK_THROW(static_cast<void>(grid.getDimensionSize(2)), NomadException);
        BOOST_CHECK_THROW(static_cast<void>(volume.getDimensionSize(3)), NomadException);
    }
    BOOST_TEST(NomadObject::getLiveObjectCount() == before + results.size());
    for (auto& result : results) {
        BOOST_TEST(result.asObject<ListObject>()->getCount() == 0u);
        result.asObject<ListObject>()->append(RuntimeValue(NomadInteger{42}));
        BOOST_TEST(result.asObject<ListObject>()->getCount() == 1u);
        lists.freeValue(&result);
    }
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(one_dimension_initializes_and_replaces_values) {
    Runtime runtime;
    IntegerType integers(&runtime, TypeId::INVALID);
    Array1dObject array(&integers, 4);
    BOOST_TEST(array.getElementType() == &integers);
    BOOST_TEST(array.getCount() == 4u);
    BOOST_TEST(array.getDimensionCount() == 1u);
    BOOST_TEST(array.getDimensionSize(0) == 4u);
    for (auto index = NomadInteger{0}; index < 4; ++index) {
        BOOST_TEST(ArrayValue(array, index).getIntegerValue() == 0);
        array.setValue(index, RuntimeValue(index + 10));
    }
    for (auto index = NomadInteger{0}; index < 4; ++index) {
        BOOST_TEST(ArrayValue(array, index).getIntegerValue() == index + 10);
    }
    BOOST_TEST(ArrayValue(array, -1).getIntegerValue() == 0);
    BOOST_TEST(ArrayValue(array, 4).getIntegerValue() == 0);
    BOOST_CHECK_NO_THROW(array.setValue(4, RuntimeValue(NomadInteger{1})));
    BOOST_CHECK_THROW(array.getDimensionSize(1), NomadException);
}

BOOST_AUTO_TEST_CASE(multidimensional_elements_have_distinct_storage) {
    Runtime runtime;
    IntegerType integers(&runtime, TypeId::INVALID);
    Array2dObject grid(&integers, 3, 4);
    Array3dObject volume(&integers, 3, 4, 2);
    BOOST_TEST(grid.getCount() == 12u);
    BOOST_TEST(volume.getCount() == 24u);
    BOOST_TEST(grid.getDimensionCount() == 2u);
    BOOST_TEST(volume.getDimensionCount() == 3u);
    BOOST_TEST(grid.getDimensionSize(0) == 3u);
    BOOST_TEST(grid.getDimensionSize(1) == 4u);
    BOOST_TEST(volume.getDimensionSize(2) == 2u);
    for (auto index1 = NomadInteger{0}; index1 < 3; ++index1) {
        for (auto index2 = NomadInteger{0}; index2 < 4; ++index2) {
            BOOST_TEST(ArrayValue(grid, index1, index2).getIntegerValue() == 0);
            grid.setValue(index1, index2, RuntimeValue(index1 * 10 + index2));
            for (auto index3 = NomadInteger{0}; index3 < 2; ++index3) {
                BOOST_TEST(ArrayValue(volume, index1, index2, index3).getIntegerValue() == 0);
                volume.setValue(index1, index2, index3, RuntimeValue(index1 * 100 + index2 * 10 + index3));
            }
        }
    }
    for (auto index1 = NomadInteger{0}; index1 < 3; ++index1) {
        for (auto index2 = NomadInteger{0}; index2 < 4; ++index2) {
            BOOST_TEST(ArrayValue(grid, index1, index2).getIntegerValue() == index1 * 10 + index2);
            for (auto index3 = NomadInteger{0}; index3 < 2; ++index3) {
                BOOST_TEST(ArrayValue(volume, index1, index2, index3).getIntegerValue() == index1 * 100 + index2 * 10 + index3);
            }
        }
    }
    BOOST_TEST(ArrayValue(grid, -1, 0).getIntegerValue() == 0);
    BOOST_TEST(ArrayValue(grid, 3, 0).getIntegerValue() == 0);
    BOOST_TEST(ArrayValue(grid, 0, -1).getIntegerValue() == 0);
    BOOST_TEST(ArrayValue(grid, 0, 4).getIntegerValue() == 0);
    BOOST_TEST(ArrayValue(volume, 3, 0, 0).getIntegerValue() == 0);
    BOOST_TEST(ArrayValue(volume, 0, 4, 0).getIntegerValue() == 0);
    BOOST_TEST(ArrayValue(volume, 0, 0, -1).getIntegerValue() == 0);
    BOOST_TEST(ArrayValue(volume, 0, 0, 2).getIntegerValue() == 0);
}

BOOST_AUTO_TEST_CASE(specialized_offsets_reject_each_invalid_coordinate_without_mutation) {
    Runtime runtime;
    IntegerType integers(&runtime, TypeId::INVALID);
    Array1dObject line(&integers, 2);
    Array2dObject grid(&integers, 2, 3);
    Array3dObject volume(&integers, 2, 3, 4);
    const RuntimeValue value(NomadInteger{42});
    line.setValue(1, value);
    grid.setValue(1, 2, value);
    volume.setValue(1, 2, 3, value);
    for (const auto invalid : {NomadInteger{-1}, NomadInteger{2}, std::numeric_limits<NomadInteger>::max()}) {
        BOOST_TEST(ArrayValue(line, invalid).getIntegerValue() == 0);
        BOOST_CHECK_NO_THROW(line.setValue(invalid, value));
        BOOST_TEST(ArrayValue(grid, invalid, 0).getIntegerValue() == 0);
        BOOST_CHECK_NO_THROW(grid.setValue(invalid, 0, value));
        BOOST_TEST(ArrayValue(volume, invalid, 0, 0).getIntegerValue() == 0);
        BOOST_CHECK_NO_THROW(volume.setValue(invalid, 0, 0, value));
    }
    for (const auto invalid : {NomadInteger{-1}, NomadInteger{3}, std::numeric_limits<NomadInteger>::max()}) {
        BOOST_TEST(ArrayValue(grid, 0, invalid).getIntegerValue() == 0);
        BOOST_CHECK_NO_THROW(grid.setValue(0, invalid, value));
        BOOST_TEST(ArrayValue(volume, 0, invalid, 0).getIntegerValue() == 0);
        BOOST_CHECK_NO_THROW(volume.setValue(0, invalid, 0, value));
    }
    for (const auto invalid : {NomadInteger{-1}, NomadInteger{4}, std::numeric_limits<NomadInteger>::max()}) {
        BOOST_TEST(ArrayValue(volume, 0, 0, invalid).getIntegerValue() == 0);
        BOOST_CHECK_NO_THROW(volume.setValue(0, 0, invalid, value));
    }
    BOOST_TEST(ArrayValue(line, 1).getIntegerValue() == 42);
    BOOST_TEST(ArrayValue(grid, 1, 2).getIntegerValue() == 42);
    BOOST_TEST(ArrayValue(volume, 1, 2, 3).getIntegerValue() == 42);
    BOOST_TEST(ArrayValue(grid, 0, 0).getIntegerValue() == 0);
    BOOST_TEST(ArrayValue(volume, 0, 0, 0).getIntegerValue() == 0);
}

BOOST_AUTO_TEST_CASE(dimensions_and_element_types_are_validated_before_allocation) {
    Runtime runtime;
    IntegerType integers(&runtime, TypeId::INVALID);
    VoidType voidType(&runtime, TypeId::INVALID);
    FileNameType internalType(&runtime, TypeId::INVALID);
    for (const auto size : {NomadInteger{-1}, std::numeric_limits<NomadInteger>::min()}) {
        BOOST_CHECK_THROW(Array1dObject(&integers, size), NomadException);
        BOOST_CHECK_THROW(Array2dObject(&integers, 2, size), NomadException);
        BOOST_CHECK_THROW(Array3dObject(&integers, 2, size, 3), NomadException);
    }
    const auto maximum = std::numeric_limits<NomadInteger>::max();
    BOOST_CHECK_THROW(Array1dObject(&integers, maximum), NomadException);
    BOOST_CHECK_THROW(Array2dObject(&integers, maximum, maximum), NomadException);
    BOOST_CHECK_THROW(Array3dObject(&integers, 1024, maximum, 1024), NomadException);
    BOOST_CHECK_THROW(Array1dObject(nullptr, 1), NomadException);
    BOOST_CHECK_THROW(Array2dObject(&voidType, 1, 1), NomadException);
    BOOST_CHECK_THROW(Array3dObject(&internalType, 1, 1, 1), NomadException);
    BOOST_CHECK_THROW(Array1Type(&runtime, TypeId::INVALID, "Invalid", ClassMode::Closed, nullptr), NomadException);
    BOOST_CHECK_THROW(static_cast<void>(Array2Type(&runtime, TypeId::INVALID, "Invalid", ClassMode::Closed, &voidType)), NomadException);
    BOOST_CHECK_THROW(static_cast<void>(Array3Type(&runtime, TypeId::INVALID, "Invalid", ClassMode::Closed, &internalType)), NomadException);
}

BOOST_AUTO_TEST_CASE(default_values_include_zero_primitives_and_empty_strings) {
    Runtime runtime;
    IntegerType integers(&runtime, TypeId::INVALID);
    FloatType floats(&runtime, TypeId::INVALID);
    BooleanType booleans(&runtime, TypeId::INVALID);
    StringType strings(&runtime, TypeId::INVALID);
    RuntimeValue value(NomadInteger{123});
    integers.initValue(&value);
    BOOST_TEST(value.getIntegerValue() == 0);
    Array1dObject floatArray(&floats, 2);
    Array1dObject booleanArray(&booleans, 2);
    RuntimeValue emptyString;
    strings.initValue(&emptyString);
    strings.freeValue(&emptyString);
    const auto before = NomadObject::getLiveObjectCount();
    {
        Array1dObject stringArray(&strings, 2);
        for (auto index = NomadInteger{0}; index < 2; ++index) {
            BOOST_TEST(ArrayValue(floatArray, index).getFloatValue() == 0.0f);
            BOOST_TEST(!ArrayValue(booleanArray, index).getBooleanValue());
            const ArrayValue stringValue(stringArray, index);
            BOOST_TEST(strings.toString(&stringValue) == "");
        }
        RuntimeValue text(NomadString{"hello"});
        stringArray.setValue(0, text);
        BOOST_TEST(text.getObjectValue()->getReferenceCount() == 2u);
        strings.freeValue(&text);
        stringArray.setValue(0, ArrayValue(stringArray, 0));
        const ArrayValue firstValue(stringArray, 0);
        const ArrayValue secondValue(stringArray, 1);
        BOOST_TEST(strings.toString(&firstValue) == "hello");
        BOOST_TEST(strings.toString(&secondValue) == "");
    }
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(zero_sized_arrays_preserve_dimensions_and_skip_element_initialization) {
    Runtime runtime;
    FailingElementType type(&runtime, TypeId::INVALID);
    type.failInitialization = 1;
    Array1dObject line(&type, 0);
    Array2dObject grid(&type, 2, 0);
    BOOST_TEST(line.getCount() == 0u);
    BOOST_TEST(grid.getCount() == 0u);
    const auto gridCopy = grid.createCopy();
    BOOST_TEST(gridCopy->getDimensionSize(0) == 2u);
    BOOST_TEST(gridCopy->getDimensionSize(1) == 0u);
    for (const auto& dimensions : std::array<std::array<NomadInteger, 3>, 3>{
        std::array<NomadInteger, 3>{0, 2, 3},
        std::array<NomadInteger, 3>{2, 0, 3},
        std::array<NomadInteger, 3>{2, 3, 0}
    }) {
        Array3dObject volume(&type, dimensions[0], dimensions[1], dimensions[2]);
        const auto snapshot = volume.createCopy();
        BOOST_TEST(snapshot->getCount() == 0u);
        for (auto dimension = NomadIndex{0}; dimension < dimensions.size(); ++dimension) {
            BOOST_TEST(snapshot->getDimensionSize(dimension) == static_cast<NomadIndex>(dimensions[dimension]));
        }
    }

    auto maximumSize = std::numeric_limits<NomadInteger>::max();
    if constexpr (sizeof(NomadIndex) < sizeof(NomadInteger)) {
        maximumSize = static_cast<NomadInteger>(std::numeric_limits<NomadIndex>::max());
    }

    Array3dObject largeEmptyVolume(&type, maximumSize, maximumSize, 0);
    BOOST_TEST(largeEmptyVolume.getCount() == 0u);
    BOOST_TEST(largeEmptyVolume.getDimensionSize(0) == static_cast<NomadIndex>(maximumSize));
    BOOST_TEST(largeEmptyVolume.getDimensionSize(1) == static_cast<NomadIndex>(maximumSize));
    BOOST_TEST(type.initialized == 0u);
}

BOOST_AUTO_TEST_CASE(array_defaults_are_lazy_shared_and_separate_by_descriptor) {
    Runtime runtime;
    IntegerType integers(&runtime, TypeId::INVALID);
    const auto before = NomadObject::getLiveObjectCount();
    RuntimeValue survivor;
    {
        Array2Type type(&runtime, TypeId::INVALID, "Array2<int>", ClassMode::Closed, &integers);
        Array2Type otherType(&runtime, TypeId::INVALID, "Array2<int>", ClassMode::Closed, &integers);
        BOOST_TEST(NomadObject::getLiveObjectCount() == before);
        BOOST_TEST(type.getTypeName() == "Array2<int>");
        BOOST_TEST(type.getDimensionCount() == 2u);
        BOOST_TEST(type.getElementType() == &integers);
        RuntimeValue first;
        RuntimeValue second;
        RuntimeValue other;
        type.initValue(&first);
        type.initValue(&second);
        otherType.initValue(&other);
        BOOST_TEST(first.getObjectValue() == second.getObjectValue());
        BOOST_TEST(first.getObjectValue() != other.getObjectValue());
        BOOST_TEST(first.getObjectValue()->getReferenceCount() == 3u);
        const auto* empty = first.asObject<Array2dObject>();
        BOOST_TEST(empty->getCount() == 0u);
        BOOST_TEST(empty->getDimensionSize(0) == 0u);
        BOOST_TEST(empty->getDimensionSize(1) == 0u);
        BOOST_TEST(ArrayValue(*empty, 0, 0).getIntegerValue() == 0);
        type.copyValue(&first, &survivor);
        type.freeValue(&first);
        type.freeValue(&second);
        otherType.freeValue(&other);
    }
    BOOST_TEST(survivor.getObjectValue()->getReferenceCount() == 1u);
    survivor.freeObjectValue();
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(each_array_rank_has_an_empty_default_that_rejects_writes) {
    Runtime runtime;
    IntegerType integers(&runtime, TypeId::INVALID);
    const auto before = NomadObject::getLiveObjectCount();
    {
        Array1Type lineType(&runtime, TypeId::INVALID, "Array1<int>", ClassMode::Closed, &integers);
        Array2Type gridType(&runtime, TypeId::INVALID, "Array2<int>", ClassMode::Closed, &integers);
        Array3Type volumeType(&runtime, TypeId::INVALID, "Array3<int>", ClassMode::Closed, &integers);
        for (auto* type : std::array<ArrayType*, 3>{&lineType, &gridType, &volumeType}) {
            const auto dimensions = type->getDimensionCount();
            RuntimeValue value;
            type->initValue(&value);
            const auto* array = value.asObject<ArrayObject>();
            BOOST_TEST(array->getDimensionCount() == dimensions);
            BOOST_TEST(array->getCount() == 0u);
            for (auto dimension = NomadIndex{0}; dimension < dimensions; ++dimension) {
                BOOST_TEST(array->getDimensionSize(dimension) == 0u);
            }
            switch (dimensions) {
            case 1:
                BOOST_CHECK_NO_THROW(value.asObject<Array1dObject>()->setValue(0, RuntimeValue{}));
                break;
            case 2:
                BOOST_CHECK_NO_THROW(value.asObject<Array2dObject>()->setValue(0, 0, RuntimeValue{}));
                break;
            case 3:
                BOOST_CHECK_NO_THROW(value.asObject<Array3dObject>()->setValue(0, 0, 0, RuntimeValue{}));
                break;
            }
            type->freeValue(&value);
        }
    }
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(rank_specific_typed_factories) {
    Runtime runtime;
    static_assert(std::is_abstract_v<ArrayType>);
    IntegerType integers(&runtime, TypeId::INVALID);
    const auto before = NomadObject::getLiveObjectCount();
    {
        Array1Type lineType(&runtime, TypeId::INVALID, "Array1<int>", ClassMode::Closed, &integers);
        Array2Type gridType(&runtime, TypeId::INVALID, "Array2<int>", ClassMode::Closed, &integers);
        Array3Type volumeType(&runtime, TypeId::INVALID, "Array3<int>", ClassMode::Closed, &integers);
        const auto line = Array1dObjectRef::adopt(lineType.createObject(NomadInteger{2}));
        const auto grid = Array2dObjectRef::adopt(gridType.createObject(NomadInteger{2}, NomadInteger{3}));
        const auto volume = Array3dObjectRef::adopt(
            volumeType.createObject(NomadInteger{2}, NomadInteger{3}, NomadInteger{4})
        );
        BOOST_TEST(line->getCount() == 2u);
        BOOST_TEST(grid->getCount() == 6u);
        BOOST_TEST(volume->getCount() == 24u);
        const auto emptyLine = Array1dObjectRef::adopt(lineType.createObject(NomadInteger{0}));
        BOOST_TEST(emptyLine->getCount() == 0u);
        BOOST_CHECK_THROW(gridType.createObject(NomadInteger{2}, NomadInteger{-1}), NomadException);
        const auto emptyVolume = Array3dObjectRef::adopt(
            volumeType.createObject(NomadInteger{2}, NomadInteger{3}, NomadInteger{0})
        );
        BOOST_TEST(emptyVolume->getCount() == 0u);
        BOOST_TEST(emptyVolume->getDimensionSize(1) == 3u);
    }
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(nested_defaults_share_arrays_but_not_mutable_lists) {
    Runtime runtime;
    IntegerType integers(&runtime, TypeId::INVALID);
    const auto before = NomadObject::getLiveObjectCount();
    {
        ListType listType(&runtime, TypeId::INVALID, "List<int>", ClassMode::Closed, &integers);
        Array1dObject lists(&listType, 2);
        const ArrayValue first(lists, 0);
        const ArrayValue second(lists, 1);
        auto* firstList = first.asObject<ListObject>();
        auto* secondList = second.asObject<ListObject>();
        BOOST_TEST(firstList != secondList);
        firstList->append(RuntimeValue(NomadInteger{42}));
        BOOST_TEST(firstList->getCount() == 1u);
        BOOST_TEST(secondList->getCount() == 0u);

        Array3Type arrayType(&runtime, TypeId::INVALID, "Array3<int>", ClassMode::Closed, &integers);
        Array1dObject arrays(&arrayType, 2);
        BOOST_TEST(ArrayValue(arrays, 0).getObjectValue() == ArrayValue(arrays, 1).getObjectValue());
        BOOST_TEST(ArrayValue(arrays, 0).asObject<Array3dObject>()->getCount() == 0u);
        RuntimeValue replacement;
        replacement.setObjectValue(new Array3dObject(&integers, 1, 2, 3));
        arrays.setValue(0, replacement);
        arrayType.freeValue(&replacement);
        BOOST_TEST(ArrayValue(arrays, 0).asObject<Array3dObject>()->getCount() == 6u);
        BOOST_TEST(ArrayValue(arrays, 1).asObject<Array3dObject>()->getCount() == 0u);
    }
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(partial_initialization_and_failed_replacement_release_owned_values) {
    Runtime runtime;
    const auto before = NomadObject::getLiveObjectCount();
    FailingElementType type(&runtime, TypeId::INVALID);
    type.failInitialization = 3;
    BOOST_CHECK_THROW(Array1dObject(&type, 5), NomadException);
    BOOST_TEST(type.initialized == 3u);
    BOOST_TEST(type.freed == 4u);
    BOOST_TEST(type.destroyed == 3u);
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);

    type.failInitialization = 0;
    {
        Array1dObject array(&type, 1);
        RuntimeValue value;
        type.initValue(&value);
        const auto* original = ArrayValue(array, 0).getObjectValue();
        type.failCopy = true;
        BOOST_CHECK_THROW(array.setValue(0, value), NomadException);
        BOOST_TEST(type.initialized == 5u);
        BOOST_CHECK_THROW(ArrayValue(array, 0), NomadException);
        type.failCopy = false;
        BOOST_TEST(ArrayValue(array, 0).getObjectValue() == original);
        BOOST_TEST(value.getObjectValue()->getReferenceCount() == 1u);
        type.freeValue(&value);
    }
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(copying_arrays_does_not_construct_unused_defaults) {
    Runtime runtime;
    IntegerType integers(&runtime, TypeId::INVALID);
    const auto before = NomadObject::getLiveObjectCount();
    {
        Array1Type type(&runtime, TypeId::INVALID, "Array1<int>", ClassMode::Closed, &integers);
        RuntimeValue source;
        RuntimeValue destination;
        source.setObjectValue(new Array1dObject(&integers, 2));
        type.assignValue(&source, &destination);
        BOOST_TEST(source.getObjectValue() == destination.getObjectValue());
        BOOST_TEST(source.getObjectValue()->getReferenceCount() == 2u);
        BOOST_TEST(NomadObject::getLiveObjectCount() == before + 1);
        type.freeValue(&source);
        type.freeValue(&destination);
    }
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
}

BOOST_AUTO_TEST_CASE(arrays_are_available_without_registering_the_collections_module) {
    nomad::test::LanguageTestFixture fixture;
    fixture.addFunction("main",
        "line = new Array<int> 3\nline[1] = 7\n"
        "grid = new Array<string> 2 2\ngrid[1 1] = \"array\"\n"
        "volume = new Array<float> 1 1 2\nvolume[0 0 1] = 1.5\n"
        "snapshot = line.toReadOnly\nline[1] = 42\n"
        "assert line.count == 3\nassert grid.count == 4\nassert volume.count == 2\n"
        "assert grid[1 1] == \"array\"\nassert volume[0 0 1] == 1.5\n"
        "total = 0\nfor value in snapshot\ntotal = total + value\nend\n"
        "return total\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 7);
    BOOST_TEST(outcome.leakedStrings == 0);
}

BOOST_AUTO_TEST_CASE(array_dimension_expressions_execute_once_in_existing_argument_order) {
    nomad::test::LanguageTestFixture fixture;
    fixture.addFunction("main",
        "hub probe\norder = 0\nend\n"
        "fun dimension value:int\nprobe.order = probe.order * 10 + value\nreturn value\nend\n"
        "grid = new int[dimension 2 dimension 3]\n"
        "assert probe.order == 32\nassert grid.count == 6\n"
        "grid[1 2] = 42\nreturn grid[1 2]\n"
    );
    BOOST_REQUIRE_MESSAGE(fixture.compile(), fixture.getDiagnostics());
    const auto outcome = fixture.execute("main");
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 42);
}

BOOST_AUTO_TEST_CASE(array_bracket_construction_preserves_runtime_dimension_validation) {
    for (const auto* source : {
        "return new int[(-1)]",
        "return new int[0 (-1)]",
        "return new int[0 2 (-1)]"
    }) {
        const auto outcome = nomad::test::runSource(source);
        BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
        BOOST_REQUIRE(outcome.fault);
        BOOST_TEST(outcome.fault->find("must be non-negative") != NomadString::npos);
    }
}

BOOST_AUTO_TEST_CASE(array_length_and_shape_use_existing_sizes_and_return_detached_arrays) {
    const auto outcome = nomad::test::runSource(
        "fun inspect values:ReadOnlyArray1<int>\nreturn values.length + values.shape[0]\nend\n"
        "line = new int[3]\ngrid = new string[2 4]\nvolume = new float[1 2 3]\n"
        "assert line.length == 3\nassert grid.length == 8\nassert volume.length == 6\n"
        "assert volume.length == volume.count\nassert (inspect line.toReadOnly) == 6\n"
        "first = volume.shape\nsecond = volume.shape\n"
        "assert first.length == 3\nassert first[0] == 1\nassert first[1] == 2\nassert first[2] == 3\n"
        "first[0] = 99\nassert second[0] == 1\nassert volume.shape[0] == 1\n"
        "snapshot = grid.toReadOnly\nsnapshotShape = snapshot.shape\nsnapshotShape[1] = 99\n"
        "assert snapshot.length == 8\nassert snapshot.shape[1] == 4\nassert grid.shape[1] == 4\n"
        "inlineShape = new int[1 2 3].shape\nassert inlineShape[1] == 2\n"
        "return volume.length\n"
    );
    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 6);
}

BOOST_AUTO_TEST_CASE(empty_array_shapes_survive_snapshots_and_iteration) {
    const auto outcome = nomad::test::runSource(
        "line = new int[0]\ngrid = new string[2 0]\nvolume = new int[2 0 3]\n"
        "assert line.length == 0\nassert line.shape[0] == 0\n"
        "iterations = 0\nfor value in line\niterations = iterations + 1\nend\nassert iterations == 0\n"
        "gridSnapshot = grid.toReadOnly\nassert gridSnapshot.shape[0] == 2\nassert gridSnapshot.shape[1] == 0\n"
        "snapshot = volume.toReadOnly\nsizes = snapshot.shape\n"
        "assert sizes.length == 3\nassert sizes[0] == 2\nassert sizes[1] == 0\nassert sizes[2] == 3\n"
        "assert volume.length == 0\nassert snapshot.length == 0\n"
        "volume[1 0 2] = 42\nassert volume[1 0 2] == 0\n"
        "grid[1 0] = \"ignored\"\nassert grid[1 0] == \"\"\n"
        "return snapshot.length\n"
    );
    BOOST_REQUIRE_MESSAGE(outcome.compiled, outcome.diagnostics);
    BOOST_REQUIRE_MESSAGE(!outcome.fault, outcome.fault.value_or(""));
    BOOST_TEST(outcome.integerValue == 0);
    BOOST_TEST(outcome.leakedStrings == 0);
}

BOOST_AUTO_TEST_CASE(empty_caches_do_not_access_destroyed_element_descriptors) {
    Runtime runtime;
    const auto before = NomadObject::getLiveObjectCount();
    {
        auto elementType = std::make_unique<IntegerType>(&runtime, TypeId::INVALID);
        auto type = std::make_unique<Array1Type>(&runtime, TypeId::INVALID, "Array1<int>", ClassMode::Closed, elementType.get());
        RuntimeValue value;
        type->initValue(&value);
        type->freeValue(&value);
        elementType.reset();
        type.reset();
    }
    BOOST_TEST(NomadObject::getLiveObjectCount() == before);
}

BOOST_AUTO_TEST_SUITE_END()
