// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/Compiler.hpp>

#include <nomad/compiler/AccessPolicy.hpp>
#include <nomad/compiler/CallNode.hpp>
#include <nomad/compiler/CallableValidation.hpp>
#include <nomad/compiler/ClassDeclaration.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/CompilerException.hpp>
#include <nomad/compiler/Expression.hpp>
#include <nomad/compiler/FunctionParameterTypeTarget.hpp>
#include <nomad/compiler/FunctionReturnTypeTarget.hpp>
#include <nomad/compiler/LoopStatement.hpp>
#include <nomad/compiler/NativeDeclaration.hpp>
#include <nomad/compiler/NativePropertyTypeTarget.hpp>
#include <nomad/compiler/SourceLoader.hpp>
#include <nomad/compiler/StatementParsers.hpp>
#include <nomad/compiler/StructDeclaration.hpp>
#include <nomad/compiler/Tokenizer.hpp>

#include <nomad/compiler/statements/DelegateStatement.hpp>
#include <nomad/compiler/statements/ReturnStatement.hpp>

#include <nomad/interpreter/InterpreterContext.hpp>

#include <nomad/script/NativeProperty.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/RuntimeValueGuard.hpp>
#include <nomad/script/StructType.hpp>

#include <nomad/system/Path.hpp>
#include <nomad/system/String.hpp>

#include <algorithm>
#include <cmath>

namespace nomad {

namespace {

NomadString getRelativeSourcePath(const ScriptSource& script) {
    return script.relativePath.empty() ? script.source.sourceName : pathToGenericUtf8(script.relativePath);
}

const ScriptCallableBase* findParameterScope(
    const Runtime& runtime,
    const ScriptCallableBase* function,
    const NomadString& name
) {
    for (auto* scope = function; scope != nullptr; scope = runtime.getScriptCallable(scope->getParentId())) {
        if (scope->getVariableId(name).isValid()) {
            return nullptr;
        }

        if (scope->getParameterId(name) != NOMAD_INVALID_ID) {
            return scope;
        }
    }

    return nullptr;
}

} // namespace

Compiler::Compiler(Runtime *runtime, std::vector<Instruction>& instructions):
    m_runtime(runtime),
    m_instructions(instructions)
{
    if (m_instructions.empty()) {
        // Add op_stop instruction so that the return of a function is a stop instruction
        addOpCode(OpCodes::op_stop);
    }

    registerParseStatementFn(
        "const", 
        StatementAvailability::Compiler, 
        parseConstStatement, 
        preParseConstStatement
    );
    registerParseStatementFn(
        "enum",
        StatementAvailability::Compiler,
        parseEnumStatement,
        preParseEnumStatement,
        StatementBlockMode::Statement
    );
    registerParseStatementFn("delegate",
        StatementAvailability::Compiler, 
        parseDelegateStatement,
        preParseDelegateStatement
    );
    registerParseStatementFn(
        "fun",
        StatementAvailability::Compiler,
        parseFunStatement,
        preParseFunStatement,
        StatementBlockMode::Inline,
        isFunStatementBlock
    );
    registerParseStatementFn(
        "hub",
        StatementAvailability::Compiler,
        parseHubStatement,
        preParseHubStatement,
        StatementBlockMode::Statement
    );
    registerParseStatementFn(
        "class",
        StatementAvailability::Compiler,
        parseClassStatement,
        preParseClassStatement,
        StatementBlockMode::Statement
    );
    registerParseStatementFn(
        "struct",
        StatementAvailability::Compiler,
        parseStructStatement,
        preParseStructStatement,
        StatementBlockMode::Statement
    );
    registerParseStatementFn(
        "open",
        StatementAvailability::Compiler,
        parseOpenStatement,
        preParseOpenStatement,
        StatementBlockMode::Statement,
        isOpenStatementBlock
    );
    registerParseStatementFn("assert", 
        StatementAvailability::Compiler, 
        parseAssertStatement
    );
    registerParseStatementFn(
        "prop", 
        StatementAvailability::Compiler, 
        parsePropertyStatement, 
        preParsePropertyStatement,
        StatementBlockMode::Statement, 
        isPropertyStatementBlock
    );
    registerParseStatementFn("private", 
        StatementAvailability::Compiler, 
        parsePrivateStatement, 
        preParsePrivateStatement
    );
    registerParseStatementFn(
        "present",
        StatementAvailability::Compiler,
        [](
            CompilerContext* context,
            ScriptCallableBase*,
            Tokenizer* tokens
        ) -> std::unique_ptr<Statement> {
            context->addError("'present' is only allowed on stored class or struct fields", tokens);

            return nullptr;
        }
    );
    registerParseStatementFn("foreign", StatementAvailability::Compiler, parseNativeStatement, preParseNativeStatement);
    registerParseStatementFn(
        "if",
        StatementAvailability::Both,
        parseIfStatement,
        nullptr,
        StatementBlockMode::Statement,
        isIfStatementBlock
    );
    registerParseStatementFn("params", 
        StatementAvailability::Compiler, 
        nullptr, 
        preParseParamsStatement
    );
    registerParseStatementFn("return", 
        StatementAvailability::Compiler, 
        parseReturnStatement
    );
    registerParseStatementFn(
        "while",
        StatementAvailability::Both,
        parseWhileStatement,
        nullptr,
        StatementBlockMode::Statement
    );
    registerParseStatementFn(
        "until",
        StatementAvailability::Both,
        parseUntilStatement,
        nullptr,
        StatementBlockMode::Statement
    );
    registerParseStatementFn(
        "do",
        StatementAvailability::Both,
        parseDoStatement,
        nullptr,
        StatementBlockMode::Statement
    );
    registerParseStatementFn("break", 
        StatementAvailability::Both, 
        parseBreakStatement
    );
    registerParseStatementFn("continue", 
        StatementAvailability::Both, 
        parseContinueStatement
    );
    registerParseStatementFn(
        "for",
        StatementAvailability::Both,
        parseForStatement,
        nullptr,
        StatementBlockMode::Statement
    );

}

Compiler::~Compiler() = default;

Runtime* Compiler::getRuntime() const {
    return m_runtime;
}

const DeferredType* Compiler::deferType(TypeReference reference) {
    for (const auto& type : m_deferredTypes) {
        if (type->getReference() == reference) {
            return type.get();
        }
    }
    auto type = std::make_unique<DeferredType>(m_runtime, std::move(reference));
    const auto* result = type.get();
    m_deferredTypes.push_back(std::move(type));
    return result;
}

void Compiler::registerDeferredTypeTarget(std::unique_ptr<DeferredTypeTarget> target) {
    if (target == nullptr || target->getDeferredType().name.empty()) {
        throw NomadException("Cannot register a null deferred type target or an empty type name");
    }
    m_deferredTypeTargets.push_back(std::move(target));
}

void Compiler::resolveDeferredTypes() {
    for (const auto* function : m_runtime->getNativeFunctions()) {
        if (function->isSignatureResolved()) {
            continue;
        }
        for (auto index = NomadIndex{0}; index < function->getParameterCount(); ++index) {
            const auto& parameter = function->getParameters()[index];
            if (const auto* type = dynamic_cast<const DeferredType*>(parameter.type)) {
                registerDeferredTypeTarget(std::make_unique<FunctionParameterTypeTarget>(
                    *m_runtime, function->getId(), index, type->getReference()
                ));
            }
        }
        if (const auto* type = dynamic_cast<const DeferredType*>(function->getReturnType())) {
            registerDeferredTypeTarget(std::make_unique<FunctionReturnTypeTarget>(
                *m_runtime, function->getId(), type->getReference()
            ));
        }
    }
    std::vector<MemberReference> members;
    m_runtime->getNativeMembers(members);
    for (const auto& member : members) {
        const auto* id = std::get_if<PropertyId>(&member);
        const auto* property = id == nullptr ? nullptr : m_runtime->getNativeProperty(*id);
        if (property == nullptr || property->isTypeResolved()) {
            continue;
        }
        if (const auto* type = dynamic_cast<const DeferredType*>(property->getValueType())) {
            registerDeferredTypeTarget(std::make_unique<NativePropertyTypeTarget>(
                *m_runtime, *id, type->getReference()
            ));
        }
    }
    std::vector<const Type*> resolvedTypes;
    resolvedTypes.reserve(m_deferredTypeTargets.size());
    for (const auto& target : m_deferredTypeTargets) {
        const auto* type = m_runtime->getTypeByName(target->getDeferredType().name);
        if (type == nullptr) {
            throw NomadException("Cannot resolve " + target->getDescription() +
                ": unknown type '" + target->getDeferredType().name + "'");
        }
        resolvedTypes.push_back(type);
    }
    for (const auto& placeholder : m_deferredTypes) {
        if (m_runtime->getTypeByName(placeholder->getTypeName()) == nullptr) {
            throw NomadException("Cannot resolve deferred type '" + placeholder->getTypeName() + "'");
        }
    }
    for (auto index = NomadIndex{0}; index < m_deferredTypeTargets.size(); ++index) {
        m_deferredTypeTargets[index]->resolve(resolvedTypes[index]);
    }
    completeNativeFunctionSignatures(*m_runtime);
    m_runtime->validateNativePropertyTypes();
    m_deferredTypeTargets.clear();
}

void Compiler::reportError(const NomadString& message) const {
    throw CompilerException(message);
}

void Compiler::reportError(const NomadString& message, const ScriptCallableBase* function, const Tokenizer* tokenizer) const {
    reportError(message, function->getQualifiedName(), tokenizer->getLineIndex(), tokenizer->getColumnIndex());
}

void Compiler::reportError(const NomadString& message, const NomadString& functionName, const NomadIndex line, const NomadIndex column) const {
    const auto errorMessage = message + ": '" + functionName + "' at line " + toString(line) + ", column " + toString(column);

    reportError(errorMessage);
}

void Compiler::reportInternalError(const NomadString& message) const {
    throw NomadBug("Internal error: " + message);
}

void Compiler::registerParseStatementFn(
    const NomadString& name,
    const StatementAvailability availability,
    const ParseStatementFn fn,
    const PreParseStatementFn preFn,
    const StatementBlockMode blockMode,
    const StatementBlockFn blockFn
) {
    const auto [registration, inserted] =
        m_statements.emplace(name, ParseStatementFnRegistration{ preFn, fn, availability, blockMode, blockFn });
    if (!inserted) {
        throw NomadBug("Statement '" + name + "' is already registered");
    }
}

bool Compiler::statementOpensBlock(const Tokenizer* tokens, const NomadIndex tokenIndex) const {
    const auto registration = m_statements.find(tokens->getTokenAt(tokenIndex));
    if (registration == m_statements.end()) {
        return false;
    }
    const auto& statement = registration->second;
    switch (statement.blockMode) {
    case StatementBlockMode::None:
        return false;
    case StatementBlockMode::Statement:
        if (tokenIndex != 0 && !(tokenIndex == 1 && tokens->getTokenAt(0) == "private")) {
            return false;
        }
        break;
    case StatementBlockMode::Inline:
        break;
    default:
        reportInternalError("Unknown statement block mode");
    }
    return statement.blockFn == nullptr || statement.blockFn(tokens);
}

bool Compiler::isStatement(const NomadString& name) const {
    return m_statements.find(name) != m_statements.end();
}

bool Compiler::getParseStatementFn(
    const NomadString& name,
    ParseStatementFn& fn,
    StatementAvailability& availability
) const {
    const auto it = m_statements.find(name);

    if (it != m_statements.end()) {
        fn = it->second.fn;
        availability = it->second.availability;

        return true;
    }

    return false;
}

bool Compiler::getPreParseStatementFn(
    const NomadString& name,
    PreParseStatementFn& fn
) const {
    const auto it = m_statements.find(name);

    if (it != m_statements.end()) {
        fn = it->second.preFn;

        return true;
    }

    return false;
}

void Compiler::getRegisteredStatements(std::vector<NomadString>& parsers) const {
    for (auto& statement: m_statements) {
        parsers.push_back(statement.first);
    }
}

void Compiler::registerUnaryOperator(
    UnaryOperator op,
    const Type* operand,
    const Type* result,
    const NomadString& opCodeName,
    UnaryFoldingFn fn
) {
    m_runtime->registerUnaryOperator(op, operand, result, opCodeName, fn);
}

void Compiler::registerBinaryOperator(
    BinaryOperator op,
    const Type* lhs,
    const Type* rhs,
    const Type* result,
    const NomadString& opCodeName,
    BinaryFoldingFn fn
) {
    m_runtime->registerBinaryOperator(op, lhs, rhs, result, opCodeName, fn);
}

const Type* Compiler::getUnaryOperatorResultType(UnaryOperator op, const Type* operandType) const {
    return m_runtime->getUnaryOperatorResultType(op, operandType);
}

const Type* Compiler::getBinaryOperatorResultType(BinaryOperator op, const Type* lhsType, const Type* rhsType) const {
    return m_runtime->getBinaryOperatorResultType(op, lhsType, rhsType);
}

OpCodeId Compiler::getUnaryOperatorOpCodeId(UnaryOperator op, const Type* operand) const {
    return m_runtime->getUnaryOperatorOpCodeId(op, operand);
}

OpCodeId Compiler::getBinaryOperatorOpCodeId(const BinaryOperator op, const Type* lhs, const Type* rhs) const {
    return m_runtime->getBinaryOperatorOpCodeId(op, lhs, rhs);
}

bool Compiler::foldUnary(
    UnaryOperator op,
    const Type* operandType,
    const RuntimeValue& value,
    RuntimeValue& result
) const {
    return m_runtime->foldUnary(op, operandType, value, result);
}

bool Compiler::foldBinary(
    BinaryOperator op,
    const Type* lhsType,
    const RuntimeValue& lhs,
    const Type* rhsType,
    const RuntimeValue& rhs,
    RuntimeValue& result
) const {
    return m_runtime->foldBinary(op, lhsType, lhs, rhsType, rhs, result);
}

IdentifierType Compiler::getReservedIdentifierType(const NomadString& name) const {
    if (m_runtime->getKeywordId(name).isValid()) {

        return IdentifierType::Keyword;
    }

    if (name != "foreign" && isStatement(name)) {

        return IdentifierType::Statement;
    }

    return IdentifierType::Unknown;
}

NomadString Compiler::getDeclarationName(CompilerContext* context, const NomadString& name) const {
    const auto qualifiedName = context->qualifyDeclaration(name);
    if (!context->consumePrivateDeclaration()) {
        return qualifiedName;
    }

    return m_runtime->registerPrivateDeclarationName(
        qualifiedName, context->getSourceName(), context->getSourceIdentity()
    );
}

NomadString Compiler::resolveDeclarationName(const NomadString& name, const ScriptCallableBase* function) const {
    return m_runtime->resolveDeclarationName(name, function != nullptr ? function->getPath() : NomadString{});
}

IdentifierType Compiler::getIdentifierType(const NomadString& sourceName, const ScriptCallableBase* function) const {
    const auto name = resolveDeclarationName(sourceName, function);
    if (
        (name == "this" || name.starts_with("this.")) &&
        (getDeclaringType(function) != nullptr || getReceiverType(function) != nullptr)
    ) {
        if (name == "this") return function->getReceiverType() != nullptr ? IdentifierType::Receiver :
            (function->getParameterId(name) != NOMAD_INVALID_ID ? IdentifierType::Parameter : IdentifierType::Unknown);
        if (name.starts_with("this.")) return IdentifierType::Unknown;
    }

    if (findParameterScope(*m_runtime, function, sourceName) != nullptr) {
        return IdentifierType::Parameter;
    }

    const auto reservedType = getReservedIdentifierType(name);
    if (reservedType != IdentifierType::Unknown) {

        return reservedType;
    }

    if (m_runtime->getHubProperty(name) != nullptr) {
        return IdentifierType::HubProperty;
    }

    const auto* callable = m_runtime->getFunction(m_runtime->getFunctionId(name));

    if (callable != nullptr && callable->getSource() == CallableSource::Native) {
        return IdentifierType::NativeFunction;
    }

    if (m_runtime->getConstantId(name).isValid()) {
        return IdentifierType::Constant;
    }

    if (callable != nullptr && callable->asScriptFunction() != nullptr) {
        return IdentifierType::ScriptFunction;
    }

    if (m_runtime->getDelegateId(name).isValid()) {
        return IdentifierType::Delegate;
    }

    if (m_runtime->getDynamicVariableId(name).isValid()) {
        return IdentifierType::DynamicVariable;
    }

    if (m_runtime->getVariableContextIdByPrefix(name).isValid()) {
        return IdentifierType::ContextVariable;
    }

    if (function == nullptr) {
        return IdentifierType::Unknown;
    }

    if (function->getVariableId(name).isValid()) {
        return IdentifierType::FunctionVariable;
    }

    return IdentifierType::Unknown;
}

void Compiler::getIdentifierDefinition(const NomadString& sourceName, const ScriptCallableBase* function, IdentifierDefinition& definition) const {
    const auto name = resolveDeclarationName(sourceName, function);
    if (
        (name == "this" || name.starts_with("this.")) &&
        (getDeclaringType(function) != nullptr || getReceiverType(function) != nullptr)
    ) {
        const auto* receiverType = getReceiverType(function);
        if (name == "this") {
            definition.identifierType = function->getReceiverType() != nullptr ? IdentifierType::Receiver :
                (function->getParameterId(name) != NOMAD_INVALID_ID ? IdentifierType::Parameter : IdentifierType::Unknown);
            if (definition.identifierType == IdentifierType::Parameter) {
                definition.parameterId = function->getParameterId(name);
            }
            definition.valueType = receiverType;
            return;
        }
        if (name.starts_with("this.")) {
            definition.identifierType = IdentifierType::Unknown;
            return;
        }
    }
    if (name.empty()) {
        definition.identifierType = IdentifierType::Unknown;

        return;
    }

    const auto firstCharacter = static_cast<unsigned char>(sourceName[0]);
    if (!(std::isalpha(firstCharacter) || firstCharacter == '_')) {
        definition.identifierType = IdentifierType::Unknown;

        return;
    }

    if (const auto* scope = findParameterScope(*m_runtime, function, sourceName)) {
        if (scope == function) {
            definition.identifierType = IdentifierType::Parameter;
            definition.parameterId = function->getParameterId(sourceName);
            definition.valueType = function->getParameterType(definition.parameterId);
        } else {
            definition.identifierType = IdentifierType::Unknown;
        }

        return;
    }

    definition.identifierType = getReservedIdentifierType(name);

    if (definition.identifierType != IdentifierType::Unknown) {

        return;
    }

    if (const auto* property = m_runtime->getHubProperty(name)) {
        definition.identifierType = IdentifierType::HubProperty;
        definition.propertyId = property->getId();
        definition.valueType = property->getValueType();

        return;
    }

    const auto* callable = m_runtime->getFunction(m_runtime->getFunctionId(name));

    if (callable != nullptr) {
        if (callable->getSource() == CallableSource::Native) {
            definition.identifierType = IdentifierType::NativeFunction;
            definition.nativeFunctionId = callable->getId();
        } else {
            definition.identifierType = IdentifierType::ScriptFunction;
            definition.functionId = callable->getId();
        }

        definition.valueType = callable->getReturnType();

        return;
    }

    const auto delegateId = m_runtime->getDelegateId(name);

    if (delegateId.isValid()) {
        definition.identifierType = IdentifierType::Delegate;
        definition.delegateId = delegateId;
        definition.valueType = m_runtime->getDelegateSignatureType(delegateId);

        return;
    }

    const auto constantId = m_runtime->getConstantId(name);

    if (constantId.isValid()) {
        definition.identifierType = IdentifierType::Constant;
        definition.constantId = constantId;
        definition.valueType = m_runtime->getConstantType(constantId);

        return;
    }

    const auto dynamicVariableId = m_runtime->getDynamicVariableId(name);

    if (dynamicVariableId.isValid()) {
        definition.identifierType = IdentifierType::DynamicVariable;
        definition.dynamicVariableId = dynamicVariableId;
        definition.valueType = m_runtime->getDynamicVariableType(dynamicVariableId);

        return;
    }

    const auto contextId = m_runtime->getVariableContextIdByPrefix(name);

    if (contextId.isValid()) {
        const auto variableId = m_runtime->getContextVariableId(name);

        if (variableId.isInvalid()) {
            definition.identifierType = IdentifierType::Unknown;

            return;
        }

        definition.identifierType = IdentifierType::ContextVariable;
        definition.contextVariableId = variableId;
        definition.valueType = m_runtime->getContextVariableType(variableId);

        return;
    }

    if (function == nullptr) {
        definition.identifierType = IdentifierType::Unknown;

        return;
    }

    // Check if this is a local variable
    const VariableId variableId = function->getVariableId(name);

    if (variableId.isValid()) {
        definition.identifierType = IdentifierType::FunctionVariable;
        definition.variableId = variableId;
        definition.valueType = function->getVariableType(variableId);

        return;
    }

    definition.identifierType = IdentifierType::Unknown;
}

bool Compiler::checkMemberAccess(
    CompilerContext* context,
    const ScriptCallableBase* function,
    const MemberReference& member,
    const NomadString& name,
    const NomadIndex line,
    const NomadIndex column,
    const bool assignment
) const {
    if (canAccessMember(
        *m_runtime,
        member, 
        getDeclaringType(function),
        assignment, 
        function != nullptr ? function->getPath() : context->getSourceName()
    )) {
        return true;
    }

    const auto* propertyId = std::get_if<PropertyId>(&member);
    const auto* property = propertyId != nullptr ? m_runtime->getProperty(*propertyId) : nullptr;
    const auto privateSetter = assignment && property != nullptr &&
        property->getVisibility() == MemberVisibility::Public;
    const auto* variableId = std::get_if<MemberVariableId>(&member);
    const auto* variable = variableId != nullptr ? m_runtime->getVariable(*variableId) : nullptr;
    const auto presentAssignment = assignment && variable != nullptr &&
        variable->getVisibility() == MemberVisibility::Public &&
        variable->getSetterVisibility() == MemberVisibility::Private;
    const auto message = presentAssignment ?
        "Cannot assign to present field '" + name + "' outside its declaring type" :
        (privateSetter ? "Cannot access private setter of property '" : "Cannot access private member '") + name + "'";
    context->addError(
        message,
        function != nullptr ? function->getPath() : NomadString{},
        line,
        column
    );

    return false;
}

const Variable* Compiler::resolveClassField(
    CompilerContext* context,
    ScriptCallableBase* function,
    const NomadString& name,
    const Type* valueType,
    const bool allowDeclaration,
    const NomadIndex line,
    const NomadIndex column
) {
    const auto* receiver = getReceiverType(function);
    const auto* owner = receiver != nullptr ? receiver->asClassType() : nullptr;
    if (owner == nullptr) {
        reportInternalError("Class field resolution requires an object receiver");
    }
    const auto report = [&](const NomadString& message) {
        context->addError(message, function != nullptr ? function->getPath() : NomadString{}, line, column);
    };
    IdentifierDefinition receiverDefinition;
    if (!resolveIdentifier("this", this, function, receiverDefinition)) {
        report("Cannot capture the class receiver 'this'");
        return nullptr;
    }
    const auto* property = resolveObjectField(
        context, function, owner, name, valueType, allowDeclaration, line, column
    );
    if (property != nullptr && allowDeclaration) {
        m_internalFields.insert(property->getId());
    }
    return property;
}

const Variable* Compiler::resolveObjectField(
    CompilerContext* context,
    ScriptCallableBase* function,
    const ClassType* owner,
    const NomadString& name,
    const Type* valueType,
    const bool allowDeclaration,
    const NomadIndex line,
    const NomadIndex column
) {
    const auto report = [&](const NomadString& message) {
        context->addError(message, function != nullptr ? function->getPath() : NomadString{}, line, column);
    };
    if (name.empty() || name.find('.') != NomadString::npos) {
        report("Expected an unqualified class field name: '" + name + "'");
        return nullptr;
    }
    for (const auto* method : owner->getMethods()) {
        if (method->getShortName() == name) {
            report("Class field '" + name + "' conflicts with a method");
            return nullptr;
        }
    }
    const auto* property = owner->getVariable(name);
    if (property != nullptr && !checkMemberAccess(
        context, function, property->getId(), owner->getTypeName() + "." + name, line, column, true
    )) {
        return nullptr;
    }

    if (property == nullptr && !allowDeclaration) {
        report("Unknown class field '" + name + "'");
        return nullptr;
    }
    if (valueType == nullptr) {
        report("Cannot determine type of class field '" + name + "'");
        return nullptr;
    }
    if (valueType->isVoid() || valueType->isInternal()) {
        report("Invalid type for class field '" + name + "'");
        return nullptr;
    }
    if (property != nullptr) {
        if (property->getValueType() != valueType) {
            report("Cannot assign type '" + valueType->getTypeName() + "' to class field '" + name +
                "' of type '" + property->getValueType()->getTypeName() + "'");
            return nullptr;
        }
        return property;
    }
    const auto id = m_runtime->getTypeManager().registerScriptClassVariable(owner->getId(), name, valueType);
    if (id.isInvalid()) {
        report("Cannot register class field '" + name + "'");
        return nullptr;
    }
    m_externalFields.push_back({id, function != nullptr ? function->getPath() : NomadString{}, line, column});
    return m_runtime->getVariable(id);
}

const Variable* Compiler::resolveStructField(
    CompilerContext* context,
    ScriptCallableBase* function,
    const NomadString& name,
    const Type* valueType,
    const bool allowDeclaration,
    const NomadIndex line,
    const NomadIndex column
) {
    const auto* receiver = getReceiverType(function);
    const auto* owner = receiver != nullptr ? receiver->asStructType() : nullptr;
    if (owner == nullptr) {
        reportInternalError("Struct field resolution requires a struct receiver");
    }
    const auto report = [&](const NomadString& message) {
        context->addError(message, function->getPath(), line, column);
    };
    IdentifierDefinition receiverDefinition;
    if (!resolveIdentifier("this", this, function, receiverDefinition)) {
        report("Cannot capture the struct receiver 'this'");
        return nullptr;
    }
    if (name.empty() || name.find('.') != NomadString::npos) {
        report("Expected an unqualified struct field name: '" + name + "'");
        return nullptr;
    }
    for (const auto* method : owner->getMethods()) {
        if (method->getShortName() == name) {
            report("Struct field '" + name + "' conflicts with a method");
            return nullptr;
        }
    }
    const auto* property = owner->getVariable(name);
    if (property == nullptr && !allowDeclaration) {
        report("Unknown struct field '" + name + "'");
        return nullptr;
    }
    if (valueType == nullptr) {
        report("Cannot determine type of struct field '" + name + "'");
        return nullptr;
    }
    if (valueType->isVoid() || valueType->isInternal()) {
        report("Invalid type for struct field '" + name + "'");
        return nullptr;
    }
    if (property != nullptr) {
        if (property->getValueType() != valueType) {
            report("Cannot assign type '" + valueType->getTypeName() + "' to struct field '" + name +
                "' of type '" + property->getValueType()->getTypeName() + "'");
            return nullptr;
        }
        return property;
    }
    const auto id = m_runtime->getTypeManager().registerScriptStructVariable(owner->getId(), name, valueType);
    if (id.isInvalid()) {
        report("Cannot register struct field '" + name + "'");
        return nullptr;
    }
    m_internalFields.insert(id);
    return m_runtime->getVariable(id);
}

void Compiler::recordFieldRead(const MemberVariableId id) {
    m_readFields.insert(id);
}

void Compiler::reportFieldDiagnostics(CompilerContext* context) const {
    for (const auto& field : m_externalFields) {
        if (m_internalFields.contains(field.id) || m_readFields.contains(field.id)) {
            continue;
        }
        const auto* property = m_runtime->getVariable(field.id);
        context->addWarning(
            "Externally introduced field '" + property->getOwnerType()->getTypeName() + "." +
                property->getName() + "' is assigned but never read",
            field.sourceName, field.line, field.column
        );
    }
}

bool Compiler::getNativeMemberConflict(const NomadString& identifier, const Type* type, const ScriptCallableBase* function,
                                          NomadString& conflictingIdentifier) const {
    if (identifier.empty() || type == nullptr) {
        return false;
    }

    std::vector<MemberReference> members;
    m_runtime->getNativeMembers(type, members);

    for (const auto memberId : members) {
        NomadString memberName;

        switch (m_runtime->getMemberType(memberId)) {
        case MemberType::Property: {
            const auto* property = m_runtime->getProperty(std::get<PropertyId>(memberId));
            if (property == nullptr) {
                reportInternalError("Invalid native property id: " + toString(std::get<PropertyId>(memberId).id));
            }

            memberName = property->getName();
            break;
        }

        case MemberType::Method: {
            const auto* method = m_runtime->getNativeMemberMethod(memberId);
            if (method == nullptr) {
                reportInternalError("Invalid native method id: " + toString(std::get<CallableId>(memberId).id));
            }
            memberName = method->getShortName();
            break;
        }

        case MemberType::Unknown:
        case MemberType::Variable:
            reportInternalError("Invalid native member id: " +
                std::visit([](const auto id) { return toString(id.id); }, memberId));
        }

        const auto candidate = identifier + "." + memberName;
        IdentifierDefinition existingIdentifier;
        getIdentifierDefinition(candidate, function, existingIdentifier);

        if (existingIdentifier.identifierType != IdentifierType::Unknown) {
            conflictingIdentifier = candidate;
            return true;
        }
    }

    return false;
}


NomadIndex Compiler::getOpCodeSize() const {
    return m_instructions.size();
}

NomadIndex Compiler::addOpCode(OpCodeId opCode) {
    auto fn = m_runtime->getInstructionFn(opCode);

    if (fn == nullptr) {
        reportInternalError("Unknown op code: " + toString(opCode.id));
    }

    m_instructions.emplace_back(fn);

    return m_instructions.size() - 1;
}

NomadIndex Compiler::addOpCode(const NomadString& opCodeName) {
    const auto opCodeId = m_runtime->getInstructionId(opCodeName);

    if (opCodeId.isInvalid()) {
        reportError("Unknown instruction: " + opCodeName);
    }

    return addOpCode(opCodeId);
}

NomadIndex Compiler::addOpCode(const InstructionFn opCode) {
    if (opCode == nullptr || m_runtime->getInstructionId(opCode).isInvalid()) {
        reportInternalError("BUG: Unregistered op code function");
    }

    m_instructions.emplace_back(opCode);

    return m_instructions.size() - 1;
}

NomadIndex Compiler::addId(const NomadId id) {
    const auto index = m_instructions.size();

    const RuntimeValue functionValue(id);

    m_instructions.emplace_back(functionValue);

    return index;
}

NomadIndex Compiler::addIndex(const NomadIndex index) {
    const auto instruction = m_instructions.size();

    m_instructions.emplace_back(RuntimeValue(index));

    return instruction;
}

NomadIndex Compiler::addInteger(NomadInteger value) {
    const auto instruction = m_instructions.size();

    m_instructions.emplace_back(RuntimeValue(value));

    return instruction;
}

NomadIndex Compiler::addFloat(NomadFloat value) {
    const auto instruction = m_instructions.size();

    m_instructions.emplace_back(RuntimeValue(value));

    return instruction;
}

NomadIndex Compiler::addLoadConstant(const ConstantId constantId, const ExpressionTarget target) {
    return addLoadTarget(op_constant_get_r, op_constant_get_i, op_constant_push, constantId.id, target);
}

NomadIndex Compiler::addLoadValue(const Type* type, const RuntimeValue& value, ExpressionTarget target) {
    if (type == getRuntime()->getBooleanType()) {
        return addLoadBooleanValue(value.getBooleanValue(), target);
    } else if (type == getRuntime()->getIntegerType() || type->asEnum() != nullptr) {
        return addLoadIntegerValue(value.getIntegerValue(), target);
    } else if (type == getRuntime()->getFloatType()) {
        return addLoadFloatValue(value.getFloatValue(), target);
    } else if (type->isString()) {
        return addLoadStringValue(value.getStringValue(), target);
    }

    reportInternalError("Unknown type: " + type->getTypeName());
}

NomadIndex Compiler::addLoadBooleanValue(const bool value, const ExpressionTarget target) {
    switch (target) {
    case ExpressionTarget::Result:
        if (value) {
            return addOpCode(OpCodes::op_boolean_load_true_r);
        } else {
            return addOpCode(OpCodes::op_boolean_load_false_r);
        }
    case ExpressionTarget::Intermediate:
        if (value) {
            return addOpCode(OpCodes::op_boolean_load_true_i);
        } else {
            return addOpCode(OpCodes::op_boolean_load_false_i);
        }
    case ExpressionTarget::Stack:
        if (value) {
            return addOpCode(OpCodes::op_boolean_push_true);
        } else {
            return addOpCode(OpCodes::op_boolean_push_false);
        }
    }

    this->reportInternalError("BUG: Invalid expression target for boolean value");
}

NomadIndex Compiler::addLoadIntegerValue(const NomadInteger value, const ExpressionTarget target) {
    switch (target) {
    case ExpressionTarget::Result:
        if (value == 0) {
            return addOpCode(OpCodes::op_integer_load_zero_r);
        }

        if (value == 1) {
            return addOpCode(OpCodes::op_integer_load_one_r);
        }

        addOpCode(OpCodes::op_integer_load_r);
        return addInteger(value);

    case ExpressionTarget::Intermediate:
        if (value == 0) {
            return addOpCode(OpCodes::op_integer_load_zero_i);
        }
        if (value == 1) {
            return addOpCode(OpCodes::op_integer_load_one_i);
        }

        addOpCode(OpCodes::op_integer_load_i);
        return addInteger(value);

    case ExpressionTarget::Stack:
        if (value == 0) {
            return addOpCode(OpCodes::op_integer_push_zero);
        }

        if (value == 1) {
            return addOpCode(OpCodes::op_integer_push_one);
        }

        addOpCode(OpCodes::op_integer_push_n);
        return addInteger(value);
    }

    this->reportInternalError("BUG: Invalid expression target for integer value");
}

NomadIndex Compiler::addLoadFloatValue(NomadFloat value, const ExpressionTarget target) {
    switch (target) {
    case ExpressionTarget::Result:
        if (value == 0 && !std::signbit(value)) {
            return addOpCode(OpCodes::op_float_load_zero_r);
        }
        if (value == 1) {
            return addOpCode(OpCodes::op_float_load_one_r);
        }

        addOpCode(OpCodes::op_float_load_r);
        return addFloat(value);

    case ExpressionTarget::Intermediate:
        if (value == 0 && !std::signbit(value)) {
            return addOpCode(OpCodes::op_float_load_zero_i);
        }
        if (value == 1) {
            return addOpCode(OpCodes::op_float_load_one_i);
        }

        addOpCode(OpCodes::op_float_load_i);
        return addFloat(value);

    case ExpressionTarget::Stack:
        if (value == 0 && !std::signbit(value)) {
            return addOpCode(OpCodes::op_float_push_zero);
        }
        if (value == 1) {
            return addOpCode(OpCodes::op_float_push_one);
        }
        addOpCode(OpCodes::op_float_push_n);
        return addFloat(value);
    }

    this->reportInternalError("BUG: Invalid expression target for float value");
}

NomadIndex Compiler::addLoadStringValue(const NomadString& value, const ExpressionTarget target) {
    const auto stringId = getRuntime()->registerString(value);

    switch (target) {
    case ExpressionTarget::Result:
        addOpCode(OpCodes::op_string_load_r);
        return addId(stringId.id);

    case ExpressionTarget::Intermediate:
        addOpCode(OpCodes::op_string_load_i);
        return addId(stringId.id);

    case ExpressionTarget::Stack:
        addOpCode(OpCodes::op_string_push_n);
        return addId(stringId.id);
    }

    this->reportInternalError("BUG: Invalid expression target for string value");
}

NomadIndex Compiler::addLoadFunctionVariable(const NomadIndex offset, const Type* type, const ExpressionTarget target) {
    return type->emitLoadFunctionVariable(*this, offset, target);
}

NomadIndex Compiler::addLoadDynamicVariable(const DynamicVariableId variableId, const Type* type, const ExpressionTarget target) {
    return type->emitLoadDynamicVariable(*this, variableId.id, target);
}

NomadIndex Compiler::addLoadContextVariable(
    const ContextVariableId contextVariableId,
    const Type* type,
    const ExpressionTarget target
) {
    return type->emitLoadContextVariable(*this, contextVariableId.id, target);
}

NomadIndex Compiler::addLoadParameter(const NomadIndex offset, const Type* type, const ExpressionTarget target) {
    return type->emitLoadParameter(*this, offset, target);
}

NomadIndex Compiler::addPushResult(const Type* type) {
    return type->emitCopyResultToStack(*this);
}

void Compiler::addMoveResult(const Type* type, const ExpressionTarget target) {
    switch (target) {
    case ExpressionTarget::Result:
        return;

    case ExpressionTarget::Intermediate:
        type->emitMoveResultToIntermediate(*this);
        return;

    case ExpressionTarget::Stack:
        type->emitMoveResultToStack(*this);
        return;
    }
    reportInternalError("BUG: Invalid expression target");
}

void Compiler::addMoveIntermediateToResult(const Type* type) {
    type->emitMoveIntermediateToResult(*this);
}

NomadIndex Compiler::addPushIntermediate(const Type* type) {
    return type->emitPushIntermediate(*this);
}

NomadIndex Compiler::addPopResult(const Type* type) {
    return type->emitPopResult(*this);
}

NomadIndex Compiler::addPopIntermediate(const Type* type) {
    return type->emitPopIntermediate(*this);
}

NomadIndex Compiler::addScriptFunctionCall(const CallableId targetFunctionId, ScriptCallableBase* function, const ArgumentList* arguments) {
    addOpCode(OpCodes::op_push_this);
    arguments->compile(this, function);
    addOpCode(OpCodes::op_call_script_function);
    addScriptCallTarget(targetFunctionId);
    addFreeArguments(arguments);
    addOpCode(OpCodes::op_pop_this);

    return m_instructions.size() - 1;
}

void Compiler::addReceiverlessCallInstruction(const Callable* callable) {
    if (callable->getReceiverType() != nullptr) {
        reportInternalError("Receiverless invocation requires a callable without a receiver");
    }

    if (callable->asScriptCallable() != nullptr) {
        addOpCode(OpCodes::op_call_script_function);
        addScriptCallTarget(callable->getId());
    } else if (m_runtime->getNativeFunction(callable->getId()) != nullptr) {
        addOpCode(OpCodes::op_call_native_function);
        addId(callable->getId().id);
    } else {
        reportInternalError("Unsupported receiverless callable");
    }
}

void Compiler::addMethodCallInstruction(const Method* method) {
    if (method->asScriptMethod() != nullptr) {
        addOpCode(method->getReceiverType() != nullptr ? OpCodes::op_call_script_method : OpCodes::op_call_script_function);
        addScriptCallTarget(method->getId());
    } else {
        addOpCode(OpCodes::op_call_native_method);
        addId(method->getId().id);
    }
}

void Compiler::addFunctionCallIntoLocal(
    const CallableId targetFunctionId,
    ScriptCallableBase* function,
    const ArgumentList* arguments,
    const VariableId destinationId
) {
    const auto* target = m_runtime->getCallable(targetFunctionId);
    if (target == nullptr || target->getReceiverType() != nullptr || function == nullptr || arguments == nullptr) {
        reportInternalError("Struct destination call requires a resolved function, caller, and arguments");
    }
    const auto* returnType = target->getReturnType();
    const auto* destinationType = function->getVariableType(destinationId);
    if (returnType == nullptr || !returnType->isStruct() || destinationType == nullptr ||
        !returnType->sameType(destinationType) || arguments->getReceiverType() != nullptr) {
        reportInternalError("Struct destination call requires a same-type local and free-function arguments");
    }
    const auto layout = target->getCallStorageLayout(arguments->getArgumentCount());
    const auto destinationOffset = function->getVariableOffset(destinationId);
    addOpCode(OpCodes::op_push_this);
    if (layout.returnOffset.has_value()) {
        addOpCode(OpCodes::op_local_address_push);
        addIndex(destinationOffset);
    }
    arguments->compile(this, function);
    addReceiverlessCallInstruction(target);
    addFreeArguments(arguments);
    if (layout.returnOffset.has_value()) {
        addOpCode(OpCodes::op_pop_1);
    }
    addOpCode(OpCodes::op_pop_this);
}

void Compiler::addFunctionCallIntoReturn(
    const CallableId targetFunctionId,
    ScriptCallableBase* function,
    const ArgumentList* arguments
) {
    const auto* target = m_runtime->getCallable(targetFunctionId);
    if (target == nullptr || target->getReceiverType() != nullptr || function == nullptr || arguments == nullptr) {
        reportInternalError("Struct return call requires a resolved function, caller, and arguments");
    }
    const auto* returnType = target->getReturnType();
    if (returnType == nullptr || !returnType->isStruct() || function->getReturnType() != returnType ||
        arguments->getReceiverType() != nullptr) {
        reportInternalError("Struct return call requires a matching caller result and free-function arguments");
    }
    const auto layout = target->getCallStorageLayout(arguments->getArgumentCount());
    const auto callerLayout = function->getCallStorageLayout();
    if (layout.returnOffset.has_value() != callerLayout.returnOffset.has_value()) {
        reportInternalError("Struct return call requires matching destination storage");
    }
    addOpCode(OpCodes::op_push_this);
    if (layout.returnOffset.has_value()) {
        addOpCode(OpCodes::op_storage_parameter_address_push);
        addIndex(*callerLayout.returnOffset);
        addIndex(0);
    }
    arguments->compile(this, function);
    addReceiverlessCallInstruction(target);
    addFreeArguments(arguments);
    if (layout.returnOffset.has_value()) {
        addOpCode(OpCodes::op_pop_1);
    }
    addOpCode(OpCodes::op_pop_this);
}

void Compiler::addStructMethodCall(
    const CallableId methodId,
    ScriptCallableBase* function,
    const ArgumentList* arguments,
    const IdentifierDefinition& receiver,
    const VariableId destinationId
) {
    if (function == nullptr) {
        reportInternalError("Struct method call requires a resolved caller");
    }
    auto root = receiver;
    switch (root.identifierType) {
    case IdentifierType::FunctionVariable:
        root.valueType = function->getVariableType(root.variableId);
        break;
    case IdentifierType::Parameter:
        (void)function->getParameterOffset(root.parameterId);
        root.valueType = function->getParameterType(root.parameterId);
        break;
    case IdentifierType::Receiver:
        root.valueType = function->getClassType();
        break;
    default:
        reportInternalError("Struct method receiver requires local, parameter, or borrowed receiver storage");
    }
    addStructMethodCall(methodId, function, arguments, StorageLocation(root), destinationId);
}

void Compiler::addStructMethodCall(
    const CallableId methodId,
    ScriptCallableBase* function,
    const ArgumentList* arguments,
    const StorageLocation& receiver,
    const VariableId destinationId
) {
    const auto* method = m_runtime->getMethod(methodId);
    if (method == nullptr || function == nullptr || arguments == nullptr ||
        arguments->getReceiverType() != nullptr) {
        reportInternalError("Struct method call requires a resolved method, caller, and explicit arguments");
    }
    const auto* receiverType = method->getClassType();
    const auto* returnType = method->getReturnType();
    if (receiverType == nullptr || !receiverType->isStruct() || returnType == nullptr) {
        reportInternalError("Struct method call requires a resolved struct receiver and return type");
    }
    if (receiver.getType() != receiverType) {
        reportInternalError("Struct method receiver storage has the wrong type");
    }
    receiver.validate(function);
    const auto returnsStruct = returnType->isStruct();
    if ((returnsStruct && (destinationId.isInvalid() || function->getVariableType(destinationId) != returnType)) ||
        (!returnsStruct && destinationId.isValid())) {
        reportInternalError("Struct method result requires a matching local only for struct returns");
    }
    const auto layout = method->getCallStorageLayout(arguments->getArgumentCount());
    receiver.emitRetainOwner(*this, function);
    if (layout.returnOffset.has_value()) {
        addOpCode(OpCodes::op_local_address_push);
        addIndex(function->getVariableOffset(destinationId));
    }
    if (layout.receiverOffset.has_value()) {
        receiver.emitAddress(*this, function, layout.returnOffset.has_value() ? 1 : 0);
    }
    arguments->compile(this, function);
    addMethodCallInstruction(method);
    addFreeArguments(arguments);
    const auto hiddenSlotCount = layout.stackSlotCount - layout.argumentSlotCount;
    if (hiddenSlotCount == 1) {
        addOpCode(OpCodes::op_pop_1);
    } else if (hiddenSlotCount == 2) {
        addOpCode(OpCodes::op_pop_2);
    }
    receiver.emitFreeOwner(*this, function);
}

void Compiler::addStructMethodCallIntoReturn(
    const CallableId methodId,
    ScriptCallableBase* function,
    const ArgumentList* arguments,
    const StorageLocation& receiver
) {
    const auto* method = m_runtime->getMethod(methodId);
    if (method == nullptr || function == nullptr || arguments == nullptr ||
        arguments->getReceiverType() != nullptr) {
        reportInternalError("Struct method return call requires a resolved method, caller, and explicit arguments");
    }
    const auto* receiverType = method->getClassType();
    const auto* returnType = method->getReturnType();
    if (receiverType == nullptr || !receiverType->isStruct() || returnType == nullptr ||
        !returnType->isStruct() || function->getReturnType() != returnType ||
        receiver.getType() != receiverType) {
        reportInternalError("Struct method return call requires matching receiver storage and caller result");
    }
    receiver.validate(function);
    const auto layout = method->getCallStorageLayout(arguments->getArgumentCount());
    const auto callerLayout = function->getCallStorageLayout();
    if (layout.returnOffset.has_value() != callerLayout.returnOffset.has_value()) {
        reportInternalError("Struct method return call requires matching destination storage");
    }
    receiver.emitRetainOwner(*this, function);
    if (layout.returnOffset.has_value()) {
        addOpCode(OpCodes::op_storage_parameter_address_push);
        addIndex(*callerLayout.returnOffset);
        addIndex(0);
    }
    if (layout.receiverOffset.has_value()) {
        receiver.emitAddress(*this, function, layout.returnOffset.has_value() ? 1 : 0);
    }
    arguments->compile(this, function);
    addMethodCallInstruction(method);
    addFreeArguments(arguments);
    const auto hiddenSlotCount = layout.stackSlotCount - layout.argumentSlotCount;
    if (hiddenSlotCount == 1) {
        addOpCode(OpCodes::op_pop_1);
    } else if (hiddenSlotCount == 2) {
        addOpCode(OpCodes::op_pop_2);
    }
    receiver.emitFreeOwner(*this, function);
}

void Compiler::addObjectMethodCallIntoLocal(
    const CallableId methodId,
    ScriptCallableBase* function,
    const ArgumentList* arguments,
    Expression& receiver,
    const VariableId destinationId
) {
    const auto* method = m_runtime->getMethod(methodId);
    if (method == nullptr || function == nullptr || arguments == nullptr ||
        arguments->getReceiverType() != nullptr) {
        reportInternalError("Object method destination call requires a resolved method, caller, and explicit arguments");
    }
    const auto* ownerType = method->getClassType();
    const auto* receiverType = receiver.getType();
    const auto* returnType = method->getReturnType();
    if (ownerType == nullptr || !ownerType->isClass() || receiverType == nullptr ||
        !receiverType->isClass() || !ownerType->acceptsArgument(receiverType) ||
        returnType == nullptr || !returnType->isStruct() ||
        destinationId.isInvalid() || function->getVariableType(destinationId) != returnType) {
        reportInternalError("Object method destination call requires a class receiver and matching struct local");
    }
    const auto layout = method->getCallStorageLayout(arguments->getArgumentCount());
    addOpCode(OpCodes::op_push_this);
    receiver.compile(this, function, ExpressionTarget::Intermediate);
    addPushIntermediate(receiverType);
    if (layout.returnOffset.has_value()) {
        addOpCode(OpCodes::op_local_address_push);
        addIndex(function->getVariableOffset(destinationId));
    }
    arguments->compile(this, function);
    if (method->getReceiverType() != nullptr) {
        addOpCode(OpCodes::op_bind_this_from_stack);
        addIndex(layout.stackSlotCount);
    }

    addMethodCallInstruction(method);
    addFreeArguments(arguments);
    if (layout.returnOffset.has_value()) {
        addOpCode(OpCodes::op_pop_1);
    }
    receiverType->emitFreeStackValue(*this, 0);
    addOpCode(OpCodes::op_pop_1);
    addOpCode(OpCodes::op_pop_this);
}

void Compiler::addObjectMethodCallIntoReturn(
    const CallableId methodId,
    ScriptCallableBase* function,
    const ArgumentList* arguments,
    Expression& receiver
) {
    const auto* method = m_runtime->getMethod(methodId);
    if (method == nullptr || function == nullptr || arguments == nullptr ||
        arguments->getReceiverType() != nullptr) {
        reportInternalError("Object method return call requires a resolved method, caller, and explicit arguments");
    }
    const auto* ownerType = method->getClassType();
    const auto* receiverType = receiver.getType();
    const auto* returnType = method->getReturnType();
    if (ownerType == nullptr || !ownerType->isClass() || receiverType == nullptr ||
        !receiverType->isClass() || !ownerType->acceptsArgument(receiverType) ||
        returnType == nullptr || !returnType->isStruct() || function->getReturnType() != returnType) {
        reportInternalError("Object method return call requires a class receiver and matching caller result");
    }
    const auto layout = method->getCallStorageLayout(arguments->getArgumentCount());
    const auto callerLayout = function->getCallStorageLayout();
    if (layout.returnOffset.has_value() != callerLayout.returnOffset.has_value()) {
        reportInternalError("Object method return call requires matching destination storage");
    }
    addOpCode(OpCodes::op_push_this);
    receiver.compile(this, function, ExpressionTarget::Intermediate);
    addPushIntermediate(receiverType);
    if (layout.returnOffset.has_value()) {
        addOpCode(OpCodes::op_storage_parameter_address_push);
        addIndex(*callerLayout.returnOffset);
        addIndex(0);
    }
    arguments->compile(this, function);
    if (method->getReceiverType() != nullptr) {
        addOpCode(OpCodes::op_bind_this_from_stack);
        addIndex(layout.stackSlotCount);
    }

    addMethodCallInstruction(method);
    addFreeArguments(arguments);
    if (layout.returnOffset.has_value()) {
        addOpCode(OpCodes::op_pop_1);
    }
    receiverType->emitFreeStackValue(*this, 0);
    addOpCode(OpCodes::op_pop_1);
    addOpCode(OpCodes::op_pop_this);
}

void Compiler::addObjectSetterCall(
    const CallableId methodId,
    ScriptCallableBase* function,
    Expression& receiver,
    Expression& value,
    const VariableId stagingId
) {
    const auto* method = m_runtime->getMethod(methodId);
    const auto* receiverType = receiver.getType();
    const auto* valueType = value.getType();
    if (method == nullptr || function == nullptr || receiverType == nullptr ||
        !receiverType->isClass() || valueType == nullptr || method->getClassType() == nullptr ||
        !method->getClassType()->acceptsArgument(receiverType) || method->getParameterCount() != 1 ||
        method->getParameters()[0].type == nullptr ||
        !method->getParameters()[0].type->acceptsArgument(valueType) ||
        method->getReturnType() == nullptr || !method->getReturnType()->isVoid()) {
        reportInternalError("Object setter call requires a matching class receiver and one-argument void method");
    }
    if (method->getParameterStorageSize() != valueType->getSize()) {
        reportInternalError("Object setter call requires a complete value argument matching the parameter storage");
    }
    if (valueType->isStruct() &&
        (stagingId.isInvalid() || function->getVariableType(stagingId) != valueType)) {
        reportInternalError("Object setter call requires a matching reserved struct staging local");
    }
    addOpCode(OpCodes::op_push_this);
    receiver.compile(this, function, ExpressionTarget::Intermediate);
    addPushIntermediate(receiverType);
    if (valueType->isStruct()) {
        value.compileIntoLocal(this, function, stagingId);
        const auto offset = function->getVariableOffset(stagingId);
        valueType->emitPushFunctionVariable(*this, offset);
        valueType->emitFreeFunctionVariable(*this, offset);
    } else {
        value.compile(this, function, ExpressionTarget::Stack);
    }
    addOpCode(OpCodes::op_bind_this_from_stack);
    addIndex(method->getParameterStorageSize());
    addMethodCallInstruction(method);
    valueType->emitFreeStackValue(*this, 0);
    const auto size = valueType->getSize();
    if (size != 0) {
        addOpCode(OpCodes::op_pop_n);
        addIndex(size);
    }
    receiverType->emitFreeStackValue(*this, 0);
    addOpCode(OpCodes::op_pop_1);
    addOpCode(OpCodes::op_pop_this);
}

void Compiler::addStructSetterCall(
    const CallableId methodId,
    ScriptCallableBase* function,
    const StorageLocation& receiver,
    Expression& value,
    const VariableId stagingId
) {
    const auto* method = m_runtime->getMethod(methodId);
    const auto* valueType = value.getType();
    if (
        method == nullptr || function == nullptr || receiver.getType() == nullptr ||
        !receiver.getType()->isStruct() || method->getClassType() != receiver.getType() ||
        method->getParameterCount() != 1 || method->getParameters()[0].type != valueType ||
        method->getReturnType() == nullptr || !method->getReturnType()->isVoid()
    ) {
        reportInternalError("Struct setter call requires matching receiver storage and one-argument void method");
    }

    receiver.validate(function);
    const auto layout = method->getCallStorageLayout(valueType->getSize());
    receiver.emitRetainOwner(*this, function);
    if (layout.receiverOffset.has_value()) {
        receiver.emitAddress(*this, function);
    }

    if (valueType->isStruct()) {
        if (stagingId.isInvalid() || function->getVariableType(stagingId) != valueType) {
            reportInternalError("Struct setter call requires a matching reserved struct staging local");
        }

        value.compileIntoLocal(this, function, stagingId);
        const auto offset = function->getVariableOffset(stagingId);
        valueType->emitPushFunctionVariable(*this, offset);
        valueType->emitFreeFunctionVariable(*this, offset);
    } else {
        value.compile(this, function, ExpressionTarget::Stack);
    }

    addMethodCallInstruction(method);
    valueType->emitFreeStackValue(*this, 0);
    if (layout.stackSlotCount != 0) {
        addOpCode(OpCodes::op_pop_n);
        addIndex(layout.stackSlotCount);
    }

    receiver.emitFreeOwner(*this, function);
}

void Compiler::addFreeArguments(const ArgumentList* arguments) {
    const auto stackCount = arguments->getStackCount();

    if (stackCount == 0) {
        return;
    }

    // Arguments are pushed right-to-left, so the first argument is at the top of the stack. Offsets account for
    // arguments occupying more than one slot. An owned evaluated receiver follows the arguments.
    NomadIndex stackOffset = 0;

    for (const auto& argument : arguments->getArguments()) {
        if (const auto* argumentType = argument->getType()) {
            argumentType->emitFreeStackValue(*this, stackOffset);
        }

        stackOffset += argument->getStackValueCount();
    }

    if (const auto* receiverType = arguments->getReceiverType()) {
        receiverType->emitFreeStackValue(*this, stackOffset);
    }
    switch (stackCount) {
    case 1:
        addOpCode(OpCodes::op_pop_1);
        break;

    case 2:
        addOpCode(OpCodes::op_pop_2);
        break;

    case 3:
        addOpCode(OpCodes::op_pop_3);
        break;

    default:
        addOpCode(OpCodes::op_pop_n);
        addIndex(stackCount);
    }
}

NomadIndex Compiler::addNativeFunctionCall(const CallableId nativeFunctionId, ScriptCallableBase* function, const ArgumentList* arguments) {
    addOpCode(OpCodes::op_push_this);
    arguments->compile(this, function);
    addOpCode(OpCodes::op_call_native_function);
    addId(nativeFunctionId.id);
    addFreeArguments(arguments);
    addOpCode(OpCodes::op_pop_this);

    return m_instructions.size() - 1;
}

NomadIndex Compiler::addScriptObjectCreation(
    const CallableId constructorId,
    ScriptCallableBase* function,
    const ArgumentList* arguments
) {
    addOpCode(OpCodes::op_push_this);
    arguments->compile(this, function);
    addOpCode(OpCodes::op_create_script_object);
    addId(constructorId.id);
    addFreeArguments(arguments);
    addOpCode(OpCodes::op_pop_this);

    return m_instructions.size() - 1;
}

NomadIndex Compiler::addNativeObjectCreation(const CallableId constructorId, ScriptCallableBase* function, const ArgumentList* arguments) {
    addOpCode(OpCodes::op_push_this);
    arguments->compile(this, function);
    addOpCode(OpCodes::op_create_native_object);
    addId(constructorId.id);
    addFreeArguments(arguments);
    addOpCode(OpCodes::op_pop_this);

    return m_instructions.size() - 1;
}

void Compiler::addStructCreationIntoLocal(
    const CallableId constructorId,
    ScriptCallableBase* function,
    const ArgumentList* arguments,
    const VariableId destinationId
) {
    const auto* constructor = m_runtime->getConstructor(constructorId);
    const auto* type = constructor != nullptr ? constructor->getConstructedType() : nullptr;
    if (type == nullptr || !type->isStruct() ||
        function->getVariableType(destinationId) != type) {
        reportInternalError("Struct creation requires a resolved constructor and matching local destination");
    }
    const auto offset = function->getVariableOffset(destinationId);
    type->emitFreeFunctionVariable(*this, offset);
    const auto layout = constructor->getCallStorageLayout(arguments->getArgumentCount());
    if (layout.receiverOffset.has_value()) {
        addOpCode(OpCodes::op_local_address_push);
        addIndex(offset);
    }
    arguments->compile(this, function);
    addOpCode(constructor->asNativeConstructor() != nullptr
        ? OpCodes::op_create_native_struct : OpCodes::op_create_script_struct);
    addId(constructorId.id);
    addIndex(layout.receiverOffset.value_or(NOMAD_INVALID_INDEX));
    addFreeArguments(arguments);
    if (layout.receiverOffset.has_value()) {
        addOpCode(OpCodes::op_pop_1);
    }
}

void Compiler::addStructCreationIntoReturn(
    const CallableId constructorId,
    ScriptCallableBase* function,
    const ArgumentList* arguments
) {
    const auto* constructor = m_runtime->getConstructor(constructorId);
    const auto* type = constructor != nullptr ? constructor->getConstructedType() : nullptr;
    if (type == nullptr || !type->isStruct() || function == nullptr || arguments == nullptr ||
        function->getReturnType() != type || arguments->getReceiverType() != nullptr) {
        reportInternalError("Struct return creation requires a resolved constructor, matching caller result, and arguments");
    }
    const auto layout = constructor->getCallStorageLayout(arguments->getArgumentCount());
    const auto callerLayout = function->getCallStorageLayout();
    if (layout.receiverOffset.has_value() != callerLayout.returnOffset.has_value()) {
        reportInternalError("Struct return creation requires matching destination storage");
    }
    if (callerLayout.returnOffset.has_value()) {
        type->emitFreeStorageParameter(*this, *callerLayout.returnOffset, 0);
        addOpCode(OpCodes::op_storage_parameter_address_push);
        addIndex(*callerLayout.returnOffset);
        addIndex(0);
    }
    arguments->compile(this, function);
    addOpCode(constructor->asNativeConstructor() != nullptr
        ? OpCodes::op_create_native_struct : OpCodes::op_create_script_struct);
    addId(constructorId.id);
    addIndex(layout.receiverOffset.value_or(NOMAD_INVALID_INDEX));
    addFreeArguments(arguments);
    if (layout.receiverOffset.has_value()) {
        addOpCode(OpCodes::op_pop_1);
    }
}

NomadIndex Compiler::addScriptMethodCall(
    const CallableId memberId,
    ScriptCallableBase* function,
    const ArgumentList* arguments
) {
    arguments->compile(this, function);
    const auto* method = m_runtime->getMethod(memberId);
    if (method->getReceiverType() != nullptr) {
        addOpCode(OpCodes::op_bind_this_from_stack);
        addIndex(arguments->getArgumentCount());
    }

    addOpCode(method->getReceiverType() != nullptr ? OpCodes::op_call_script_method : OpCodes::op_call_script_function);
    addScriptCallTarget(memberId);

    addFreeArguments(arguments);
    addOpCode(OpCodes::op_pop_this);

    return m_instructions.size() - 1;
}

NomadIndex Compiler::addNativeMethodCall(
    const CallableId memberId,
    ScriptCallableBase* function,
    const ArgumentList* arguments
) {
    arguments->compile(this, function);
    addOpCode(OpCodes::op_bind_this_from_stack);
    addIndex(arguments->getArgumentCount());
    addOpCode(OpCodes::op_call_native_method);
    addId(memberId.id);

    addFreeArguments(arguments);
    addOpCode(OpCodes::op_pop_this);

    return m_instructions.size() - 1;
}

void Compiler::setOpCode(const NomadIndex index, const NomadString& opCodeName) {
    const auto opCodeId = m_runtime->getInstructionId(opCodeName);

    if (opCodeId.isInvalid()) {
        reportInternalError("Unknown op code: " + opCodeName);
    }

    setOpCode(index, opCodeId);
}

void Compiler::setOpCode(NomadIndex index, OpCodeId opCodeId) {
    auto fn = m_runtime->getInstructionFn(opCodeId);

    if (fn == nullptr) {
        reportInternalError("Unknown op code: " + toString(opCodeId.id));
    }

    m_instructions[index].fn = fn;
}


void Compiler::setId(NomadIndex index, NomadId id) {
    m_instructions[index].value.setIdValue(id);
}

void Compiler::setIndex(NomadIndex index, NomadIndex value) {
    m_instructions[index].value.setIndexValue(value);
}

void Compiler::preParseFunction(CompilerContext* context, ScriptCompilation& scriptFile, const bool hubsOnly) {
    const CompilerHubScope scriptScope(*context, {});
    const CompilerSourceScope sourceScope(*context, scriptFile.script.source);
    auto function = m_runtime->getScriptCallable(scriptFile.functionId);
    auto& tokens = *scriptFile.tokens;

    tokens.reset();

    struct DeclarationBlock {
        NomadString hub;
        bool isHub;
    };
    std::vector<DeclarationBlock> blocks;
    while (tokens.nextLine()) {
        const auto statement = tokens.next().textValue;
        const auto variableIndex = statement == "private" ? NomadIndex{1} : NomadIndex{0};
        const auto hubVariable = !blocks.empty() && blocks.back().isHub &&
            tokens.getTokenCount() >= variableIndex + 3 &&
            tokens.getTokenTypeAt(variableIndex) == TokenType::Identifier &&
            tokens.getTokenAt(variableIndex + 1) == "=";
        if (hubVariable) {
            if (hubsOnly) {
                const CompilerDeclarationScope declarationScope(*context, statement == "private");
                const auto variableName = tokens.getTokenAt(variableIndex);
                const auto name = getDeclarationName(context, variableName);
                if (variableName.find('.') != NomadString::npos) {
                    context->addError("Hub variable declarations require an unqualified member name", &tokens);
                } else if (!m_hubVariableDeclarations.insert(name).second) {
                    context->addError("Hub variable '" + variableName + "' has more than one initializer", &tokens);
                } else if (m_runtime->registerHubVariable(name).isInvalid()) {
                    context->addError("Hub member '" + variableName + "' is already declared or conflicts with an identifier", &tokens);
                }
            }

            for (auto count = parser::countBlockOpenings(this, &tokens); count > 0; --count) {
                blocks.push_back({context->getHub(), false});
            }

            continue;
        }

        if (statement == "end") {
            if (!blocks.empty()) {
                context->setHub(std::move(blocks.back().hub));
                blocks.pop_back();
            }

            for (auto count = parser::countBlockOpenings(this, &tokens); count > 0; --count) {
                blocks.push_back({context->getHub(), false});
            }

            continue;
        }
        PreParseStatementFn preParseStatementFn;
        ParseStatementFn parseStatementFn;
        StatementAvailability availability;
        if (getParseStatementFn(statement, parseStatementFn, availability) &&
            availability == StatementAvailability::Interpreter) {
            continue;
        }
        const auto previousHub = context->getHub();
        if (getPreParseStatementFn(statement, preParseStatementFn) && preParseStatementFn) {
            (void)preParseStatementFn(
                context, function, &tokens,
                hubsOnly ? PreParsePhase::Declarations : PreParsePhase::Signatures
            );
        }
        if (context->getHub() != previousHub) {
            blocks.push_back({previousHub, true});
            continue;
        }

        if (hubsOnly && statement == "enum") {
            while (tokens.nextLine() && !tokens.is("end")) {}
            continue;
        }
        if (statement == "enum") {
            continue; // Enum pre-parsing consumes its own closing end.
        }
        for (auto count = parser::countBlockOpenings(this, &tokens); count > 0; --count) {
            blocks.push_back({context->getHub(), false});
        }
    }
    context->setHub({});
}


void Compiler::parseFunction(CompilerContext* context, ScriptCompilation& file) {
    const CompilerHubScope scriptScope(*context, {});
    const CompilerSourceScope sourceScope(*context, file.script.source);
    auto ast = std::make_unique<FunctionNode>(0, 0);
    auto& tokens = *file.tokens;

    tokens.reset();

    // Statements with errors are skipped so the following lines are still parsed.
    while (tokens.nextLine()) {
        const auto function = m_runtime->getScriptCallable(file.functionId);

        auto statement = parser::parseLine(context, function, &tokens);

        if (statement) {
            ast->addStatement(std::move(statement));
        }
    }

    ast->setEndSpan(tokens.getLineCount(), 0);

    setFunctionBody(file.functionId, std::move(ast));
}

bool Compiler::resolveFunction(CompilerContext* context, const FunctionCompilation& source) {
    const auto kind = source.kind;
    auto* function = source.function;
    auto* ast = source.ast.get();
    if (kind == CompilationCallableTarget::PropertySetter) {
        const auto properties = m_runtime->getTypeManager().getProperties();
        const auto property = std::ranges::find_if(properties, [function](const auto* candidate) {

            return candidate->getSetterCallableId() == function->getId();
        });
        if (property == properties.end()) {
            reportInternalError("Property setter has no property declaration");
        }

        const auto* type = (*property)->getValueType();
        if (type == nullptr || type->isVoid()) {
            context->addError(
                "Cannot determine the type of property '" + (*property)->getName() + "'",
                function->getPath(), ast->getLine(), ast->getColumn()
            );

            return false;
        }

        function->addParameter("value", type, "");
        function->setReturnType(m_runtime->getVoidType());
    }

    if (kind == CompilationCallableTarget::HubInitializer) {
        CompilerContext initializerContext(this, context->getOptions(), context->getMode(), nullptr, true);
        initializerContext.setHub(function->getHub());
        const auto resolved = ast->resolve(&initializerContext, function);
        context->addDiagnostics(initializerContext.getDiagnostics());
        return resolved;
    }
    return ast->resolve(context, function);
}

void Compiler::checkReturnPaths(CompilerContext* context, const FunctionCompilation& source) const {
    if (source.kind == CompilationCallableTarget::Constructor) return;
    const auto* returnType = source.function->getReturnType();

    if (source.kind == CompilationCallableTarget::PropertyGetter &&
        (returnType == nullptr || returnType->isVoid())) {
        context->addError(
            "Property getters must return a non-void value on every path",
            source.function->getPath(), source.ast->getLine(), source.ast->getColumn()
        );

        return;
    }

    if (returnType == nullptr || returnType->isVoid() || source.ast->alwaysReturns()) {
        return;
    }

    context->addError(
        "Missing `return` at the end of function '" + source.function->getQualifiedName() + "'. It returns `" +
            returnType->getTypeName() + "`, so every path must end with a `return`",
        source.function->getPath(),
        source.ast->getEndLine(),
        source.ast->getEndColumn()
    );
}

void Compiler::inferTypes(CompilerContext* context) {
    // Return and variable types are inferred while resolving, so a function can depend on a type that is only discovered
    // by a function resolved after it. Resolve until no new type is discovered and discard the diagnostics: the final
    // resolve pass reports errors once, when every type that can be inferred is known.
    auto inferredTypes = collectInferredTypes();

    // Each changing pass settles a type dependency or a callable receiver requirement.
    for (auto pass = std::size_t{1};; ++pass) {
        if (pass > inferredTypes.size() + m_functions.size() + 1) {
            reportError("Type inference did not converge");
        }

        CompilerContext inferenceContext(this, context->getOptions(), context->getMode());
        const auto pendingCallbacks = std::ranges::any_of(m_functions, [](const auto& source) {
            return source.function->isCallbackSignaturePending();
        });

        // Contextual method references may append ordinary callback adapters.
        for (auto index = NomadIndex{0}; index < m_functions.size(); ++index) {
            try {
                (void)resolveFunction(&inferenceContext, m_functions[index]);
            } catch (const NomadBug&) {
                throw;
            } catch (const NomadException&) {
                // The final resolve pass reports it.
            }
        }

        auto updatedTypes = collectInferredTypes();

        const auto receiversChanged = pendingCallbacks && determineReceiverRequirements();
        if (updatedTypes == inferredTypes && !receiversChanged) {
            break;
        }

        inferredTypes = std::move(updatedTypes);
    }

    // Functions without a `return` statement return void.
    for (const auto& source: m_functions) {
        if (source.function->getReturnType() == nullptr && !m_returningFunctions.contains(source.function->getId())) {
            source.function->setReturnType(m_runtime->getVoidType());
        }
    }
}

bool Compiler::determineReceiverRequirements() {
    std::unordered_set<CallableId, IdHash> receiverUses;
    for (const auto& source : m_functions) {
        if (!source.ast->usesReceiver()) {
            continue;
        }

        for (const auto* scope = source.function; scope != nullptr;
            scope = m_runtime->getScriptCallable(scope->getParentId())) {
            receiverUses.insert(scope->getId());
            if (scope->getCallbackReceiverType() != nullptr) {
                break;
            }
        }
    }

    auto changed = false;
    for (const auto& source : m_functions) {
        auto* method = dynamic_cast<ScriptMethod*>(source.function);
        if (method != nullptr && source.kind == CompilationCallableTarget::Function &&
            !isObjectScriptInitializer(method)) {
            const auto required = receiverUses.contains(method->getId());
            changed = changed || (method->getReceiverType() != nullptr) != required;
            method->setReceiverRequired(required);
        }
    }

    return changed;
}

void Compiler::checkPublicTypeExposure(CompilerContext* context) const {
    const auto reportExposure = [&](const Type* type, const NomadString& declaration, const ScriptCallableBase* source) {
        if (const auto* privateType = m_runtime->getInaccessibleType(type)) {
            context->addError(
                "Public " + 
                declaration + 
                " exposes private type '" +
                m_runtime->getDeclarationName(privateType->getTypeName()) + 
                "'",
                source != nullptr ? source->getPath() : NomadString{},
                source != nullptr ? source->getSourceStartLine() : NOMAD_INVALID_INDEX,
                0
            );
        }
    };

    for (const auto& source : m_functions) {
        const auto* function = source.function;
        if (
            function->isNested() ||
            function->getVisibility() == MemberVisibility::Private ||
            function->getQualifiedName().starts_with('$') ||
            (
                function->getClassType() == nullptr &&
                !m_runtime->canAccessDeclaration(m_runtime->getFunctionLookupKey(function->getId()))
            ) ||
            m_runtime->getInaccessibleType(function->getClassType()) != nullptr ||
            source.kind == CompilationCallableTarget::VariableInitializer ||
            source.kind == CompilationCallableTarget::PropertyGetter ||
            source.kind == CompilationCallableTarget::PropertySetter ||
            source.kind == CompilationCallableTarget::HubInitializer
        ) {
            continue;
        }

        for (const auto& parameter : function->getParameters()) {
            reportExposure(parameter.type, "parameter '" + function->getQualifiedName() + "." + parameter.name + "'", function);
        }

        reportExposure(function->getReturnType(), "return of '" + function->getQualifiedName() + "'", function);
    }

    std::vector<const Type*> types;
    m_runtime->getTypes(types);
    for (const auto* type : types) {
        const auto* owner = type->asCompositeType();
        if (owner == nullptr || type->isInternal() || m_runtime->getInaccessibleType(type) != nullptr) {
            continue;
        }

        const ScriptCallableBase* declarationSource = nullptr;
        for (const auto& source : m_functions) {
            if (source.function->getClassType() == type) {
                declarationSource = source.function;
                break;
            }
        }

        for (const auto* variable : owner->getVariables()) {
            if (variable->getVisibility() == MemberVisibility::Public) {
                reportExposure(
                    variable->getValueType(), "variable '" + type->getTypeName() + "." + variable->getName() + "'",
                    declarationSource
                );
            }
        }

        for (const auto* property : owner->getProperties()) {
            if (property->getVisibility() == MemberVisibility::Public) {
                reportExposure(
                    property->getValueType(), "property '" + type->getTypeName() + "." + property->getName() + "'",
                    m_runtime->getScriptCallable(property->getGetterMethodId())
                );
            }
        }
    }

    for (const auto* initializer : m_scriptInitializers) {
        if (!m_runtime->canAccessDeclaration(initializer->getIdentifier())) {
            continue;
        }

        const auto id = m_runtime->getContextVariableId(initializer->getIdentifier());
        if (const auto* privateType = m_runtime->getInaccessibleType(m_runtime->getContextVariableType(id))) {
            context->addError(
                "Public hub variable '" + initializer->getIdentifier() + "' exposes private type '" +
                    m_runtime->getDeclarationName(privateType->getTypeName()) + "'",
                initializer->getSourceName(), initializer->getLine(), initializer->getColumn()
            );
        }

    }

    for (const auto* property : m_runtime->getTypeManager().getProperties()) {
        if (property->getDeclaringHub() != nullptr && property->getVisibility() == MemberVisibility::Public &&
            m_runtime->canAccessDeclaration(property->getName())) {
            reportExposure(
                property->getValueType(), "hub property '" + property->getName() + "'",
                m_runtime->getScriptCallable(property->getGetterCallableId())
            );
        }
    }
}

std::vector<const Type*> Compiler::collectInferredTypes() const {
    std::vector<const Type*> types;

    for (const auto& source: m_functions) {
        types.push_back(source.function->getReturnType());
        for (const auto& parameter : source.function->getParameters()) {
            types.push_back(parameter.type);
        }
        if (const auto* receiver = source.function->getClassType()) {
            for (const auto* property : receiver->asCompositeType()->getVariables()) {
                types.push_back(property->getValueType());
            }
        }

        for (NomadIndex variableIndex = 0; variableIndex < source.function->getVariableCount(); ++variableIndex) {
            types.push_back(source.function->getVariableType(VariableId{toNomadId(variableIndex)}));
        }
    }

    for (auto contextId = m_runtime->getFirstVariableContextId(); contextId.isValid();
         contextId = m_runtime->getNextVariableContextId(contextId)) {
        const auto* variableContext = m_runtime->getVariableContext(contextId);

        for (auto variableId = variableContext->getFirstVariableId(); variableId.isValid();
             variableId = variableContext->getNextVariableId(variableId)) {
            types.push_back(variableContext->getVariableType(variableId));
        }
    }

    for (const auto& field : m_externalFields) {
        types.push_back(m_runtime->getVariable(field.id)->getValueType());
    }

    return types;
}

void Compiler::recordLocalRead(
    const CallableId functionId,
    const VariableId variableId,
    const Expression* expression
) {
    m_localAccess[functionId][variableId].reads.insert(expression);
}

void Compiler::recordLocalAssignment(
    const CallableId functionId,
    const VariableId variableId,
    const AssignmentStatement* statement
) {
    m_localAccess[functionId][variableId].assignments.insert(statement);
}

void Compiler::prepareNamedReturn(const FunctionCompilation& source) {
    auto* function = source.function;
    const auto* type = function->getReturnType();
    if ((source.kind != CompilationCallableTarget::Function &&
         source.kind != CompilationCallableTarget::PropertyGetter) || type == nullptr ||
        !type->isStruct() || type->getSize() == 0) {
        return;
    }

    const Statement* previous = nullptr;
    const Statement* last = nullptr;
    const auto* statements = source.ast->getStatements();
    for (auto index = NomadIndex{0}; index < statements->getStatementCount(); ++index) {
        const auto* statement = statements->getStatement(index);
        if (statement->isDeclaration() || dynamic_cast<const NullStatement*>(statement) != nullptr) {
            continue;
        }
        if (dynamic_cast<const ReturnStatementNode*>(last) != nullptr ||
            (dynamic_cast<const AssignmentStatement*>(statement) == nullptr &&
             dynamic_cast<const MemberAssignmentStatement*>(statement) == nullptr &&
             dynamic_cast<const ExpressionStatement*>(statement) == nullptr &&
             dynamic_cast<const CallStatementNode*>(statement) == nullptr &&
             dynamic_cast<const ReturnStatementNode*>(statement) == nullptr)) {
            return;
        }
        previous = last;
        last = statement;
    }
    const auto* assignment = dynamic_cast<const AssignmentStatement*>(previous);
    const auto* returned = dynamic_cast<const ReturnStatementNode*>(last);
    if (assignment == nullptr || returned == nullptr || returned->getExpression() == nullptr ||
        assignment->getExpression()->getType() != type ||
        !assignment->getExpression()->supportsReturnDestination()) {
        return;
    }
    const auto* identifier = returned->getExpression()->asIdentifierExpression();
    if (identifier == nullptr || identifier->getIdentifier() != assignment->getIdentifier()) {
        return;
    }
    const auto variable = function->getVariableId(assignment->getIdentifier());
    const auto accesses = m_localAccess.find(function->getId());
    if (variable.isInvalid() || accesses == m_localAccess.end()) {
        return;
    }
    const auto entry = accesses->second.find(variable);
    if (entry == accesses->second.end() || entry->second.reads.size() != 1 ||
        !entry->second.reads.contains(identifier) || entry->second.assignments.size() != 1 ||
        !entry->second.assignments.contains(assignment)) {
        return;
    }
    for (const auto& nested : m_functions) {
        if (nested.function->getParentId() == function->getId() && nested.function->isCaptured(variable)) {
            return;
        }
    }
    function->setNamedReturnVariable(variable, assignment->getStagingVariable(), returned->getStagingVariable());
}

void Compiler::compileFunction(const FunctionCompilation& source) {
    auto* function = source.function;
    prepareNamedReturn(source);
    function->setFunctionStart(m_instructions.size());
    addFunctionEntry(function);
    source.ast->compile(this, function);
    // Safety net for the inferred string return type; valid value-returning bodies cannot fall through.
    if (const auto* returnType = function->getReturnType(); returnType != nullptr && returnType->isString()) {
        addLoadStringValue("", ExpressionTarget::Result);
    }
    addFunctionReturn(function);
    function->setFunctionEnd(m_instructions.size());
}

void Compiler::addLoadVariable(const MemberVariableId id) {
    addVariableAccess(id, false);
}

void Compiler::addStoreVariable(const MemberVariableId id) {
    addVariableAccess(id, true);
}

void Compiler::addLoadProperty(const PropertyId id) {
    addOpCode(OpCodes::op_native_property_get);
    addId(id.id);
}

void Compiler::addStoreProperty(const PropertyId id) {
    addOpCode(OpCodes::op_native_property_set);
    addId(id.id);
}

void Compiler::addVariableAccess(const MemberVariableId id, const bool write) {
    const auto* property = m_runtime->getVariable(id);
    if (property == nullptr) {
        reportInternalError("Invalid property for compiled access");
    }

    const auto* type = property->getValueType();
    
    if (type->isStruct()) {
        reportInternalError("Struct property access requires storage addressing");
    }

    if (
        property->getClassType() == nullptr ||
        type->getSize() != 1
    ) {
        reportInternalError("Stored variable access requires class-owned scalar storage");
    }

    if (type->getStorage() == TypeStorage::Object) {
        addOpCode(write ? OpCodes::op_object_stored_property_set : OpCodes::op_object_stored_property_load_r);
    } else {
        addOpCode(write ? OpCodes::op_stored_property_set : OpCodes::op_stored_property_load_r);
    }
    addIndex(property->getClassType()->getFieldOffset(id));
}

void Compiler::compileVariableInitializer(const FunctionCompilation& source) {
    auto* function = source.function;
    const auto* owner = function->getClassType()->asCompositeType();
    function->setFunctionStart(m_instructions.size());
    addFunctionEntry(function);
    source.ast->compile(this, function);
    for (const auto* property : owner->getVariables()) {
        if (property->hasExplicitInitializer()) {
            continue;
        }
        if (owner->isStruct()) {
            if (property->getValueType()->getSize() != 0) {
                IdentifierDefinition receiver;
                receiver.identifierType = IdentifierType::Receiver;
                receiver.valueType = owner;
                StorageLocation(receiver).getVariable(*property).emitAddress(*this, function);
                addOpCode(OpCodes::op_pop_i);
                property->getValueType()->emitInitStorage(*this, 0);
            }
            continue;
        }
        if (property->getValueType()->isStruct()) {
            if (property->getValueType()->getSize() != 0) {
                const auto storage = StorageLocation(property);
                storage.emitRetainOwner(*this, function);
                storage.emitAddress(*this, function);
                addOpCode(OpCodes::op_pop_i);
                property->getValueType()->emitInitStorage(*this, 0);
                storage.emitFreeOwner(*this, function);
            }
            continue;
        }
        addOpCode(OpCodes::op_code_load_default_r);
        addId(property->getValueType()->getId().id);
        addLoadReceiver(function, ExpressionTarget::Intermediate);
        addStoreVariable(property->getId());
        property->getValueType()->emitFreeResult(*this);
        owner->emitFreeIntermediate(*this);
    }
    addFunctionReturn(function);
    function->setFunctionEnd(m_instructions.size());
}

void Compiler::compileConstructor(const FunctionCompilation& source) {
    auto* constructor = source.function;
    constructor->setFunctionStart(m_instructions.size());
    addFunctionEntry(constructor);
    if (constructor->getClassType()->isStruct()) {
        source.ast->compile(this, constructor);
        addFunctionReturn(constructor);
        constructor->setFunctionEnd(m_instructions.size());
        return;
    }
    const auto* type = constructor->getClassType()->asClassType();
    const auto methods = type->getMethods();
    const auto initializer = std::ranges::find_if(methods, [&](const auto* method) {
        return method->getShortName() == type->getInitializerName();
    });
    if (initializer == methods.end()) {
        reportInternalError("Missing class initializer: " + type->getInitializerName());
    }
    addOpCode(OpCodes::op_push_this);
    addOpCode(OpCodes::op_call_script_method);
    addScriptCallTarget((*initializer)->getId());
    addOpCode(OpCodes::op_pop_this);
    source.ast->compile(this, constructor);
    addFunctionReturn(constructor);
    constructor->setFunctionEnd(m_instructions.size());
}

void Compiler::addFunctionEntry(const ScriptCallableBase* function) {
    const auto count = function->getVariableCount();
    const auto storageSize = function->getVariableStorageSize();
    if (storageSize > 0) {
        addOpCode(OpCodes::op_stack_reserve);
        addIndex(storageSize);
    }
    for (auto index = NomadIndex{0}; index < count; ++index) {
        const auto id = VariableId{toNomadId(index)};
        if (function->isVariableStoredLocally(id)) {
            function->getVariableType(id)->emitInitFunctionVariable(*this, function->getVariableOffset(id));
        }
    }
}

void Compiler::addStoreParameter(const NomadIndex offset, const Type* type) {
    type->emitFreeParameter(*this, offset);
    type->emitStoreParameter(*this, offset);
}

void Compiler::addLoadReceiver(ScriptCallableBase* function, const ExpressionTarget target) {
    if (const auto* receiver = function->getClassType(); receiver != nullptr && receiver->isStruct()) {
        if (receiver->getSize() != 0) {
            receiver->emitLoadStorageParameter(*this, *function->getCallStorageLayout().receiverOffset, 0, target);
        }
        return;
    }
    if (function->getClassType() != nullptr) {
        if (target == ExpressionTarget::Intermediate) {
            addOpCode(OpCodes::op_copy_this_to_i);
        } else {
            addOpCode(OpCodes::op_copy_this_to_r);
            addMoveResult(function->getClassType(), target);
        }
    } else {
        const auto parameterId = function->getParameterId("this");
        if (parameterId == NOMAD_INVALID_ID) {
            reportInternalError("Missing receiver capture");
        }
        addLoadParameter(function->getParameterOffset(parameterId), function->getParameterType(parameterId), target);
    }
}

void Compiler::addFunctionReturn(const ScriptCallableBase* function) {
    const NomadIndex variableCount = function->getVariableCount();
    const auto storageSize = function->getVariableStorageSize();
    if (variableCount == 0) {
        addOpCode(OpCodes::op_return);

        return;
    }

    // Free owned variables before releasing the function's variable slots.
    for (auto i = NomadIndex{0}; i < variableCount; ++i) {
        const auto id = VariableId{toNomadId(i)};
        if (function->isVariableStoredLocally(id)) {
            function->getVariableType(id)->emitFreeFunctionVariable(*this, function->getVariableOffset(id));
        }
    }

    switch (storageSize) {
    case 0:
        addOpCode(OpCodes::op_return);
        break;
    case 1:
        addOpCode(OpCodes::op_return_1);
        break;
    case 2:
        addOpCode(OpCodes::op_return_2);
        break;
    case 3:
        addOpCode(OpCodes::op_return_3);
        break;
    default:
        addOpCode(OpCodes::op_return_n);
        addIndex(storageSize);
    }
}

void Compiler::registerScript(CompilerContext* context, const ScriptSource& script) {
    if (m_scripts.size() >= toNomadIndex(NOMAD_ID_MAX)) {
        context->addError("Maximum number of scripts reached", script.source.sourceName,
            NOMAD_INVALID_INDEX, NOMAD_INVALID_INDEX);
        return;
    }
    auto source = script;
    if (source.source.filePath) {
        try {
            for (const auto& root : m_objectScriptRoots) {
                if (!getSourceRelativePath(root.path, *source.source.filePath)) {
                    continue;
                }

                if (!source.receiverTypeName.empty() && source.receiverTypeName != root.receiverTypeName) {
                    context->addError("Object script has conflicting receiver types '" +
                        source.receiverTypeName + "' and '" + root.receiverTypeName + "'",
                        source.source.sourceName, NOMAD_INVALID_INDEX, NOMAD_INVALID_INDEX);

                    return;
                }

                source.receiverTypeName = root.receiverTypeName;
            }
        } catch (const std::filesystem::filesystem_error& error) {
            context->addError(error.what(), source.source.sourceName, NOMAD_INVALID_INDEX, NOMAD_INVALID_INDEX);

            return;
        }
    }

    if (source.receiverTypeName.empty() && m_runtime->functionExists(source.scriptName)) {
        const auto* existing = m_runtime->getScriptFunction(m_runtime->getScriptFunctionId(source.scriptName));
        context->addError(
            "Function name '" + source.scriptName + "' is already used" +
                (existing != nullptr ? " by '" + existing->getPath() + "'" : ""),
            source.source.sourceName,
            NOMAD_INVALID_INDEX,
            NOMAD_INVALID_INDEX
        );

        return;
    }

    const auto scriptId = toNomadId(m_scripts.size());
    m_scripts.push_back({std::move(source), nullptr, CallableId::INVALID});
    if (!m_scripts.back().script.receiverTypeName.empty()) {

        return;
    }

    const auto functionId = createFunction(context, scriptId, script.scriptName);
    if (functionId.isInvalid()) {
        m_scripts.pop_back();
        return;
    }
    m_scripts.back().functionId = functionId;
    m_runtime->getScriptCallable(functionId)->setScriptEntry(true);
}

void Compiler::registerObjectScript(CompilerContext* context, const NomadId scriptId) {
    auto& file = m_scripts[toNomadIndex(scriptId)];
    const auto& script = file.script;
    const auto* type = m_runtime->getTypeByName(script.receiverTypeName);
    const auto* owner = type != nullptr && !type->isInternal() && m_runtime->getInaccessibleType(type) == nullptr ?
        type->asClassType() : nullptr;
    if (owner == nullptr) {
        context->addError(
            "Object script requires a registered public class receiver: '" + script.receiverTypeName + "'",
            script.source.sourceName, NOMAD_INVALID_INDEX, NOMAD_INVALID_INDEX
        );

        return;
    }

    const auto id = m_runtime->registerScriptClassMethod(
        owner->getId(),
        script.scriptName,
        {},
        script.source.sourceName,
        script.source.text
    );
    if (id.isInvalid()) {
        context->addError(
            "Cannot register object script method '" + script.scriptName + "' on '" + script.receiverTypeName + "'",
            script.source.sourceName, NOMAD_INVALID_INDEX, NOMAD_INVALID_INDEX
        );

        return;
    }

    file.functionId = id;
    auto* function = m_runtime->getScriptCallable(id);
    function->setDeclarationSource(script.source.sourceName, script.source.getIdentity());
    function->setSourceProvenance(script.owner, getRelativeSourcePath(script));
    function->setScriptEntry(true);
    m_functions.push_back({scriptId, {}, m_runtime->getScriptCallable(id), CompilationCallableTarget::Function});
}

CallableId Compiler::createFunction(
    CompilerContext* context,
    const NomadId scriptId,
    const NomadString& functionName,
    const CompilationCallableTarget kind,
    std::vector<Parameter> parameters
) {
    if (context == nullptr || context->getCompiler() != this) {
        throw NomadBug("Function creation requires this compiler's context");
    }
    const auto& script = getScript(scriptId);
    const auto& source = script.source;
    const auto functionId = m_runtime->registerScriptFunction(
        functionName,
        source.sourceName,
        source.text,
        std::move(parameters)
    );
    if (functionId == CallableId{}) {
        context->addError("Could not register function '" + functionName + "'",
            source.sourceName, NOMAD_INVALID_INDEX, NOMAD_INVALID_INDEX);
        return CallableId::INVALID;
    }

    auto function = m_runtime->getScriptCallable(functionId);
    function->setHub(context->getHub());
    function->setDeclarationSource(
        source.sourceName,
        source.getIdentity(),
        m_runtime->getDeclarationName(functionName)
    );
    function->setSourceProvenance(script.owner, getRelativeSourcePath(script));

    m_functions.emplace_back(FunctionCompilation {
        scriptId,
        {},
        function,
        kind
    });

    return functionId;
}

NomadId Compiler::getScriptId(const CallableId functionId) const {
    for (const auto& function : m_functions) {
        if (function.function->getId() == functionId) {
            return function.scriptId;
        }
    }
    throw NomadBug("Function does not belong to a registered script: " + toString(functionId.id));
}

void Compiler::registerMemberCompilation(
    const CallableId memberId,
    const CallableId sourceFunctionId,
    const CompilationCallableTarget kind
) {
    auto* member = m_runtime->getScriptCallable(memberId);
    const auto* callable = m_runtime->getCallable(memberId);
    if (member == nullptr || (member->getClassType() == nullptr && callable->getDeclaringHub() == nullptr)) {
        reportInternalError("Invalid script member compilation");
    }
    const auto scriptId = getScriptId(sourceFunctionId);
    const auto& script = getScript(scriptId);
    const auto& source = script.source;
    member->setDeclarationSource(source.sourceName, source.getIdentity());
    member->setSourceProvenance(script.owner, getRelativeSourcePath(script));
    m_functions.push_back({scriptId, {}, member, kind});
}

const Type* Compiler::getReceiverType(const ScriptCallableBase* function) const {
    while (function != nullptr) {
        if (function->isCallbackSignaturePending()) return nullptr;
        if (function->getReceiverType() != nullptr) return function->getReceiverType();
        if (function->getCallbackReceiverType() != nullptr) return function->getCallbackReceiverType();
        const auto receiverCapture = function->getCaptureId("this");
        if (receiverCapture != NOMAD_INVALID_ID) {
            return function->getCaptureType(receiverCapture);
        }

        function = m_runtime->getScriptCallable(function->getParentId());
    }
    return nullptr;
}

const Type* Compiler::getDeclaringType(const ScriptCallableBase* function) const {
    while (function != nullptr) {
        if (function->getClassType() != nullptr) {
            return function->getClassType();
        }

        function = m_runtime->getScriptCallable(function->getParentId());
    }

    return nullptr;
}

const Type* Compiler::getTypeQualifier(const NomadString& name, const ScriptCallableBase* function) const {
    for (auto* scope = function; scope != nullptr; scope = m_runtime->getScriptCallable(scope->getParentId())) {
        if (getIdentifierType(name, scope) != IdentifierType::Unknown) {
            return nullptr;
        }
    }

    if (getIdentifierType(name, nullptr) != IdentifierType::Unknown) {
        return nullptr;
    }

    const auto* type = m_runtime->getTypeByName(resolveDeclarationName(name, function));

    return type != nullptr && !type->isInternal() && type->asCompositeType() != nullptr ? type : nullptr;
}

const ClassType* Compiler::getObjectScriptClass(const ScriptCallableBase* function) const {
    if (function == nullptr) {

        return nullptr;
    }

    const auto& script = getScript(getScriptId(function->getId()));
    const auto* type = m_runtime->getTypeByName(script.receiverTypeName);

    return type != nullptr ? type->asClassType() : nullptr;
}

bool Compiler::isObjectScriptInitializer(const ScriptCallableBase* function) const {
    if (function == nullptr) {

        return false;
    }

    return std::ranges::any_of(m_scripts, [function](const auto& script) {

        return script.functionId == function->getId() && !script.script.receiverTypeName.empty();
    });
}

bool Compiler::isFieldInitializer(const ScriptCallableBase* function) const {
    while (function != nullptr) {
        if (std::ranges::any_of(m_functions, [&](const auto& source) {
            return source.function == function && source.kind == CompilationCallableTarget::VariableInitializer;
        })) {
            return true;
        }
        function = m_runtime->getScriptCallable(function->getParentId());
    }
    return false;
}

bool Compiler::isPropertySetter(const ScriptCallableBase* function) const {
    return std::ranges::any_of(m_functions, [function](const auto& source) {

        return source.function == function && source.kind == CompilationCallableTarget::PropertySetter;
    });
}

const ScriptSource& Compiler::getScript(const NomadId scriptId) const {
    if (isIdOutOfRange(scriptId, m_scripts.size())) {
        throw NomadBug("Unknown script id");
    }
    return m_scripts[toNomadIndex(scriptId)].script;
}

void Compiler::setFunctionBody(
    CallableId functionId,
    std::unique_ptr<FunctionNode> ast
) {
    for (auto& source: m_functions) {
        if (source.function->getId() == functionId) {
            source.function->setSourceLineRange(
                ast ? ast->getLine() : NOMAD_INVALID_INDEX,
                ast ? ast->getEndLine() : NOMAD_INVALID_INDEX
            );
            source.ast = std::move(ast);

            return;
        }
    }

    reportInternalError("Unknown function id: " + toString(functionId.id));
}

void Compiler::registerSourceRoots(const std::span<const SourceRoot> roots) {
    if (m_sourceRootsLoaded) {
        throw NomadBug("Source roots must be configured before registering source snapshots");
    }
    m_sourceRoots.insert(m_sourceRoots.end(), roots.begin(), roots.end());
}

void Compiler::registerObjectScriptRoots(const std::span<const ObjectScriptRoot> roots) {
    if (m_sourceRootsLoaded) {
        throw NomadBug("Object script roots must be configured before registering source snapshots");
    }

    for (const auto& root : roots) {
        if (root.path.empty() || root.receiverTypeName.empty()) {
            throw NomadException("Object script roots require a path and receiver type name");
        }
    }

    m_objectScriptRoots.insert(m_objectScriptRoots.end(), roots.begin(), roots.end());
}

void Compiler::registerSources(CompilerContext* context, const SourceBatch& batch) {
    if (context == nullptr || context->getCompiler() != this) {
        throw NomadBug("Source registration requires this compiler's context");
    }

    if (!m_sourceRootsLoaded) {
        m_sourceRootsLoaded = true;
        if (!m_sourceRoots.empty()) {
            auto resolved = loadSourceRoots(m_sourceRoots, batch.sources);
            for (const auto& diagnostic : batch.diagnostics) {
                const auto duplicate = std::ranges::any_of(resolved.diagnostics, [&](const auto& existing) {
                    return existing.severity == diagnostic.severity && existing.message == diagnostic.message &&
                        existing.sourceName == diagnostic.sourceName && existing.line == diagnostic.line &&
                        existing.column == diagnostic.column;
                });
                if (!duplicate) {
                    resolved.diagnostics.push_back(diagnostic);
                }
            }
            registerSources(context, resolved);
            return;
        }
    }
    context->addDiagnostics(batch.diagnostics);
    for (const auto& script : batch.sources) {
        registerScript(context, script);
    }
}

void Compiler::deferFormatString(
    FormatStringLiteral* literal,
    const CallableId functionId,
    NomadString sourceContent,
    NomadString hub,
    const bool hubInitializer
) {
    m_pendingFormatStrings.push_back({
        literal, functionId, std::move(sourceContent), std::move(hub), hubInitializer
    });
}

void Compiler::registerPhaseHook(std::function<void(CompilerContext*, CompilationPhase)> hook) {
    if (hook) {
        m_phaseHooks.push_back(std::move(hook));
    }
}

CallableId Compiler::ensureScriptInitializer(CompilerContext* context, const NomadId scriptId) {
    if (m_scriptInitializerId.isInvalid()) {
        m_scriptInitializerId = createFunction(context, scriptId, "$init", CompilationCallableTarget::HubInitializer);
        if (m_scriptInitializerId.isInvalid()) {
            return CallableId::INVALID;
        }

        m_runtime->getScriptCallable(m_scriptInitializerId)->setHub({});
        setFunctionBody(m_scriptInitializerId, std::make_unique<FunctionNode>(0, 0));
    }

    return m_scriptInitializerId;
}

void Compiler::registerScriptInitializer(
    CompilerContext* context,
    const NomadId scriptId,
    std::unique_ptr<HubInitializerStatement> initializer
) {
    const auto initializerId = ensureScriptInitializer(context, scriptId);
    if (initializerId.isInvalid()) {
        return;
    }

    for (auto& source : m_functions) {
        if (source.function->getId() == initializerId) {
            m_scriptInitializers.push_back(initializer.get());
            source.ast->addStatement(std::move(initializer));
            return;
        }
    }
    throw NomadBug("Missing script initialization function");
}

const InterpreterValue* Compiler::getHubInitialValue(const NomadString& name) const {
    if (m_allowInitialValueLookup) {
        for (const auto* initializer : m_scriptInitializers) {
            if (initializer->getIdentifier() == name) {
                return initializer->getInitialValue();
            }
        }
    }
    return nullptr;
}

void Compiler::prepareScriptInitialization(CompilerContext* context) {
    for (auto* initializer : m_scriptInitializers) {
        if (initializer->getExpression()->isParsed()) {
            initializer->setInitialValue(initializer->getExpression()->getInitialValue(this));
        }
    }
    m_allowInitialValueLookup = true;
    for (auto* initializer : m_scriptInitializers) {
        try {
            if (initializer->getInitialValue() == nullptr) {
                initializer->setInitialValue(initializer->getExpression()->getInitialValue(this));
                if (initializer->getInitialValue() == nullptr) {
                    m_allowInitialValueLookup = false;
                }
            }
        } catch (const NomadBug&) {
            throw;
        } catch (const NomadException& exception) {
            context->addError(exception.what(), initializer->getSourceName(),
                initializer->getLine(), initializer->getColumn());
        }
    }
    m_allowInitialValueLookup = false;
}

void Compiler::installScriptInitialValues() {
    for (const auto* initializer : m_scriptInitializers) {
        const auto id = m_runtime->getContextVariableId(initializer->getIdentifier());
        const auto* type = m_runtime->getContextVariableType(id);
        if (const auto* initialValue = initializer->getInitialValue()) {
            m_runtime->setContextVariableValue(id, initialValue->getValue());
        } else {
            RuntimeValue value;
            type->initValue(&value);
            const RuntimeValueGuard guard(*type, &value);
            m_runtime->setContextVariableValue(id, value);
        }
    }
}

bool Compiler::compileFunctions(CompilerContext* context) {
    return compileScripts(context);
}

void Compiler::validateFunctionOverloads(CompilerContext* context) const {
    for (const auto& source : m_functions) {
        const auto* function = source.function;
        if (function->getClassType() != nullptr || function->isNested()) {
            continue;
        }

        const auto& name = m_runtime->getFunctionLookupKey(function->getId());
        if (m_runtime->getFunctionOverloadCount(name) < 2) {
            continue;
        }

        NomadString error;
        if (!validateFunctionOverload(*m_runtime, function->getId(), error)) {
            context->addError(
                "Cannot overload function '" + function->getQualifiedName() + "': " + error,
                function->getPath(),
                function->getSourceStartLine(),
                0
            );
        }
    }
}

bool Compiler::compileScripts(CompilerContext* context, const CompilationTarget target) {
    if (context == nullptr || context->getCompiler() != this) {
        throw NomadBug("Compilation requires this compiler's context");
    }

    context->setCompilationTarget(target);
    if (!m_sourceRootsLoaded) {
        registerSources(context, {});
    }
    if (context->hasError()) {
        return false;
    }

    const auto errorCount = context->getErrorCount();
    const auto hasNewErrors = [context, errorCount] {
        return context->getErrorCount() != errorCount;
    };

    // A few user errors are still thrown (e.g. function registration failures); report them as diagnostics. Internal bugs
    // keep propagating.
    const auto reportExceptions = [context](const NomadString& sourceName, const auto& action) {
        try {
            action();
        } catch (const NomadBug&) {
            throw;
        } catch (const AstException& exception) {
            context->addError(exception.what(), sourceName, exception.getLine(), exception.getColumn());
        } catch (const NomadException& exception) {
            context->addError(exception.what(), sourceName, NOMAD_INVALID_INDEX, NOMAD_INVALID_INDEX);
        }
    };

    const auto cleanup = [this](Compiler*) {
        // Tokenizers report to the caller's context, so they must not outlive this call.
        for (auto& scriptFile: m_scripts) {
            scriptFile.tokens.reset();
        }

        m_functionLinks.clear();
        m_functionCallDependencies.clear();
        m_returningFunctions.clear();
        m_localAccess.clear();
        m_pendingFormatStrings.clear();
    };
    const auto cleanupGuard = std::unique_ptr<Compiler, decltype(cleanup)>(this, cleanup);

    const auto beginPhase = [this, context, &reportExceptions, &hasNewErrors](const CompilationPhase phase) {
        if (hasNewErrors()) {
            return false;
        }
        const auto hookCount = m_phaseHooks.size();
        for (auto index = std::size_t{0}; index < hookCount; ++index) {
            reportExceptions({}, [&] {
                m_phaseHooks[index](context, phase);
            });
            if (hasNewErrors()) {
                return false;
            }
        }
        return true;
    };

    if (!beginPhase(CompilationPhase::Configure) || !beginPhase(CompilationPhase::PreParse)) {
        return false;
    }

    log::info("Pre-Parsing functions");

    std::vector<ScriptCompilation*> orderedScripts;
    for (auto& script : m_scripts) {
        orderedScripts.push_back(&script);
    }
    std::sort(orderedScripts.begin(), orderedScripts.end(), [](const auto* left, const auto* right) {
        return left->script.scriptName < right->script.scriptName;
    });

    for (auto* script : orderedScripts) {
        const auto& source = script->script.source;
        log::debug("Pre-Parsing '" + script->script.scriptName + "' (" + source.sourceName + ")");
        reportExceptions(source.sourceName, [&] {
            script->tokens = std::make_unique<Tokenizer>(context, source.sourceName, source.text);

            preParseFunction(context, *script, true);
        });
    }
    if (hasNewErrors()) {
        return false;
    }
    for (auto index = NomadIndex{0}; index < m_scripts.size(); ++index) {
        const auto& script = m_scripts[index].script;
        if (script.receiverTypeName.empty()) {
            continue;
        }

        reportExceptions(script.source.sourceName, [&] {
            registerObjectScript(context, toNomadId(index));
        });
    }

    if (hasNewErrors()) {

        return false;
    }

    for (auto* script : orderedScripts) {
        reportExceptions(script->script.source.sourceName, [&] {
            preParseFunction(context, *script);
        });
    }

    // Each pass depends on the declarations collected by the previous one. Stop after a pass that reported errors so
    // they do not cascade into unrelated errors (e.g. unknown `fun` names or `fun` bodies parsed as top-level code).
    if (hasNewErrors()) {
        return false;
    }

    if (!beginPhase(CompilationPhase::Parse)) {
        return false;
    }
    reportExceptions({}, [&] {
        resolveDeferredTypes();
        validateFunctionOverloads(context);
    });
    if (hasNewErrors()) {
        return false;
    }
    log::info("Parsing functions");

    for (auto* script : orderedScripts) {
        const auto& source = script->script.source;
        log::debug("Parsing '" + script->script.scriptName + "' (" + source.sourceName + ")");

        reportExceptions(source.sourceName, [&] {
            parseFunction(context, *script);
        });
    }

    if (hasNewErrors()) {
        return false;
    }

    if (!beginPhase(CompilationPhase::PrepareFormatStrings)) {
        return false;
    }
    log::info("Preparing format strings");

    // Parsing a placeholder can append nested format literals to the queue.
    for (auto index = NomadIndex{0}; index < m_pendingFormatStrings.size(); ++index) {
        const auto pending = std::move(m_pendingFormatStrings[index]);
        auto* function = m_runtime->getScriptCallable(pending.functionId);
        reportExceptions(function->getPath(), [&] {
            CompilerContext placeholderContext(
                this,
                context->getOptions(),
                context->getMode(),
                nullptr,
                pending.hubInitializer
            );
            placeholderContext.setHub(pending.hub);
            (void)pending.literal->parsePlaceholders(&placeholderContext, function, pending.sourceContent);
            context->addDiagnostics(placeholderContext.getDiagnostics());
        });
        if (hasNewErrors()) {
            return false;
        }
    }
    m_pendingFormatStrings.clear();

    reportExceptions({}, [&] {
        determineReceiverRequirements();
    });
    
    if (hasNewErrors()) {
        return false;
    }

    if (!beginPhase(CompilationPhase::Resolve)) {
        return false;
    }
    log::info("Syntax checking functions");

    reportExceptions({}, [&] {
        inferTypes(context);
        validateFunctionOverloads(context);
    });

    if (hasNewErrors()) {
        return false;
    }

    m_readFields.clear();
    for (const auto& source: m_functions) {
        log::debug("Syntax checking function '" + source.function->getQualifiedName() + "' (" + source.function->getPath() + ")");

        reportExceptions(source.function->getPath(), [&] {
            (void)resolveFunction(context, source);
            checkReturnPaths(context, source);
            source.ast->checkReachability(context, source.function);
        });
    }

    reportFieldDiagnostics(context);
    checkPublicTypeExposure(context);
    if (hasNewErrors()) {
        return false;
    }

    for (const auto& source : m_functions) {
        const auto* owner = source.function->getClassType();
        if (source.kind != CompilationCallableTarget::VariableInitializer ||
            owner == nullptr || !owner->isStruct()) {
            continue;
        }
        try {
            m_runtime->getTypeManager().finalizeCompositeFieldLayout(owner->getId());
        } catch (const NomadBug&) {
            throw;
        } catch (const NomadException& exception) {
            context->addError(exception.what(), source.function->getPath(),
                source.ast->getLine(), source.ast->getColumn());
        }
    }
    if (hasNewErrors()) {
        return false;
    }

    reportExceptions({}, [&] {
        if (target == CompilationTarget::Executable) {
            m_runtime->getTypeManager().validateNativeClassFactories();
        }

        prepareScriptInitialization(context);
    });
    if (hasNewErrors()) {
        return false;
    }

    if (target == CompilationTarget::Analysis) {
        return beginPhase(CompilationPhase::Completed);
    }

    if (!beginPhase(CompilationPhase::Emit)) {
        return false;
    }
    log::info("Compiling functions");

    for (auto& source: m_functions) {
        log::debug("Compiling function '" + source.function->getQualifiedName() + "' (" + source.function->getPath() + ")");

        reportExceptions(source.function->getPath(), [&] {
            switch (source.kind) {
                case CompilationCallableTarget::VariableInitializer:
                    compileVariableInitializer(source);
                    break;
                case CompilationCallableTarget::Constructor:
                    compileConstructor(source);
                    break;
                case CompilationCallableTarget::Function:
                case CompilationCallableTarget::PropertyGetter:
                case CompilationCallableTarget::PropertySetter:
                case CompilationCallableTarget::HubInitializer:
                    compileFunction(source);
                    break;
            }
        });
    }

    if (hasNewErrors()) {
        return false;
    }

    if (!beginPhase(CompilationPhase::Verify)) {
        return false;
    }
    log::info("Verification");

    reportExceptions({}, [&] {
        postCompile(context);
    });

    reportExceptions({}, [&] {
        verifyReservedStackSlots();
    });

    if (!beginPhase(CompilationPhase::Link)) {
        return false;
    }
    log::info("Linking functions");

    reportExceptions({}, [&] {
        linkFunctions();
    });

    if (m_scriptInitializerId.isValid()) {
        reportExceptions({}, [&] {
            installScriptInitialValues();
            m_runtime->setScriptInitializer(m_scriptInitializerId);
        });
        if (hasNewErrors()) {
            return false;
        }
    }
    if (!beginPhase(CompilationPhase::Completed)) {
        return false;
    }
    log::info("Functions compiled");

    return true;
}
void Compiler::addScriptCallTarget(const CallableId functionId) {
    const auto callIndex = static_cast<NomadIndex>(m_instructions.size());

    m_functionLinks.emplace_back(FunctionLink{functionId, callIndex});
    addId(0);
    addIndex(0);
}

void Compiler::addFunctionCallDependency(const CallableId callerFunctionId, const CallableId calleeFunctionId) {
    m_functionCallDependencies[callerFunctionId].insert(calleeFunctionId);
}

bool Compiler::isRecursiveFunctionCall(const CallableId callerFunctionId, const CallableId calleeFunctionId) const {
    std::unordered_set<CallableId, IdHash> visited;
    std::vector<CallableId> pending = { calleeFunctionId };

    while (!pending.empty()) {
        const auto functionId = pending.back();
        pending.pop_back();

        const auto dependencies = m_functionCallDependencies.find(functionId);

        if (dependencies == m_functionCallDependencies.end()) {
            continue;
        }

        for (const auto dependencyId: dependencies->second) {
            if (dependencyId == callerFunctionId || dependencyId == calleeFunctionId) {
                return true;
            }

            if (visited.insert(dependencyId).second) {
                pending.push_back(dependencyId);
            }
        }
    }

    return callerFunctionId == calleeFunctionId;
}

void Compiler::addReturningFunction(const CallableId functionId) {
    m_returningFunctions.insert(functionId);
}

void Compiler::linkFunctions() {
    for (auto& link: m_functionLinks) {
        auto function = m_runtime->getScriptCallable(link.functionId);

        if (function == nullptr) {
            reportInternalError("Failed to link function '" + toString(link.functionId.id) + "'");
        }
        if (function->getFunctionStart() == NOMAD_INVALID_INDEX) {
            reportInternalError("Function '" + function->getQualifiedName() + "' has not been compiled");
        }

        setId(link.callIndex, function->getId().id);
        setIndex(link.callIndex + 1, function->getReservedStackSlots());
    }
}

namespace {

using StackDepth = NomadInteger;

// Mirrors VirtualMachine::initializeStructStorage, which holds the destination address while a non-empty struct's
// initializer runs.
StackDepth getStructInitializerTransient(const Runtime& runtime, const CallableId constructorId) {
    const auto* structType = runtime.getConstructor(constructorId)->getConstructedType()->asStructType();

    if (structType == nullptr) {
        throw NomadBug("Struct creation requires a struct constructor");
    }

    return structType->getSize() != 0 && structType->getInitializer() != nullptr ? 1 : 0;
}

bool isReturn(const InstructionFn fn) {
    return fn == op_return || fn == op_return_1 || fn == op_return_2 || fn == op_return_3 || fn == op_return_n;
}

StackDepth getReturnedSlotCount(const InstructionFn fn, const NomadIndex countOperand) {
    if (fn == op_return_n) {
        return countOperand;
    }
    if (fn == op_return_3) {
        return 3;
    }
    if (fn == op_return_2) {
        return 2;
    }
    if (fn == op_return_1) {
        return 1;
    }

    return 0;
}

} // namespace

NomadIndex Compiler::computeReservedStackSlots(const Runtime& runtime, const ScriptCallableBase& callable) {
    const auto& instructions = runtime.getInstructions();
    const auto start = callable.getFunctionStart();
    const auto end = callable.getFunctionEnd();
    std::vector<StackDepth> depths(end - start, -1);
    std::vector<NomadIndex> pending;
    auto maximumDepth = StackDepth{0};

    const auto reach = [&](const NomadIndex index, const StackDepth depth) {
        if (index < start || index >= end) {
            throw NomadBug("Stack verification found a branch outside the function");
        }

        auto& recordedDepth = depths[index - start];
        if (recordedDepth < 0) {
            recordedDepth = depth;
            pending.push_back(index);
        } else if (recordedDepth != depth) {
            throw NomadBug("Stack depth differs where control flow joins");
        }
    };

    reach(start, 0);

    while (!pending.empty()) {
        const auto index = pending.back();
        pending.pop_back();
        const auto depth = depths[index - start];
        const auto fn = instructions[index].fn;
        const auto id = runtime.getInstructionId(fn);

        if (id.isInvalid()) {
            throw NomadBug("Stack verification found an unknown instruction");
        }

        const auto operandCount = static_cast<NomadIndex>(runtime.getInstructionOperands(id).size());
        const auto next = index + 1 + operandCount;
        const auto& effect = runtime.getInstructionStackEffect(id);

        auto delta = StackDepth{effect.delta};
        auto transient = StackDepth{effect.transient};
        if (effect.kind == StackEffectKind::OperandCount) {
            delta *= static_cast<StackDepth>(instructions[index + 1].value.getIndexValue());
        } else if (effect.kind == StackEffectKind::IndexerArity) {
            const auto* indexer = runtime.getNativeIndexerInfo(IndexerId{instructions[index + 1].value.getIdValue()});
            if (indexer == nullptr) {
                throw NomadBug("Stack verification found an unknown native indexer");
            }
            delta -= static_cast<StackDepth>(indexer->indexTypes.size());
        } else if (effect.kind == StackEffectKind::StructInitializer) {
            delta = 0;
            transient = getStructInitializerTransient(runtime, CallableId{instructions[index + 1].value.getIdValue()});
        }

        const auto after = depth + delta;
        if (after < 0) {
            throw NomadBug("Operand stack underflows");
        }
        maximumDepth = std::max({maximumDepth, depth + transient, after});

        if (fn == op_stop) {
            continue;
        }

        if (isReturn(fn)) {
            const auto countOperand = fn == op_return_n ? instructions[index + 1].value.getIndexValue() : NomadIndex{0};
            if (depth != getReturnedSlotCount(fn, countOperand)) {
                throw NomadBug("Return leaves operand values on the stack");
            }
            continue;
        }

        if (fn == op_jump) {
            reach(instructions[index + 1].value.getIndexValue(), after);
            continue;
        }

        if (fn == op_jump_if || fn == op_jump_if_false) {
            reach(instructions[index + 1].value.getIndexValue(), after);
        }

        reach(next, after);
    }

    return static_cast<NomadIndex>(maximumDepth);
}

void Compiler::verifyReservedStackSlots() {
    for (const auto& source: m_functions) {
        source.function->setReservedStackSlots(computeReservedStackSlots(*m_runtime, *source.function));
    }
}

void Compiler::postCompile(CompilerContext* compilerContext) {
    // verify that all variables have been initialized and are used
    auto contextId = m_runtime->getFirstVariableContextId();

    while (contextId.isValid()) {
        const auto context = m_runtime->getVariableContext(contextId);

        auto variableId = context->getFirstVariableId();

        while (variableId.isValid()) {
            const auto variableName = context->getVariableName(variableId);

            if (!context->isWritten(variableId)) {
                compilerContext->addError("Variable '" + variableName + "' has not been initialized");
            }

            if (!context->isRead(variableId)) {
                log::debug("Variable '" + variableName + "' has been declared but not used");
            }

            variableId = context->getNextVariableId(variableId);
        }

        contextId = m_runtime->getNextVariableContextId(contextId);
    }
}

NomadString Compiler::generateFunctionName(const NomadString& generatedName, const NomadString& hostFunctionName, NomadIndex line) {
    NomadString generatedFunctionName;
    auto index = NomadIndex{0};

    do {
        generatedFunctionName = FUNCTION_INTERNAL_NAME_PREFIX + generatedName + "_" + hostFunctionName + "_" + std::to_string(line) + "_" + std::to_string(index);
        ++index;
    } while (m_runtime->getScriptFunctionId(generatedFunctionName).isValid());

    return generatedFunctionName;
}

NomadString Compiler::generateFunctionName(const NomadString& name, const ScriptCallableBase* function, NomadIndex line) {
    return generateFunctionName(name, function->getQualifiedName(), line);
}

} // nomad
