// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/NativeMembers.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/Type.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/String.hpp>

#include <boost/locale/encoding_utf.hpp>

namespace nomad {

namespace {

void faultOnInvalidUtf8(VirtualMachine* virtualMachine, const NomadStringView text, const NomadString& memberName) {
    if (!isValidUtf8(text)) {
        virtualMachine->fault("Native string member '" + memberName + "' requires valid UTF-8");
    }
}

} // namespace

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
}

} // namespace nomad
