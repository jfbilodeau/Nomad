delegate ClosureMetadataQuery value:int return int

private fun describeCapturedClosure callback:ClosureMetadataQuery
    expect callback.module == ""
    expect callback.fileName == "main.nomad"
    expect callback.sourcePath == "closureMetadata/main.nomad"
    expect callback.isScriptEntry == false
    expect callback.name != ""
    expect callback.qualifiedName != ""
    return callback.sourcePath
end

global.closureMetadataCalls = 0
offset = 42
return describeCapturedClosure fun value
    global.closureMetadataCalls = global.closureMetadataCalls + 1
    assert false
    return value + offset
end
