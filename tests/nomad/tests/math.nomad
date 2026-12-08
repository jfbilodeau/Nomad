it "calls the public integer and float math overloads" fun
    expect (math.absolute (-7)) == 7
    expect (math.absolute (-7.5)) == 7.5
    expect (math.minimum 8 3) == 3
    expect (math.minimum 8.0 3.0) == 3.0
    expect (math.maximum 8 3) == 8
    expect (math.maximum 8.0 3.0) == 8.0
    expect (math.clamp 9 2 5) == 5
    expect (math.clamp (-9) 2 5) == 2
    expect (math.clamp 3 2 5) == 3
    expect (math.clamp 9.0 2.0 5.0) == 5.0
    expect (math.clamp (-9.0) 2.0 5.0) == 2.0
    expect (math.clamp 3.0 2.0 5.0) == 3.0
    expect (math.squareRoot 9.0) == 3.0
    expect (math.power 2.0 3.0) == 8.0
    expect (math.round 2.5) == 3.0
    expect (math.round (-2.5)) == -3.0
    expect (math.truncate 2.9) == 2.0
    expect (math.truncate (-2.9)) == -2.0
    expect (math.floor (-2.1)) == -3.0
    expect (math.ceiling (-2.1)) == -2.0
    expect (math.absolute ((math.sine (pi / 2.0)) - 1.0)) < 0.000001
    expect (math.cosine 0.0) == 1.0
    expect (math.absolute ((math.tangent (pi / 4.0)) - 1.0)) < 0.000001
    expect (math.absolute ((math.arcSine 1.0) - pi / 2.0)) < 0.000001
    expect (math.arcCosine 1.0) == 0.0
    expect (math.absolute ((math.arcTangent 1.0) - pi / 4.0)) < 0.000001
    expect (math.absolute ((math.atan2 1.0 (-1.0)) - 3.0 * pi / 4.0)) < 0.000001
    expect (math.absolute ((math.atan2 (-1.0) (-1.0)) + 3.0 * pi / 4.0)) < 0.000001
    expect (math.logarithm 1.0) == 0.0
    expect (math.logarithm10 100.0) == 2.0
    expect (math.exponential 0.0) == 1.0
    expect (math.absolute ((math.logarithm (math.exponential 2.0)) - 2.0)) < 0.000001
    expect (math.absolute ((math.toRadians 180.0) - pi)) < 0.000001
    expect (math.absolute ((math.toDegrees pi) - 180.0)) < 0.0001
    expect (math.hypotenuse 3.0 4.0) == 5.0
end

private fun inspectIntegerBounds value:int minimum:int maximum:int
    expect (math.minimum minimum maximum) == minimum
    expect (math.maximum minimum maximum) == maximum
    expect (math.absolute (-9223372036854775807)) == 9223372036854775807
    return math.clamp value minimum maximum
end

it "preserves integer extremes without overflowing math bounds" fun
    expect (inspectIntegerBounds (-9223372036854775808) (-9223372036854775808) 9223372036854775807) == -9223372036854775808
    expect (inspectIntegerBounds 0 (-9223372036854775808) 9223372036854775807) == 0
    expect (inspectIntegerBounds 9223372036854775807 (-9223372036854775808) 9223372036854775807) == 9223372036854775807
end
