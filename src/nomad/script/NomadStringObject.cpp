// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/script/NomadStringObject.hpp>

#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/String.hpp>

#include <boost/locale/encoding_utf.hpp>

#include <utility>

namespace nomad {

NomadStringObject::NomadStringObject(NomadString text):
    m_text(std::move(text))
{}

NomadStringObject* NomadStringObject::createEmpty() {
    // Intentionally never released: the shared empty string lives for the whole process.
    static auto* const emptyString = new NomadStringObject(NomadString());

    emptyString->addRef();

    return emptyString;
}

NomadStringObject* NomadStringObject::create(const NomadStringView text) {
    if (text.empty()) {
        return createEmpty();
    }

    return new NomadStringObject(NomadString(text));
}

NomadStringObject* NomadStringObject::create(const NomadChar* text) {
    return create(NomadStringView(text));
}

NomadStringObject* NomadStringObject::create(const NomadString& text) {
    return create(NomadStringView(text));
}

NomadInteger NomadStringObject::getByteLength(VirtualMachine&) const {
    return static_cast<NomadInteger>(m_text.size());
}

NomadString NomadStringObject::getIndexedValue(VirtualMachine& machine, const NomadInteger index) const {
    if (!isValidUtf8(m_text)) {
        machine.fault("Native string member 'indexer' requires valid UTF-8");
    }

    const auto codePoints = boost::locale::conv::utf_to_utf<char32_t>(m_text, boost::locale::conv::stop);
    if (index < 0 || static_cast<NomadIndex>(index) >= codePoints.size()) {
        machine.fault(
            "String index " + toString(index) + " is out of bounds for size " + toString(codePoints.size())
        );
    }

    return boost::locale::conv::utf_to_utf<char>(
        codePoints.substr(static_cast<NomadIndex>(index), 1),
        boost::locale::conv::stop
    );
}

NomadBoolean NomadStringObject::getIsEmpty(VirtualMachine&) const {
    return m_text.empty();
}

NomadInteger NomadStringObject::getLength(VirtualMachine& machine) const {
    try {
        const auto codePoints = boost::locale::conv::utf_to_utf<char32_t>(m_text, boost::locale::conv::stop);

        return static_cast<NomadInteger>(codePoints.size());
    } catch (const boost::locale::conv::conversion_error&) {
        machine.fault("Native string member 'length' requires valid UTF-8");
    }
}

NomadBoolean NomadStringObject::contains(VirtualMachine& machine, const NomadString& text) const {
    if (!isValidUtf8(m_text) || !isValidUtf8(text)) {
        machine.fault("Native string member 'contains' requires valid UTF-8");
    }

    return m_text.find(text) != NomadString::npos;
}

NomadBoolean NomadStringObject::endsWith(VirtualMachine& machine, const NomadString& text) const {
    if (!isValidUtf8(m_text) || !isValidUtf8(text)) {
        machine.fault("Native string member 'endsWith' requires valid UTF-8");
    }

    return m_text.ends_with(text);
}

NomadBoolean NomadStringObject::startsWith(VirtualMachine& machine, const NomadString& text) const {
    if (!isValidUtf8(m_text) || !isValidUtf8(text)) {
        machine.fault("Native string member 'startsWith' requires valid UTF-8");
    }

    return m_text.starts_with(text);
}

NomadString NomadStringObject::toLower(VirtualMachine& machine) const {
    if (!isValidUtf8(m_text)) {
        machine.fault("Native string member 'toLower' requires valid UTF-8");
    }

    return stringToLower(m_text);
}

NomadString NomadStringObject::toUpper(VirtualMachine& machine) const {
    if (!isValidUtf8(m_text)) {
        machine.fault("Native string member 'toUpper' requires valid UTF-8");
    }

    return stringToUpper(m_text);
}

NomadString NomadStringObject::trim(VirtualMachine& machine) const {
    if (!isValidUtf8(m_text)) {
        machine.fault("Native string member 'trim' requires valid UTF-8");
    }

    return stringTrimCopy(m_text);
}

NomadString NomadStringObject::trimEnd(VirtualMachine& machine) const {
    if (!isValidUtf8(m_text)) {
        machine.fault("Native string member 'trimEnd' requires valid UTF-8");
    }

    return stringRightTrimCopy(m_text);
}

NomadString NomadStringObject::trimStart(VirtualMachine& machine) const {
    if (!isValidUtf8(m_text)) {
        machine.fault("Native string member 'trimStart' requires valid UTF-8");
    }

    return stringLeftTrimCopy(m_text);
}

} // namespace nomad
