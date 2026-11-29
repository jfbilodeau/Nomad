// Copyright (c) 2026 Jean-Francois Bilodeau (@jfbilodeau).

#include <nomad/compiler/HubPropertyAssignmentStatement.hpp>

#include <nomad/compiler/Argument.hpp>
#include <nomad/compiler/Compiler.hpp>

#include <utility>

namespace nomad {

HubPropertyAssignmentStatement::HubPropertyAssignmentStatement(
    const NomadIndex line,
    const NomadIndex column,
    const Property& property,
    const Runtime& runtime,
    std::unique_ptr<Expression> value
):
    Statement(line, column),
    m_propertyId(property.getId()),
    m_call(line, column, runtime.getFunction(property.getSetterCallableId())->getName())
{
    m_call.addArgument(createExpressionArgument(line, column, property.getValueType(), std::move(value)));
}

bool HubPropertyAssignmentStatement::usesReceiver() const {
    return m_call.usesReceiver();
}

void HubPropertyAssignmentStatement::onResolve(CompilerContext* context, ScriptCallableBase* function) {
    const auto* property = context->getRuntime()->getProperty(m_propertyId);
    if (!context->getRuntime()->canAccessHubProperty(
        m_propertyId, function != nullptr ? function->getPath() : context->getSourceName(), true
    )) {
        reportError(context, function, "Cannot access private setter of hub property '" + property->getName() + "'");

        return;
    }

    if (property->getValueType() == nullptr) {
        reportError(context, function, "Cannot determine type of hub property '" + property->getName() + "'");

        return;
    }

    m_call.getArguments()->getArguments().front()->setType(property->getValueType());
    (void)m_call.resolve(context, function);
}

void HubPropertyAssignmentStatement::onCompile(Compiler* compiler, ScriptCallableBase* function) {
    m_call.compile(compiler, function);
}

InterpreterValue HubPropertyAssignmentStatement::onEvaluate(InterpreterContext& context) const {
    return m_call.evaluate(context);
}

} // namespace nomad
