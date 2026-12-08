it "executes only the matching branch" fun
    value = 2
    result = ""
    if value == 1
        result = "one"
    else if value == 2
        result = "two"
    else
        result = "other"
    end

    expect result == "two"
end

it "skips iterations and stops when requested" fun
    total = 0
    for value in range 1 8
        if value == 2
            continue
        end

        if value == 5
            break
        end

        total = total + value
    end

    expect total == 8
end

it "reevaluates the condition before each iteration" fun
    count = 0
    while count < 4
        count = count + 1
    end

    expect count == 4
end
