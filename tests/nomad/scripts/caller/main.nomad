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
callback = captureCallerPrimitive
return CallerPrimitiveQuery.invoke callback
# The capture call stays on line 12 to preserve its caller-information input.
