private fun operatorAdd left:int right:int
    return left + right
end

private fun operatorAdd left:float right:float
    return left + right
end

private fun operatorSubtract left:int right:int
    return left - right
end

private fun operatorSubtract left:float right:float
    return left - right
end

private fun operatorMultiply left:int right:int
    return left * right
end

private fun operatorMultiply left:float right:float
    return left * right
end

private fun operatorDivide left:int right:int
    return left / right
end

private fun operatorDivide left:float right:float
    return left / right
end

private fun operatorRemainder left:int right:int
    return left % right
end

private fun operatorBitAnd left:int right:int
    return left & right
end

private fun operatorBitOr left:int right:int
    return left | right
end

private fun operatorBitXor left:int right:int
    return left ^ right
end

private fun operatorLess left:int right:int
    return left < right
end

private fun operatorLess left:float right:float
    return left < right
end

private fun operatorLessEqual left:int right:int
    return left <= right
end

private fun operatorLessEqual left:float right:float
    return left <= right
end

private fun operatorGreater left:int right:int
    return left > right
end

private fun operatorGreater left:float right:float
    return left > right
end

private fun operatorGreaterEqual left:int right:int
    return left >= right
end

private fun operatorGreaterEqual left:float right:float
    return left >= right
end

private fun operatorEqual left:int right:int
    return left == right
end

private fun operatorEqual left:float right:float
    return left == right
end

private fun operatorEqual left:bool right:bool
    return left == right
end

private fun operatorEqual left:string right:string
    return left == right
end

private fun operatorNotEqual left:int right:int
    return left != right
end

private fun operatorNotEqual left:float right:float
    return left != right
end

private fun operatorNotEqual left:bool right:bool
    return left != right
end

private fun operatorNotEqual left:string right:string
    return left != right
end

private fun operatorAnd left:bool right:bool
    return left && right
end

private fun operatorOr left:bool right:bool
    return left || right
end

private fun operatorNegate value:int
    return -value
end

private fun operatorNegate value:float
    return -value
end

private fun operatorNot value:bool
    return !value
end

private fun operatorAbsolute value:int
    return +value
end

private fun operatorAbsolute value:float
    return +value
end

private fun operatorSine value:float
    return sin value
end

private fun operatorCosine value:float
    return cos value
end

private fun operatorTangent value:float
    return tan value
end

private fun operatorFloatsAreClose actual:float expected:float
    return (math.absolute (actual - expected)) <= (toFloat "0.00001") * (math.maximum 1.0 (math.absolute expected))
end

it "calculates folded and parameter-based integer operations consistently" fun
    expect (7 + 3) == 10
    expect (operatorAdd 7 3) == 10
    expect (7 - 3) == 4
    expect (operatorSubtract 7 3) == 4
    expect (3 - 7) == -4
    expect (operatorSubtract 3 7) == -4
    expect (7 * 3) == 21
    expect (operatorMultiply 7 3) == 21
    expect ((-7) * 3) == -21
    expect (operatorMultiply (-7) 3) == -21
    expect (7 / 3) == 2
    expect (operatorDivide 7 3) == 2
    expect ((-7) / 2) == -3
    expect (operatorDivide (-7) 2) == -3
    expect (17 % 5) == 2
    expect (operatorRemainder 17 5) == 2
    expect ((-7) % 3) == -1
    expect (operatorRemainder (-7) 3) == -1
    expect (6 & 3) == 2
    expect (operatorBitAnd 6 3) == 2
    expect (6 | 3) == 7
    expect (operatorBitOr 6 3) == 7
    expect (6 ^ 3) == 5
    expect (operatorBitXor 6 3) == 5
    expect (5 ^ 5) == 0
    expect (operatorBitXor 5 5) == 0
    expect (9223372036854775807 & 255) == 255
    expect (operatorBitAnd 9223372036854775807 255) == 255
    expect (1099511627776 + 1) == 1099511627777
    expect (operatorAdd 1099511627776 1) == 1099511627777
end

it "calculates folded and parameter-based float operations within the same tolerance" fun
    expect (operatorFloatsAreClose (7.5 + 2.5) 10.0)
    expect (operatorFloatsAreClose (operatorAdd 7.5 2.5) 10.0)
    expect (operatorFloatsAreClose (7.5 - 2.5) 5.0)
    expect (operatorFloatsAreClose (operatorSubtract 7.5 2.5) 5.0)
    expect (operatorFloatsAreClose (2.5 - 7.5) (-5.0))
    expect (operatorFloatsAreClose (operatorSubtract 2.5 7.5) (-5.0))
    expect (operatorFloatsAreClose (7.5 * 2.5) 18.75)
    expect (operatorFloatsAreClose (operatorMultiply 7.5 2.5) 18.75)
    expect (operatorFloatsAreClose (7.5 / 2.5) 3.0)
    expect (operatorFloatsAreClose (operatorDivide 7.5 2.5) 3.0)
    expect (operatorFloatsAreClose (1.0 / 4.0) 0.25)
    expect (operatorFloatsAreClose (operatorDivide 1.0 4.0) 0.25)
end

it "compares folded values and runtime operands consistently across primitive types" fun
    expect (3 < 7) == true
    expect (operatorLess 3 7) == true
    expect (7 < 3) == false
    expect (operatorLess 7 3) == false
    expect (7 < 7) == false
    expect (operatorLess 7 7) == false
    expect (3 <= 7) == true
    expect (operatorLessEqual 3 7) == true
    expect (7 <= 7) == true
    expect (operatorLessEqual 7 7) == true
    expect (8 <= 7) == false
    expect (operatorLessEqual 8 7) == false
    expect (7 > 3) == true
    expect (operatorGreater 7 3) == true
    expect (3 > 7) == false
    expect (operatorGreater 3 7) == false
    expect (7 > 7) == false
    expect (operatorGreater 7 7) == false
    expect (7 >= 3) == true
    expect (operatorGreaterEqual 7 3) == true
    expect (7 >= 7) == true
    expect (operatorGreaterEqual 7 7) == true
    expect (6 >= 7) == false
    expect (operatorGreaterEqual 6 7) == false
    expect (7 == 7) == true
    expect (operatorEqual 7 7) == true
    expect (7 == 3) == false
    expect (operatorEqual 7 3) == false
    expect (7 != 3) == true
    expect (operatorNotEqual 7 3) == true
    expect (7 != 7) == false
    expect (operatorNotEqual 7 7) == false
    expect ((-1) < 0) == true
    expect (operatorLess (-1) 0) == true
    expect (1.5 < 2.5) == true
    expect (operatorLess 1.5 2.5) == true
    expect (2.5 < 1.5) == false
    expect (operatorLess 2.5 1.5) == false
    expect (2.5 <= 2.5) == true
    expect (operatorLessEqual 2.5 2.5) == true
    expect (2.5 > 1.5) == true
    expect (operatorGreater 2.5 1.5) == true
    expect (1.5 >= 2.5) == false
    expect (operatorGreaterEqual 1.5 2.5) == false
    expect (2.5 == 2.5) == true
    expect (operatorEqual 2.5 2.5) == true
    expect (2.5 != 2.5) == false
    expect (operatorNotEqual 2.5 2.5) == false
    expect (true == true) == true
    expect (operatorEqual true true) == true
    expect (true == false) == false
    expect (operatorEqual true false) == false
    expect (true != false) == true
    expect (operatorNotEqual true false) == true
    expect (false != false) == false
    expect (operatorNotEqual false false) == false
    expect ("abc" == "abc") == true
    expect (operatorEqual "abc" "abc") == true
    expect ("abc" == "abd") == false
    expect (operatorEqual "abc" "abd") == false
    expect ("abc" == "ab") == false
    expect (operatorEqual "abc" "ab") == false
    expect ("" == "") == true
    expect (operatorEqual "" "") == true
    expect ("abc" != "abd") == true
    expect (operatorNotEqual "abc" "abd") == true
    expect ("abc" != "abc") == false
    expect (operatorNotEqual "abc" "abc") == false
    expect ("Abc" != "abc") == true
    expect (operatorNotEqual "Abc" "abc") == true
end

it "uses the same boolean truth tables for constants and function parameters" fun
    expect (false && false) == false
    expect (operatorAnd false false) == false
    expect (false || false) == false
    expect (operatorOr false false) == false
    expect (false && true) == false
    expect (operatorAnd false true) == false
    expect (false || true) == true
    expect (operatorOr false true) == true
    expect (true && false) == false
    expect (operatorAnd true false) == false
    expect (true || false) == true
    expect (operatorOr true false) == true
    expect (true && true) == true
    expect (operatorAnd true true) == true
    expect (true || true) == true
    expect (operatorOr true true) == true
end

private fun operatorMarkTrue
    global.operatorCalled = true
    return true
end

it "does not invoke skipped boolean operands" fun
    global.operatorCalled = false
    first = false && operatorMarkTrue
    second = true || operatorMarkTrue
    expect global.operatorCalled == false
end

it "negates typed parameters and folded expressions" fun
    expect (operatorNegate 5) == -5
    expect (operatorNegate 2.5) == -2.5
    expect (operatorNot true) == false
    expect (operatorNot false) == true
    expect (-(3 + 4)) == -7
    expect (!(1 < 2)) == false
end

private fun parameterKeepInteger value:int
    return value
end

private fun parameterKeepFloat value:float
    return value
end

private fun parameterKeepBoolean value:bool
    return value
end

private fun applyUnaryParameters integer:int floating:float flag:bool
    return (parameterKeepBoolean !flag) && (parameterKeepInteger (-integer)) == -7 && (parameterKeepFloat (-floating)) == -2.5 && integer + (-integer) == 0 && (-integer) + integer == 0 && floating + (-floating) == 0.0 && (-floating) + floating == 0.0
end

it "negates parameters before passing or combining their values" fun
    expect (applyUnaryParameters 7 2.5 false)
end

it "takes absolute values with unary plus for parameters and constants" fun
    expect (operatorAbsolute (-5)) == 5
    expect (operatorAbsolute 7) == 7
    expect (operatorAbsolute (-2.5)) == 2.5
    expect (+(0 - 5)) == 5
    expect (+(0.0 - 1.5)) == 1.5
end

it "evaluates trigonometric operators consistently in runtime and folded expressions" fun
    expect (operatorFloatsAreClose (operatorSine 0.5) (math.sine 0.5))
    expect (operatorFloatsAreClose (sin 0.5) (math.sine 0.5))
    expect (operatorFloatsAreClose (sin(0.25 + 0.25)) (math.sine 0.5))
    expect (operatorFloatsAreClose (operatorCosine 0.5) (math.cosine 0.5))
    expect (operatorFloatsAreClose (cos 0.5) (math.cosine 0.5))
    expect (operatorFloatsAreClose (cos(0.25 + 0.25)) (math.cosine 0.5))
    expect (operatorFloatsAreClose (operatorTangent 0.5) (math.tangent 0.5))
    expect (operatorFloatsAreClose (tan 0.5) (math.tangent 0.5))
    expect (operatorFloatsAreClose (tan(0.25 + 0.25)) (math.tangent 0.5))
end

private fun equalityGreeting name:string
    return $"hi {name}"
end

it "compares strings produced by nonterminal operands without losing their values" fun
    name = "bob"
    first = (equalityGreeting name) == $"hi {name}"
    second = (equalityGreeting "x") != (equalityGreeting "x")
    third = (equalityGreeting name) == "hi bob"
    result = "fail"
    if first && !second && third
        result = "ok"
    end

    expect result == "ok"
end

private fun countStringMatches remaining:int text:string
    if remaining == 0
        return 0
    end

    if text == "x"
        return 1 + (countStringMatches (remaining - 1) text)
    end

    return countStringMatches (remaining - 1) text
end

it "preserves state while comparing strings through recursive calls" fun
    expect (countStringMatches 50 "x") == 50
end

it "applies the documented precedence and left associativity to folded expressions" fun
    expect (10 + 2 * 3) == 16
    expect (2 * 3 + 10) == 16
    expect ((10 + 2) * 3) == 36
    expect (10 - 6 / 2) == 7
    expect (10 + 7 % 4) == 13
    expect (2 * 3 % 4) == 2
    expect (10 - 4 - 3) == 3
    expect (100 / 10 / 2) == 5
    expect (20 % 7 % 4) == 2
    expect (2 * 3 * 4) == 24
    expect (1 + 2 | 4) == 7
    expect (4 | 1 + 2) == 7
    expect (1 | 2 ^ 3) == 0
    expect (6 & 3 ^ 1) == 2
    expect (6 ^ 3 & 5) == 5
    expect (6 & 3 == 2) == true
    expect (1 + 2 > 2) == true
    expect (2 * 3 == 6) == true
    expect (1 < 2 && 2 < 3) == true
    expect (1 > 2 || 2 < 3) == true
    expect (true || false && false) == false
    expect (false && false || true) == false
    expect (true || (false && false)) == true
    expect ((1 | 2) ^ 3) == 0
    expect (1 | (2 ^ 3)) == 1
    expect (((((1 + 2))))) == 3
    expect (-2 * 3) == -6
    expect (- 2 * 3) == -6
    expect (!false && false) == false
    expect (!(false && false)) == true
end

it "preserves arithmetic precedence and associativity for runtime variables" fun
    first = 10
    second = 2
    third = 3
    fourth = 4
    expect first + second * third - fourth / second == 14

    first = 10
    second = 4
    third = 3
    expect first - second - third == 3
end
