it "executes a conditional body only when its condition is true" fun
    fun conditionalBodyResult value:int
        result = 0
        if value > 10
            result = 1
        end

        return result
    end

    expect (conditionalBodyResult 11) == 1
    expect (conditionalBodyResult 10) == 0
end

it "selects between a condition and its alternative" fun
    fun conditionalLabel value:int
        if value == 0
            result = "zero"
        else
            result = "other"
        end

        return result
    end

    expect (conditionalLabel 0) == "zero"
    expect (conditionalLabel 5) == "other"
end

it "selects the first matching branch in a chain" fun
    fun conditionalChainResult value:int
        if value < 0
            result = 1
        else if value == 0
            result = 2
        else if value < 10
            result = 3
        else if value < 100
            result = 4
        else
            result = 5
        end

        return result
    end

    expect (conditionalChainResult (-5)) == 1
    expect (conditionalChainResult 0) == 2
    expect (conditionalChainResult 5) == 3
    expect (conditionalChainResult 9) == 3
    expect (conditionalChainResult 50) == 4
    expect (conditionalChainResult 100) == 5
end

it "preserves the original value when no optional branch matches" fun
    fun optionalConditionalResult value:int
        result = 0
        if value == 1
            result = 10
        else if value == 2
            result = 20
        end

        return result
    end

    expect (optionalConditionalResult 1) == 10
    expect (optionalConditionalResult 2) == 20
    expect (optionalConditionalResult 3) == 0
end

it "selects nested branches independently" fun
    fun nestedConditionalResult value:int
        result = 0
        if value > 0
            if value > 10
                result = 2
            else
                result = 1
            end
        else
            if value < -10
                result = -2
            end
        end

        return result
    end

    expect (nestedConditionalResult 20) == 2
    expect (nestedConditionalResult 5) == 1
    expect (nestedConditionalResult (-5)) == 0
    expect (nestedConditionalResult (-20)) == -2
end

it "allows empty conditional branches" fun
    fun emptyConditionalResult value:int
        if value > 0
        else
        end

        return value
    end

    expect (emptyConditionalResult 3) == 3
end

it "returns before reaching the remaining function body" fun
    fun conditionalEarlyReturn value:int
        if value > 0
            return 1
        end

        return 0
    end

    expect (conditionalEarlyReturn 5) == 1
    expect (conditionalEarlyReturn (-5)) == 0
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

it "traverses ranges with an exclusive stop and the requested direction" fun
    total = 0
    for value in range 1 6 2
        if value == 3 continue
        total = total + value
    end

    for value in range 3 0 (-1)
        total = total + value
    end

    for value in range 5 1
        total = 1000
    end

    expect total == 12
end

it "stops range traversal before integer arithmetic overflows" fun
    count = 0
    for value in range 9223372036854775806 9223372036854775807 2
        count = count + 1
    end

    expect count == 1

    count = 0
    for value in range (-9223372036854775807) (-9223372036854775808) (-2)
        count = count + 1
    end

    expect count == 1

    count = 0
    for value in range 0 (-9223372036854775808) (-9223372036854775808)
        count = count + 1
    end

    expect count == 1
end

it "keeps loop bindings mutable without moving the iterator" fun
    value = 20
    for value in range 0
    end

    total = value
    for value in range 3
        total = total + value
        value = 100
    end

    total = total + value
    for value in range 5
        value = 7
        break
    end

    for unused in range 0
    end

    expect total + value + unused == 130
end

it "uses independent iterators when nested loops reuse a binding" fun
    total = 0
    for value in range 2
        total = total + value
        for value in range 3
            total = total + value
        end
    end

    expect total * 10 + value == 72
end

it "keeps the caller unchanged when a parameter becomes a loop binding" fun
    fun iterate value:int
        for value in range 3
            value = value + 10
        end

        return value
    end

    value = 20
    result = iterate value
    expect result * 100 + value == 1220
end

it "keeps ranges and active iterators independent of reassignment" fun
    start = 1
    stop = 4
    increment = 1
    sequence = range start stop increment
    start = 100
    stop = 100
    increment = 0
    total = 0
    for value in sequence
        sequence = range 0
        total = total + value
    end

    for value in sequence
        total = 1000
    end

    expect total * 10 + value == 63
end

it "leaves equal-bounded ranges empty in both directions" fun
    value = 42
    for value in range 3 3
        value = 1000
    end

    for value in range 3 3 (-1)
        value = 2000
    end

    expect value == 42
end

it "honors conditions and inline control in each loop form" fun
    value = 0
    total = 0
    while value < 10
        value = value + 1
        if value == 3 continue
        if value == 6 break
        total = total + value
    end

    until value == 8
        value = value + 1
    end

    do
        value = value + 1
    end while false

    do
        value = value + 1
        continue
    end until value == 10

    expect total * 100 + value == 1210
end

it "exits only the nearest enclosing loop" fun
    outer = 0
    total = 0
    while outer < 3
        outer = outer + 1
        inner = 0
        do
            inner = inner + 1
            if inner == 2 break
            total = total + 1
        end until false
    end

    expect total == 3
end
