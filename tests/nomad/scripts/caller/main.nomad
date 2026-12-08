delegate CallerPrimitiveQuery return int

fun keepCallerPrimitive callback:CallerPrimitiveQuery
    return callback
end

fun captureCallerPrimitive file:filename line:linenumber
    file = file.toUpper
    line = line + 1

    return keepCallerPrimitive fun
        return file.length + line
    end
end

callback = captureCallerPrimitive # Its source line contributes to the expected result.

return CallerPrimitiveQuery.invoke callback
