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
