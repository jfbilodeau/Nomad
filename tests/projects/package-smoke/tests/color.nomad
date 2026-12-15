open hub color
    fun colorTestExtension
        return color.rgb 1 2 3
    end
end

it "packs masked integer components without overflowing" fun
    expect (color.rgb 17 34 51) == 0x112233FF
    expect (color.rgba 17 34 51 68) == 0x11223344
    expect (color.rgba -1 256 511 -256) == 0xFF00FF00
    expect (color.rgb 256 257 258) == 0x000102FF
    expect (color.rgba -9223372036854775808 9223372036854775807 -9223372036854775807 9223372036854775806) == 0x00FF01FE
    expect color.colorTestExtension == 0x010203FF
end

it "extracts and rebuilds packed colors including the VGA palette" fun
    palette = new List<int>
    
    palette.append color.BLACK
    palette.append color.BLUE
    palette.append color.GREEN
    palette.append color.CYAN
    palette.append color.RED
    palette.append color.MAGENTA
    palette.append color.BROWN
    palette.append color.LIGHT_GRAY
    palette.append color.DARK_GRAY
    palette.append color.LIGHT_BLUE
    palette.append color.LIGHT_GREEN
    palette.append color.LIGHT_CYAN
    palette.append color.LIGHT_RED
    palette.append color.LIGHT_MAGENTA
    palette.append color.YELLOW
    palette.append color.WHITE

    for packed in palette
        red = color.getRed packed
        green = color.getGreen packed
        blue = color.getBlue packed
        expect (color.getAlpha packed) == 255
        expect (color.rgb red green blue) == packed
    end

    expect (color.getRed color.BROWN) == 170
    expect (color.getGreen color.BROWN) == 85
    expect (color.getBlue color.BROWN) == 0
    expect (color.getRed 0x123456789A) == 0x34
    expect (color.getGreen 0x123456789A) == 0x56
    expect (color.getBlue 0x123456789A) == 0x78
    expect (color.getAlpha 0x123456789A) == 0x9A
    expect (color.getRed -1) == 255
    expect (color.getGreen -1) == 255
    expect (color.getBlue -1) == 255
    expect (color.getAlpha -1) == 255
    expect (color.getRed -9223372036854775808) == 0
    expect (color.getAlpha -9223372036854775808) == 0
end

it "clamps normalized components and rounds them to the nearest byte" fun
    expect (color.rgba 1.0 0.5 0.0 0.25) == 0xFF800040
    expect (color.rgb 1.0 0.5 0.0) == 0xFF8000FF
    expect (color.rgba -0.5 1.5 0.0 1.0) == 0x00FF00FF
    expect (color.rgba 0.0 0.0 0.0 0.0) == 0
    expect (color.getRedFloat 0xFF008040) == 1.0
    expect (color.getGreenFloat 0xFF008040) == 0.0
    expect (color.getBlueFloat 0xFF008040) == 128.0 / 255.0
    expect (color.getAlphaFloat 0xFF008040) == 64.0 / 255.0
    expect (color.getRedFloat -1) == 1.0
    expect (color.getAlphaFloat 0x100000080) == 128.0 / 255.0
end

it "round-trips every stored byte through normalized components" fun
    for component in range 0 256
        packed = color.rgba component component component component
        red = color.getRedFloat packed
        green = color.getGreenFloat packed
        blue = color.getBlueFloat packed
        alpha = color.getAlphaFloat packed
        expect (color.rgba red green blue alpha) == packed
    end
end

it "clamps infinities and reports NaN components before using zero" fun
    unbounded = toFloat "inf"
    notANumber = toFloat "nan"
    expect (color.rgba unbounded (-unbounded) 0.0 1.0) == 0xFF0000FF
    expect (color.rgba notANumber 0.5 1.0 notANumber) == 0x0080FF00
end
