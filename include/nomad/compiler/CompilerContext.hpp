// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Nomad.hpp>

#include <nomad/compiler/Compilation.hpp>
#include <nomad/compiler/CompilerDiagnostic.hpp>
#include <nomad/compiler/CompilerOptions.hpp>

#include <optional>
#include <span>
#include <utility>
#include <vector>

namespace nomad {

class Compiler;
class InterpreterContext;
class LoopStatement;
class Runtime;
class ScriptCallableBase;
class Tokenizer;
class Type;
struct SourceText;

// Script: compiled source. Interpreter: AST evaluation without changing compiled function definitions.
enum class CompilerMode {
    Script = 1,
    Interpreter,
};

// Collects loading, registration, parsing and resolution diagnostics. A single context can span many scripts:
// each diagnostic records the source name it was reported against.
class CompilerContext {
public:
    explicit CompilerContext(
        Compiler* compiler,
        const CompilerOptions& options = {},
        CompilerMode mode = CompilerMode::Script,
        const InterpreterContext* interpreterContext = nullptr,
        bool hubInitializer = false
    );
    CompilerContext(const CompilerContext&) = delete;
    CompilerContext& operator=(const CompilerContext&) = delete;
    ~CompilerContext();

    [[nodiscard]] Compiler* getCompiler() const;
    [[nodiscard]] const CompilerOptions& getOptions() const;
    [[nodiscard]] Runtime* getRuntime() const;
    [[nodiscard]] CompilerMode getMode() const;
    [[nodiscard]] CompilationTarget getCompilationTarget() const;
    void setCompilationTarget(CompilationTarget target);
    [[nodiscard]] const InterpreterContext* getInterpreterContext() const;
    [[nodiscard]] bool isHubInitializer() const;
    void setHubInitializer(bool hubInitializer);
    [[nodiscard]] const NomadString& getHub() const;
    void setHub(NomadString hub);
    [[nodiscard]] NomadString qualifyDeclaration(const NomadString& name) const;
    [[nodiscard]] const NomadString& getSourceName() const;
    [[nodiscard]] const NomadString& getSourceIdentity() const;
    void setSource(NomadString sourceName, NomadString sourceIdentity);
    [[nodiscard]] bool isPrivateDeclaration() const;
    void setPrivateDeclaration(bool privateDeclaration);
    [[nodiscard]] bool consumePrivateDeclaration();
    [[nodiscard]] const Type* getTypeScope() const { return m_typeScope; }
    void setTypeScope(const Type* type) { m_typeScope = type; }

    void addDiagnostic(const CompilerDiagnostic& diagnostic);
    void addDiagnostics(std::span<const CompilerDiagnostic> diagnostics);

    void addError(NomadStringView message);
    void addError(NomadStringView message, NomadStringView sourceName, NomadIndex line, NomadIndex column);
    // Reports at the tokenizer's source, line and column.
    void addError(NomadStringView message, const Tokenizer* tokens);
    void addWarning(NomadStringView message);
    void addWarning(NomadStringView message, NomadStringView sourceName, NomadIndex line, NomadIndex column);
    void addWarning(NomadStringView message, const Tokenizer* tokens);

    [[nodiscard]] NomadBoolean hasError() const;
    [[nodiscard]] NomadBoolean hasWarning() const;
    [[nodiscard]] NomadIndex getErrorCount() const;
    [[nodiscard]] NomadIndex getWarningCount() const;
    [[nodiscard]] std::span<const CompilerDiagnostic> getDiagnostics() const;
    // Returns an owned snapshot of the first error, or std::nullopt.
    [[nodiscard]] std::optional<CompilerDiagnostic> getFirstError() const;
    void clearDiagnostics();

    struct Block {
        const ScriptCallableBase* function;
        LoopStatement* loop;
        bool functionRoot;
        bool endsAtEnd;
        bool endsAtSet;
    };
    void enterBlock(
        const ScriptCallableBase* function,
        LoopStatement* loop = nullptr,
        bool functionRoot = false,
        bool endsAtEnd = false,
        bool endsAtSet = false
    );
    void leaveBlock();
    [[nodiscard]] bool isFunctionRoot(const ScriptCallableBase* function) const;
    [[nodiscard]] LoopStatement* getEnclosingLoop(const ScriptCallableBase* function) const;
    [[nodiscard]] bool currentBodyEndsAtEnd() const;
    [[nodiscard]] bool currentBodyEndsAtSet() const;

private:
    void report(
        CompilerDiagnosticSeverity severity,
        NomadStringView message,
        NomadStringView sourceName,
        NomadIndex line,
        NomadIndex column
    );

    Compiler* m_compiler;
    CompilerOptions m_options;
    CompilerMode m_mode;
    CompilationTarget m_compilationTarget = CompilationTarget::Executable;
    const InterpreterContext* m_interpreterContext;
    bool m_hubInitializer;
    std::vector<CompilerDiagnostic> m_diagnostics;
    NomadIndex m_errorCount = 0;
    NomadIndex m_warningCount = 0;
    std::vector<Block> m_blocks;
    NomadString m_hub;
    NomadString m_sourceName;
    NomadString m_sourceIdentity;
    bool m_privateDeclaration = false;
    const Type* m_typeScope = nullptr;
};

class ParserBlockScope {
public:
    ParserBlockScope(
        CompilerContext& context,
        const ScriptCallableBase* function,
        LoopStatement* loop = nullptr,
        bool functionRoot = false,
        bool endsAtEnd = false,
        bool endsAtSet = false
    );
    ParserBlockScope(const ParserBlockScope&) = delete;
    ParserBlockScope& operator=(const ParserBlockScope&) = delete;
    ~ParserBlockScope();

private:
    CompilerContext& m_context;
    bool m_previousHubInitializer;
};

class CompilerTypeScope {
public:
    CompilerTypeScope(CompilerContext& context, const Type* type):
        m_context(context),
        m_previous(context.getTypeScope())
    {
        m_context.setTypeScope(type);
    }
    CompilerTypeScope(const CompilerTypeScope&) = delete;
    CompilerTypeScope& operator=(const CompilerTypeScope&) = delete;
    ~CompilerTypeScope() { m_context.setTypeScope(m_previous); }

private:
    CompilerContext& m_context;
    const Type* m_previous;
};

class CompilerHubScope {
public:
    CompilerHubScope(CompilerContext& context, NomadString hub):
        m_context(context),
        m_previous(context.getHub())
    {
        m_context.setHub(std::move(hub));
    }
    CompilerHubScope(const CompilerHubScope&) = delete;
    CompilerHubScope& operator=(const CompilerHubScope&) = delete;
    ~CompilerHubScope() { m_context.setHub(std::move(m_previous)); }

private:
    CompilerContext& m_context;
    NomadString m_previous;
};

class CompilerHubInitializerScope {
public:
    CompilerHubInitializerScope(CompilerContext& context, NomadString hub):
        m_context(context),
        m_previous(context.isHubInitializer()),
        m_hubScope(context, std::move(hub))
    {
        m_context.setHubInitializer(true);
    }
    CompilerHubInitializerScope(const CompilerHubInitializerScope&) = delete;
    CompilerHubInitializerScope& operator=(const CompilerHubInitializerScope&) = delete;
    ~CompilerHubInitializerScope() { m_context.setHubInitializer(m_previous); }

private:
    CompilerContext& m_context;
    bool m_previous;
    CompilerHubScope m_hubScope;
};

class CompilerSourceScope {
public:
    CompilerSourceScope(CompilerContext& context, const SourceText& source);
    CompilerSourceScope(const CompilerSourceScope&) = delete;
    CompilerSourceScope& operator=(const CompilerSourceScope&) = delete;
    ~CompilerSourceScope();

private:
    CompilerContext& m_context;
    NomadString m_previousName;
    NomadString m_previousIdentity;
};

class CompilerDeclarationScope {
public:
    CompilerDeclarationScope(CompilerContext& context, const bool privateDeclaration):
        m_context(context),
        m_previous(context.isPrivateDeclaration())
    {
        m_context.setPrivateDeclaration(privateDeclaration);
    }
    CompilerDeclarationScope(const CompilerDeclarationScope&) = delete;
    CompilerDeclarationScope& operator=(const CompilerDeclarationScope&) = delete;
    ~CompilerDeclarationScope() { m_context.setPrivateDeclaration(m_previous); }

private:
    CompilerContext& m_context;
    bool m_previous;
};

} // namespace nomad
