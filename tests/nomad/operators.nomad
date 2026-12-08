test "integer arithmetic and comparison" fun
    left = 12
    right = 3
    expect left + right == 15
    expect left - right == 9
    expect left * right == 36
    expect left / right == 4
    expect left > right
    expect left != right
end

test "boolean operators short circuit" fun
    calls = new int[1]
    fun called
        calls[0] = calls[0] + 1
        return true
    end

    expect not (false and called)
    expect true or called
    expect calls[0] == 0 "the right operand was not evaluated"
    expect true and called
    expect calls[0] == 1
end
