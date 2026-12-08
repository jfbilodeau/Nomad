hub arrayDimensionProbe
    order = 0
end

private fun recordArrayDimension value:int
    arrayDimensionProbe.order = arrayDimensionProbe.order * 10 + value
    return value
end

it "evaluates array dimensions once in the existing argument order" fun
    arrayDimensionProbe.order = 0
    grid = new int[recordArrayDimension 2 recordArrayDimension 3]
    expect arrayDimensionProbe.order == 32
    expect grid.count == 6
    grid[1 2] = 42
    expect grid[1 2] == 42
end

private fun inspectReadOnlyShape values:ReadOnlyArray1<int>
    return values.count + values.shape[0]
end

it "returns detached shape arrays while keeping counts and read-only snapshots consistent" fun
    line = new int[3]
    grid = new string[2 4]
    volume = new float[1 2 3]
    expect line.count == 3
    expect grid.count == 8
    expect volume.count == 6
    expect (inspectReadOnlyShape line.toReadOnly) == 6
    first = volume.shape
    second = volume.shape
    expect first.count == 3
    expect first[0] == 1
    expect first[1] == 2
    expect first[2] == 3
    first[0] = 99
    expect second[0] == 1
    expect volume.shape[0] == 1
    snapshot = grid.toReadOnly
    snapshotShape = snapshot.shape
    snapshotShape[1] = 99
    expect snapshot.count == 8
    expect snapshot.shape[1] == 4
    expect grid.shape[1] == 4
    inlineShape = new int[1 2 3].shape
    expect inlineShape[1] == 2
    expect volume.count == 6
end
