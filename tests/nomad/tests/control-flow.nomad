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
