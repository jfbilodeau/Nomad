// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/NativeMembers.hpp>

#include <nomad/script/NativeString.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/Type.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/String.hpp>

#include <boost/locale/encoding_utf.hpp>

#include <vector>

namespace nomad {

namespace {

void faultOnInvalidUtf8(VirtualMachine* virtualMachine, const NomadStringView text, const NomadString& memberName) {
    if (!isValidUtf8(text)) {
        virtualMachine->fault("Native string member '" + memberName + "' requires valid UTF-8");
    }
}

void validateSearchOperands(VirtualMachine* virtualMachine, const NomadString& receiver, const NomadString& search,
                            const NomadString& memberName) {
    faultOnInvalidUtf8(virtualMachine, receiver, memberName);
    faultOnInvalidUtf8(virtualMachine, search, memberName);
}

} // namespace

NomadInteger getStringLength(VirtualMachine& machine, const NomadString& text) {
    try {
        const auto codePoints = boost::locale::conv::utf_to_utf<char32_t>(text, boost::locale::conv::stop);

        return static_cast<NomadInteger>(codePoints.size());
    } catch (const boost::locale::conv::conversion_error&) {
        machine.fault("Native string member 'length' requires valid UTF-8");
    }
}

void registerLegacyStringLength(Runtime* runtime) {
    const auto lengthId = runtime->registerNativeClassProperty(runtime->getStringType()->getId(), {
        .valueType = runtime->getIntegerType(),
        .name = "length",
        .getter = [](VirtualMachine* machine, RuntimeValue& result) {
            result.setIntegerValue(getStringLength(*machine, machine->getThisAs<NomadStringObject>()->getString()));
        },
        .setter = {},
        .documentation = NomadDoc("The number of characters (Unicode code points) in the string.")
    });
    if (lengthId.isInvalid()) {
        throw NomadException("Failed to register string length");
    }
}

void registerBuiltInNativeMembers(Runtime* runtime) {
    const auto stringTypeId = runtime->getTypeId("string");
    const auto indexerId = runtime->registerNativeClassIndexer(stringTypeId, {
        .valueTypeId = stringTypeId,
        .indexTypes = {runtime->getIntegerType()->getId()},
        .getter = [](VirtualMachine* machine) {
            const auto& text = machine->getThisAs<NomadStringObject>()->getString();
            faultOnInvalidUtf8(machine, text, "indexer");
            const auto codePoints = boost::locale::conv::utf_to_utf<char32_t>(text, boost::locale::conv::stop);
            const auto index = machine->getIntegerParameter(0);
            if (index < 0 || static_cast<NomadIndex>(index) >= codePoints.size()) {
                machine->fault("String index " + toString(index) + " is out of bounds for size " + toString(codePoints.size()));
            }
            machine->setStringResult(boost::locale::conv::utf_to_utf<char>(
                codePoints.substr(static_cast<NomadIndex>(index), 1), boost::locale::conv::stop
            ));
        },
        .setter = {},
        .documentation = NomadDoc("Returns one Unicode code point as a string at a zero-based index. Read-only; out-of-range indices fault.")
    });
    if (indexerId.isInvalid()) {
        throw NomadException("Failed to register string indexer");
    }
    const auto byteLengthId = runtime->registerNativeClassProperty(stringTypeId, {
        .valueType = runtime->getIntegerType(),
        .name = "byteLength",
        .getter = [](VirtualMachine* machine, RuntimeValue& result) {
            result.setIntegerValue(static_cast<NomadInteger>(machine->getThisAs<NomadStringObject>()->getLength()));
        },
        .setter = {},
        .documentation = NomadDoc("The number of bytes in the UTF-8 encoding of the string.")
    });

    const auto isEmptyId = runtime->registerNativeClassProperty(stringTypeId, {
        .valueType = runtime->getBooleanType(),
        .name = "isEmpty",
        .getter = [](VirtualMachine* machine, RuntimeValue& result) {
            result.setBooleanValue(machine->getThisAs<NomadStringObject>()->getString().empty());
        },
        .setter = {},
        .documentation = NomadDoc("True when the string is empty.")
    });
    if (byteLengthId.isInvalid() || isEmptyId.isInvalid()) {
        throw NomadException("Failed to register string properties");
    }

    const auto toUpperId = runtime->registerNativeClassMethod(stringTypeId, {
        .name = "toUpper",
        .parameters = {},
        .returnTypeId = stringTypeId,
        .function = [](VirtualMachine* virtualMachine) {
            const auto* instance = virtualMachine->getThisAs<NomadStringObject>();
            const auto& text = instance->getString();
            faultOnInvalidUtf8(virtualMachine, text, "toUpper");
            virtualMachine->setStringResult(stringToUpper(text));
        },
        .documentation = NomadDoc("Return an uppercase copy of the string.")
    });

    const auto toLowerId = runtime->registerNativeClassMethod(stringTypeId, {
        .name = "toLower",
        .parameters = {},
        .returnTypeId = stringTypeId,
        .function = [](VirtualMachine* virtualMachine) {
            const auto* instance = virtualMachine->getThisAs<NomadStringObject>();
            const auto& text = instance->getString();
            faultOnInvalidUtf8(virtualMachine, text, "toLower");
            virtualMachine->setStringResult(stringToLower(text));
        },
        .documentation = NomadDoc("Return a lowercase copy of the string.")
    });

    const auto trimId = runtime->registerNativeClassMethod(stringTypeId, {
        .name = "trim",
        .parameters = {},
        .returnTypeId = stringTypeId,
        .function = [](VirtualMachine* virtualMachine) {
            const auto* instance = virtualMachine->getThisAs<NomadStringObject>();
            const auto& text = instance->getString();
            faultOnInvalidUtf8(virtualMachine, text, "trim");
            virtualMachine->setStringResult(stringTrimCopy(text));
        },
        .documentation = NomadDoc("Return a copy with whitespace removed from both ends.")
    });

    const auto trimStartId = runtime->registerNativeClassMethod(stringTypeId, {
        .name = "trimStart",
        .parameters = {},
        .returnTypeId = stringTypeId,
        .function = [](VirtualMachine* virtualMachine) {
            const auto* instance = virtualMachine->getThisAs<NomadStringObject>();
            const auto& text = instance->getString();
            faultOnInvalidUtf8(virtualMachine, text, "trimStart");
            virtualMachine->setStringResult(stringLeftTrimCopy(text));
        },
        .documentation = NomadDoc("Return a copy with whitespace removed from the beginning.")
    });

    const auto trimEndId = runtime->registerNativeClassMethod(stringTypeId, {
        .name = "trimEnd",
        .parameters = {},
        .returnTypeId = stringTypeId,
        .function = [](VirtualMachine* virtualMachine) {
            const auto* instance = virtualMachine->getThisAs<NomadStringObject>();
            const auto& text = instance->getString();
            faultOnInvalidUtf8(virtualMachine, text, "trimEnd");
            virtualMachine->setStringResult(stringRightTrimCopy(text));
        },
        .documentation = NomadDoc("Return a copy with whitespace removed from the end.")
    });

    const auto stringSearchParameters = std::vector<ParameterDefinition>{
        {stringTypeId, "text", NomadParamDoc("The text to find")},
    };

    const auto startsWithId = runtime->registerNativeClassMethod(stringTypeId, {
        .name = "startsWith",
        .parameters = stringSearchParameters,
        .returnTypeId = runtime->getTypeId("bool"),
        .function = [](VirtualMachine* virtualMachine) {
            const auto* instance = virtualMachine->getThisAs<NomadStringObject>();
            const auto& text = instance->getString();
            const auto& search = virtualMachine->getStringParameter(0)->getString();
            validateSearchOperands(virtualMachine, text, search, "startsWith");
            virtualMachine->setBooleanResult(text.starts_with(search));
        },
        .documentation = NomadDoc("Return true when the string starts with the given text.")
    });

    const auto endsWithId = runtime->registerNativeClassMethod(stringTypeId, {
        .name = "endsWith",
        .parameters = stringSearchParameters,
        .returnTypeId = runtime->getTypeId("bool"),
        .function = [](VirtualMachine* virtualMachine) {
            const auto* instance = virtualMachine->getThisAs<NomadStringObject>();
            const auto& text = instance->getString();
            const auto& search = virtualMachine->getStringParameter(0)->getString();
            validateSearchOperands(virtualMachine, text, search, "endsWith");
            virtualMachine->setBooleanResult(text.ends_with(search));
        },
        .documentation = NomadDoc("Return true when the string ends with the given text.")
    });

    const auto containsId = runtime->registerNativeClassMethod(stringTypeId, {
        .name = "contains",
        .parameters = stringSearchParameters,
        .returnTypeId = runtime->getTypeId("bool"),
        .function = [](VirtualMachine* virtualMachine) {
            const auto* instance = virtualMachine->getThisAs<NomadStringObject>();
            const auto& text = instance->getString();
            const auto& search = virtualMachine->getStringParameter(0)->getString();
            validateSearchOperands(virtualMachine, text, search, "contains");
            virtualMachine->setBooleanResult(text.find(search) != NomadString::npos);
        },
        .documentation = NomadDoc("Return true when the string contains the given text.")
    });
    if (toUpperId.isInvalid() || toLowerId.isInvalid() || trimId.isInvalid() ||
        trimStartId.isInvalid() || trimEndId.isInvalid() || startsWithId.isInvalid() ||
        endsWithId.isInvalid() || containsId.isInvalid()) {
        throw NomadException("Failed to register string methods");
    }
}

} // namespace nomad
