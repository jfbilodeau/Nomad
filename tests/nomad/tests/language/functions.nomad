private fun functionValueAdd first:int second:int
    return first + second
end

it "returns values from functions with typed parameters" fun
    expect (functionValueAdd 10 20) == 30
end

private fun callBeforeDeclaration
    total = forwardTwice 21
    return total

    fun forwardTwice value:int
        return value * 2
    end
end

it "calls functions before their declarations" fun
    expect (callBeforeDeclaration) == 42
end

private fun describeFunctionParameters count:int ratio:float flag:bool name:string
    if flag
        return $"{name}:{count}"
    end

    return name
end

it "accepts integer float boolean and string parameters together" fun
    expect (describeFunctionParameters 3 0.5 true "item") == "item:3"
end

const FUNCTION_SHADOW_DEFAULT = 99

fun functionShadowFirst
    return 100
end

hub functionShadowSecond
    const OFFSET = 10
end

private fun functionShadowTotal functionShadowFirst:int functionShadowSecond:int FUNCTION_SHADOW_DEFAULT:int
    return functionShadowFirst + functionShadowSecond + FUNCTION_SHADOW_DEFAULT + functionShadowSecond.OFFSET
end

it "lets parameters shadow globals without changing qualified hub lookup" fun
    expect (functionShadowTotal 3 4 5) == 22
end

private fun expressionArgumentAdd first:int second:int
    return first + second
end

it "evaluates expressions supplied as function arguments" fun
    value = 4
    expect (expressionArgumentAdd (value * 2) (value - 1)) == 11
end

private fun expressionFunctionThree
    return 3
end

it "uses parameterless function results inside expressions" fun
    expect expressionFunctionThree * 2 + expressionFunctionThree == 9
end

private fun nestedCallAdd first:int second:int
    return first + second
end

private fun nestedCallSquare value:int
    return value * value
end

it "uses the results of nested function calls as arguments" fun
    expect (nestedCallSquare (nestedCallAdd 1 2)) == 9
end

private fun localIntegerFunction
    value = 1
    return value
end

private fun localStringFunction
    value = "text"
    return value
end

it "keeps matching local names independent across functions" fun
    value = 2.5
    expect $"{localIntegerFunction} {localStringFunction}" == "1 text"
end

private fun functionCountDown value:int
    global.calls = global.calls + 1
    if value > 0
        functionCountDown (value - 1)
    end
end

it "recurses through functions without return values" fun
    global.calls = 0
    functionCountDown 5
    expect global.calls == 6
end

private fun functionFactorial value:int
    if value <= 1
        return 1
    end

    return value * (functionFactorial (value - 1))
end

it "combines values returned by recursive function calls" fun
    expect (functionFactorial 5) == 120
end

it "calls source-file entries with typed parameters" fun
    expect (fixtureIncrement 41) == 42
end

it "calls entries whose names contain multiple path components" fun
    expect fixtureEntities.player.speed * 2 == 14
end

it "calls functions declared in another source file" fun
    expect (fixtureTriple 5) == 15
end

fun toInt
end

it "overloads native value-returning functions with a parameterless void function" fun
    toInt
    expect (toInt 42.0) == 42
end

it "reassigns captures and returns caller information as primitive values" fun
    expect caller.main == 27
end

private fun sourceOverloadCount value:float
    return 5
end

private fun sourceOverloadCount value:int
    if value == 0
        return 0
    end

    return 1 + (sourceOverloadCount (value - 1))
end

it "keeps recursive overloads distinct during return inference and execution" fun
    expect (sourceOverloadCount 4) + (sourceOverloadCount 1.0) == 9
end

it "keeps file-private overload sets separate from each other and public functions" fun
    expect privateFirst == 23
    expect privateSecond == 43
    expect publicPick == 100
end

private fun returnAfterConditional value:int
    if value > 0
        return 1
    end

    return 0
end

private fun returnFromBothBranches value:int
    if value > 0
        return 1
    else
        return 0
    end
end

private fun returnFromElseIf value:int
    if value < 0
        return -1
    else if value == 0
        return 0
    else
        return 1
    end
end

private fun returnFromNestedBranches value:int
    if value > 0
        if value > 10
            return 2
        else
            return 1
        end
    else
        return 0
    end
end

private fun returnFromNestedFunction value:int
    fun returnAfterThreshold value:int
        if value > 10
            return 1
        end

        return 0
    end

    return returnAfterThreshold (value + 6)
end

private fun returnFromCompleteNestedFunction value:int
    fun returnFromNestedSign value:int
        if value > 0
            return 1
        else
            return 0
        end
    end

    return returnFromNestedSign value
end

it "accepts value-returning functions that return on every reachable path" fun
    expect (returnAfterConditional 5) == 1
    expect (returnFromBothBranches 5) == 1
    expect (returnFromElseIf 5) == 1
    expect (returnFromNestedBranches 5) == 1
    expect (returnFromNestedFunction 5) == 1
    expect (returnFromCompleteNestedFunction 5) == 1
end

delegate ReturnlessFlow value:int

private fun earlyReturnlessFlow value:int
    if value > 0
        return
    end

    stored = 1
end

private fun fallingThroughFlow value:int
    if value > 10
        return
    end
end

private fun invokeReturnlessFlow operation:ReturnlessFlow
    ReturnlessFlow.invoke 1 operation
    return 42
end

it "allows void functions to return early or fall through" fun
    expect (invokeReturnlessFlow earlyReturnlessFlow) == 42
    expect (invokeReturnlessFlow fallingThroughFlow) == 42
end

private fun returnBeforeDeclarations value:int
    return reachableTwice value

    fun reachableTwice value:int
        return value * 2
    end

    const REACHABLE_RETURN_LIMIT = 10
end

it "keeps function and constant declarations reachable after a return" fun
    expect (returnBeforeDeclarations 4) == 8
end

private fun successfulAssertion
    score = 10
    assert score >= 0
    return score
end

it "continues after an assertion whose runtime condition is true" fun
    expect successfulAssertion == 10
end

it "calls parameterized entries discovered in nested script directories" fun
    expect (discoveredEntities.player.speed 3) == 15
end

private fun voidNoReturn
    global.first = 1
end

private fun voidEmptyReturn
    global.second = 2
    if global.second == 2
        return
    end

    global.second = 3
end

it "invokes fallthrough and explicit void returns through a void signature" fun
    test.TestScript.invoke voidNoReturn
    test.TestScript.invoke voidEmptyReturn
    expect global.first + global.second == 3
end

private fun observeVoidReturn value:int
    global.reached = false
    if value > 0
        return
    end

    global.reached = true
end

it "exits void functions before their remaining statements" fun
    ReturnlessFlow.invoke 1 observeVoidReturn
    expect global.reached == false
    ReturnlessFlow.invoke (-1) observeVoidReturn
    expect global.reached == true
end
