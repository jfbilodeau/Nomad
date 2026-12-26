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

it "edits Color bytes independently and copies packed values" fun
    shade = new Color 0x11223344
    shade.red = 0x1FF
    expect shade.value == 0xFF223344
    shade.green = -1
    expect shade.value == 0xFFFF3344
    shade.blue = 256
    expect shade.value == 0xFFFF0044
    shade.alpha = 511
    expect shade.value == 0xFFFF00FF

    copied = shade
    copied.value = 0x155667788
    expect copied.value == 0x55667788
    expect shade.value == 0xFFFF00FF
    copied.value = -1
    expect copied.value == 0xFFFFFFFF
end

it "edits normalized Color components with the existing color rules" fun
    shade = new Color 0x11223344
    shade.redFloat = 0.5
    expect shade.value == 0x80223344
    shade.greenFloat = -1.0
    expect shade.value == 0x80003344
    shade.blueFloat = 2.0
    expect shade.value == 0x8000FF44
    shade.alphaFloat = 0.25
    expect shade.value == 0x8000FF40
    expect shade.redFloat == 128.0 / 255.0
    expect shade.greenFloat == 0.0
    expect shade.blueFloat == 1.0
    expect shade.alphaFloat == 64.0 / 255.0

    unbounded = toFloat "inf"
    notANumber = toFloat "nan"
    shade.redFloat = unbounded
    shade.blueFloat = -unbounded
    shade.greenFloat = notANumber
    shade.alphaFloat = notANumber
    expect shade.value == 0xFF000000
end

it "preserves every stored Color byte through float property writes" fun
    for component in range 0 256
        packed = color.rgba component component component component
        shade = new Color packed
        shade.redFloat = shade.redFloat
        shade.greenFloat = shade.greenFloat
        shade.blueFloat = shade.blueFloat
        shade.alphaFloat = shade.alphaFloat
        expect shade.value == packed
    end
end
