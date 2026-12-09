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

it "evaluates dynamic templates in their live expression context" fun
    expect formatting.dynamic.initialScore == "Score: 10"
    expect formatting.dynamic.updatedScore == "Score: 20"
    expect formatting.dynamic.arithmetic == "total = 30"
    expect formatting.dynamic.functionParameter == "Value: 42"
    expect formatting.dynamic.functionCall == "42"
    expect formatting.dynamic.contextVariable == "10"
    expect formatting.dynamic.nativeMember == "NOMAD"
    expect formatting.dynamic.invalidPlaceholder == "{invalid identifier: 'missing'}"
    expect formatting.dynamic.nested == "compiled dynamic 11"
    expect formatting.dynamic.escapedText == "unchanged \\n }"
    expect formatting.dynamic.empty == ""
end

it "evaluates compiled format expressions across functions locals and nested formats" fun
    expect formatting.compiled.arithmetic == "total = 30"
    expect formatting.compiled.functionCall == "30"
    expect formatting.compiled.functionLocal == "12"
    expect formatting.compiled.nested == "outer inner 11"
    expect formatting.compiled.repeatedLocal == "3:5:3:20"
    expect formatting.compiled.operators == "false:true:1:-3"
    expect formatting.compiled.nativeMembers == "hi:4"
    expect formatting.compiled.floatingPoint == "3"
    expect formatting.compiled.quotedBrace == "3:true:}"
    expect formatting.compiled.parameterCalls == "2:10"
    expect formatting.compiled.updatedLocal == "2:6"
end
