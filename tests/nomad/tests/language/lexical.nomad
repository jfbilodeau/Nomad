it "ignores comments before and after statements and at the end of input" fun
    expect lexicalComments.leading == 1
    expect lexicalComments.trailing == 2
    expect lexicalComments.assignment == 3
    expect lexicalComments.emptyMarker == 4
    expect lexicalComments.compactMarker == 5
end

it "keeps comment markers inside quoted strings" fun
    text = "a # b"
    expect text.length == 5
    expect text[2] == "#"
    expect (text.startsWith "a ")
    expect (text.endsWith " b")
end

it "executes source files with Windows line endings" fun
    expect windowsLines == 42
end

it "treats empty comment-only and whitespace-only source entries as void functions" fun
    completed = 0
    test.TestScript.invoke lexicalVoid.empty
    completed = completed + 1
    test.TestScript.invoke lexicalVoid.comment
    completed = completed + 1
    test.TestScript.invoke lexicalVoid.blankLines
    completed = completed + 1
    test.TestScript.invoke lexicalVoid.whitespace
    completed = completed + 1
    expect completed == 4
end

private fun lexicalNoSpaceSubtract
    first=5
    second=1
    return first-second
end

private fun lexicalNoSpaceAdd
    first=5
    return first+1
end

it "accepts operators without surrounding spaces where token boundaries are unambiguous" fun
    expect (5+3) == 8
    expect (5*3) == 15
    expect lexicalNoSpaceSubtract == 4
    expect lexicalNoSpaceAdd == 6
    expect ((5)-(3)) == 2
    expect (5 - -3) == 8
end

it "accepts the supported identifier spellings" fun
    player = 7
    _player = 7
    score_1 = 7
    camelCase = 7
    PascalCase = 7
    x = 7
    _ = 7
    a1b2c3 = 7
    expect player == 7
    expect _player == 7
    expect score_1 == 7
    expect camelCase == 7
    expect PascalCase == 7
    expect x == 7
    expect _ == 7
    expect a1b2c3 == 7
end

it "preserves integer literal types and values" fun
    expect $"{keepInteger 0}" == "0"
    expect $"{keepInteger 7}" == "7"
    expect $"{keepInteger 42}" == "42"
    expect $"{keepInteger -42}" == "-42"
    expect $"{keepInteger 0x10}" == "16"
    expect $"{keepInteger 0xff}" == "255"
    expect $"{keepInteger 0xFF}" == "255"
    expect $"{keepInteger 2147483647}" == "2147483647"
    expect $"{keepInteger 2147483648}" == "2147483648"
    expect $"{keepInteger 9223372036854775807}" == "9223372036854775807"
    expect $"{keepInteger -9223372036854775807}" == "-9223372036854775807"
end

it "preserves float literal types and values" fun
    expect (keepFloat 0.5) == (toFloat "0.5")
    expect (keepFloat 10.0) == (toFloat "10.0")
    expect (keepFloat 0.0) == (toFloat "0.0")
    expect (keepFloat -1.25) == (toFloat "-1.25")
    expect (keepFloat 123.456) == (toFloat "123.456")
end

it "preserves boolean literal types and conditions" fun
    expect (keepBoolean true)
    expect !(keepBoolean false)
end
