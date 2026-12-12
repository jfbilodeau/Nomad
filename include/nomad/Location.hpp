// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/Nomad.hpp>

#include <source_location>

namespace nomad {

struct Location {
    explicit Location(const std::source_location& location = std::source_location::current()) {
        function = location.function_name();
        file = location.file_name();
        line = location.line();
        column = location.column();
    }

    Location(const NomadChar* function, const NomadChar* file, NomadInteger line, NomadInteger column):
        function(function),
        file(file),
        line(line),
        column(column)
    {}

    [[nodiscard]] NomadString getFunctionName() const;

    const NomadChar* function = "";
    const NomadChar* file = "";
    NomadInteger line = 0;
    NomadInteger column = 0;
};

} // namespace nomad
