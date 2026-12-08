it "substitutes typed variables into compiled format strings" fun
    name = "J-F"
    score = 10
    expect $"Player {name} got {score} points" == "Player J-F got 10 points"
end

it "supports the existing literal variable constant and context formatting forms" fun
    expect $"" == ""
    expect $"no placeholders" == "no placeholders"
    first = 1
    second = 2
    expect $"{first}" == "1"
    expect $"{first}{second}" == "12"
    negative = -3
    expect $"[{negative}]" == "[-3]"
    expect $"{first} and {first}" == "1 and 1"
    flag = true
    expect $"{flag}" == "true"
    text = "inner"
    expect $"<{text}>" == "<inner>"
    expect $"line\nbreak" == "line\nbreak"
    global.formatValue = 5
    expect $"{global.formatValue}" == "5"
    const FORMAT_LIMIT = 9
    expect $"{FORMAT_LIMIT}" == "9"
end

private fun describeCurrentFormatValue value:int
    return $"value={value}"
end

it "formats the current values of function parameters on each call" fun
    first = describeCurrentFormatValue 1
    second = describeCurrentFormatValue 2
    expect $"{first},{second}" == "value=1,value=2"
end

private fun formatAnswer
    return 42
end

private fun formatLabel
    return "x"
end

it "invokes parameterless functions used as format placeholders" fun
    expect $"{formatLabel}={formatAnswer}" == "x=42"
end

private fun formatStateAnswer
    value = 40 + 2
    return value
end

it "preserves caller locals across calls made while formatting" fun
    before = 7
    text = $"{formatStateAnswer}"
    after = before + 1
    expect $"{before}:{text}:{after}" == "7:42:8"
end

it "infers forward function results used in format expressions" fun
    value = fixtureForwardAnswer
    expect $"{value + 1}" == "42"
end

private fun advanceFormattedScore
    global.score = global.score + 1
    return global.score
end

it "evaluates format placeholders in their source order" fun
    global.score = 0
    expect $"{global.score}:{advanceFormattedScore + 0}:{global.score}:{advanceFormattedScore}:{global.score + 0}" == "0:1:1:2:2"
end
