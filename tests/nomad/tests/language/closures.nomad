it "reads captured closure metadata without invoking the captured target" fun
    expect closureMetadata.main == "closureMetadata/main.nomad"
    expect global.closureMetadataCalls == 0
end

delegate simpleEvent
delegate Measure value:int return float
delegate Equivalent renamed:int return float

private fun eraseSignature signature:delegate
    return signature
end

private fun selectSignature signature:delegate<Measure>
    return signature
end

class SignatureHolder
    signature = Measure
end

it "declares delegates without parameters" fun
    expect simpleEvent.parameterCount == 0
end

it "treats signature selectors as metadata values distinct from executable closures" fun
    expect Measure.name == "Measure"
    holder = new SignatureHolder
    expect holder.signature.name == "Measure"
    expect holder.signature.parameterCount == 1
    expect holder.signature.returnTypeName == "float"
    previousResult = 42
    signature = eraseSignature (selectSignature Equivalent)
    expect previousResult == 42
    expect holder.signature.name == "Measure"
    expect signature.name == "Equivalent"
    expect signature.parameterCount == 1
    expect signature.returnTypeName == "float"
    expect $"{signature.name}:{signature.parameterCount}:{signature.returnTypeName}" == "Equivalent:1:float"
end

delegate IterationQuery return int
delegate OffsetQuery offset:int return int

private fun retainIterationQuery callback:IterationQuery
    return callback
end

private fun retainOffsetQuery callback:OffsetQuery
    return callback
end

private fun createIterationCallbacks
    callbacks = new IterationQuery[3]
    for value in range 1 4
        callback = retainIterationQuery fun
            return value
        end

        callbacks[value - 1] = callback
    end

    return callbacks
end

it "retains each iteration value after the creating function returns" fun
    callbacks = createIterationCallbacks
    expect callbacks.count == 3
    for index in range callbacks.count
        expect (IterationQuery.invoke callbacks[index]) == index + 1
    end
end

private fun createParameterCallbacks value:int
    callbacks = new OffsetQuery[3]
    for value in range 1 4
        value = value + 10
        callback = retainOffsetQuery fun offset
            offset = offset + 100
            return value + offset
        end

        callbacks[value - 11] = callback
        value = 99
    end

    expect value == 99
    return callbacks
end

it "captures mutated parameters and repeats calls with independent argument locals" fun
    callbacks = createParameterCallbacks 0
    expect callbacks.count == 3
    for index in range callbacks.count
        for invocation in range 2
            expect (OffsetQuery.invoke 0 callbacks[index]) == index + 111
        end
    end
end
