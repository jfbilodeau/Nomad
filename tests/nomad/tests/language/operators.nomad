it "calculates and compares integers" fun
    left = 12
    right = 3
    expect left + right == 15
    expect left - right == 9
    expect left * right == 36
    expect left / right == 4
    expect left > right
    expect left != right
end

it "skips operands when the result is already determined" fun
    calls = new List<int>

    expect !(false && (calls.append 1) == 0)
    expect (true || (calls.append 2) == 0)
    expect calls.count == 0 "the right operand was not evaluated"
    expect true && (calls.append 3) == 0
    expect calls.count == 1
end

fun keepInteger value:int
    return value
end

fun keepFloat value:float
    return value
end

fun keepBoolean value:bool
    return value
end

it "negates values before passing or combining them" fun
    integer = 7
    floating = 2.5
    flag = false
    expect (keepBoolean !flag)
    expect (keepInteger (-integer)) == -7
    expect (keepFloat (-floating)) == -2.5
    expect integer + (-integer) == 0
    expect (-integer) + integer == 0
    expect floating + (-floating) == 0.0
    expect (-floating) + floating == 0.0
end
