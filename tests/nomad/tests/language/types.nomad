private fun inferredIntegerValue
    value = 10
    return value
end

private fun inferredFloatValue
    ratio = 0.5
    return ratio
end

private fun inferredStringValue
    text = "hello"
    return text
end

private fun inferredFalseValue
    flag = false
    return flag
end

private fun inferredComparisonValue
    flag = 1 < 2
    return flag
end

private fun inferredCopiedValue
    copy = 3
    other = copy
    return other
end

it "infers primitive types from initial assignments and copied values" fun
    expect inferredIntegerValue == 10
    expect $"{inferredIntegerValue}" == "10"
    expect inferredFloatValue == 0.5
    expect inferredStringValue == "hello"
    expect inferredFalseValue == false
    expect inferredComparisonValue == true
    expect inferredCopiedValue == 3
    expect $"{inferredCopiedValue}" == "3"
end

it "reassigns values without changing their inferred type" fun
    value = 1
    value = 2
    value = value + 3
    expect value == 5
end

it "converts primitive values through the existing typed native functions" fun
    expect (toFloat 10) == 10.0
    expect (toInt 13.2) == 13
    value = 1
    flag = value == 1
    expect flag == true
    score = 10
    expect $"{score}" == "10"
end

it "selects conversion overloads from the argument type" fun
    expect (toInt 1.9) == 1
    expect (toInt "42") == 42
    expect (toFloat "2.5") == 2.5
end

it "provides pi as a floating-point constant" fun
    expect pi == (math.arcCosine -1.0)
end

it "preserves primitive types and values in constant declarations" fun
    const TYPE_MAX_SCORE = 1000
    const TYPE_HALF = 0.5
    const TYPE_NAME = "nomad"
    const TYPE_ENABLED = true
    const TYPE_HEX = 0x20
    expect TYPE_MAX_SCORE == 1000
    expect $"{TYPE_MAX_SCORE}" == "1000"
    expect TYPE_HALF == 0.5
    expect TYPE_NAME == "nomad"
    expect TYPE_ENABLED == true
    expect TYPE_HEX == 32
    expect $"{TYPE_HEX}" == "32"
end

it "uses the ordinary operator rules when evaluating constant expressions" fun
    const CONSTANT_OTHER = 41
    const CONSTANT_PRECEDENCE = 2 + 3 * 4
    const CONSTANT_SUBTRACT = 10 - 2 - 3
    const CONSTANT_DIVIDE = 100 / 10 / 2
    const CONSTANT_GROUPING = (1 + 2) * 3
    const CONSTANT_NEGATIVE = -5
    const CONSTANT_REMAINDER = 17 % 5
    const CONSTANT_XOR = 6 ^ 3
    const CONSTANT_AND = 6 & 3
    const CONSTANT_OR = 6 | 3
    const CONSTANT_REFERENCE = CONSTANT_OTHER + 1
    expect CONSTANT_PRECEDENCE == 14
    expect CONSTANT_SUBTRACT == 5
    expect CONSTANT_DIVIDE == 5
    expect CONSTANT_GROUPING == 9
    expect CONSTANT_NEGATIVE == -5
    expect CONSTANT_REMAINDER == 2
    expect CONSTANT_XOR == 5
    expect CONSTANT_AND == 2
    expect CONSTANT_OR == 7
    expect CONSTANT_REFERENCE == 42
end

it "reads constants declared in another source file" fun
    expect MIGRATION_SHARED + 1 == 13
end

enum MigrationEqualityState
    idle
    walking
end

it "reassigns enum values and compares values of the same enum type" fun
    state = MigrationEqualityState.idle
    state = MigrationEqualityState.walking
    expect state == MigrationEqualityState.walking
end

it "reads enum types and values declared in another source file" fun
    expect fixtureWalkingState == MigrationSharedState.walking
    expect $"{fixtureWalkingState}" == "walking"
end

enum MigrationNumberedState
    initial = 17
    next
    negative = -3
    followingNegative
    one = 1
end

class MigrationNumberedHolder
    state:MigrationNumberedState
end

struct MigrationNumberedValue
    state:MigrationNumberedState
end

struct MigrationNumberedOuter
    value:MigrationNumberedValue
end

it "defaults numbered enum fields and arrays to one instead of the first member" fun
    holder = new MigrationNumberedHolder
    value = new MigrationNumberedValue
    outer = new MigrationNumberedOuter
    values = new MigrationNumberedState[2]
    expect holder.state == MigrationNumberedState.one
    expect value.state == MigrationNumberedState.one
    expect outer.value.state == MigrationNumberedState.one
    expect values[0] == MigrationNumberedState.one
    expect values[1] == MigrationNumberedState.one
    values[0] = MigrationNumberedState.next
    expect values[0] == MigrationNumberedState.next
    expect values[1] == MigrationNumberedState.one
    copied = value
    copied.state = MigrationNumberedState.negative
    expect value.state == MigrationNumberedState.one
    expect copied.state == MigrationNumberedState.negative
    expect $"{holder.state}" == "one"
end

it "shares typed context variables across separate functions" fun
    fixtureWriteScore
    expect fixtureReadScore == 26
end
