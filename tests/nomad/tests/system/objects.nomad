class ObjectCountValue
    value = 0
end

delegate ObjectCountQuery return int

private fun retainObjectCountQuery callback:ObjectCountQuery
    return callback
end

it "counts live objects rather than aliases and releases replaced instances" fun
    before = system.objectCount
    value = new ObjectCountValue
    expect system.objectCount == before + 1
    alias = value
    expect system.objectCount == before + 1
    value = new ObjectCountValue
    expect system.objectCount == before + 2
    alias = value
    expect system.objectCount == before + 1
end

private fun allocateCountedObjects value:int
    instance = new ObjectCountValue
    values = new int[2]
    text = $"value {value}"
    callback = retainObjectCountQuery fun
        return value
    end

    expect instance.value == 0
    expect values.count == 2
    expect (text.startsWith "value ")
    expect (ObjectCountQuery.invoke callback) == value
    return system.objectCount
end

it "counts objects arrays strings and closures until their function returns" fun
    before = system.objectCount
    peak = allocateCountedObjects 42
    expect peak == before + 4
    expect system.objectCount == before
end

it "formats live object counts through compiled and dynamic property reads" fun
    before = system.objectCount
    text = $"{system.objectCount}"
    expect text == $"{before}"
    expect system.objectCount == before + 1
    dynamic = $("{system.objectCount}")
    expect dynamic == $"{before + 1}"
    expect system.objectCount == before + 2
end
