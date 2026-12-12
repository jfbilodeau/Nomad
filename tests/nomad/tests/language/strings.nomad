it "reads native properties from temporary string receivers" fun
    expect "Nomad".length == 5
end

it "counts Unicode code points rather than UTF-8 bytes" fun
    expect "J-F 😀".length == 5
end

it "indexes Unicode code points as integers" fun
    expect "Aé😀"[0] == 65
    expect "Aé😀"[1] == 233
    expect "Aé😀"[2] == 128512
    expect "Aé😀"[2] + 1 == 128513
end

it "uses Unicode casing when converting a string to uppercase" fun
    expect "héllo".toUpper == "HÉLLO"
end

it "uses Unicode casing when converting a string to lowercase" fun
    expect "HÉLLO".toLower == "héllo"
end
