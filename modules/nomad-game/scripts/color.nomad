## Packed RGBA colors, with the classic 16-color VGA palette.
## Colors use `0xRRGGBBAA`; the palette constants are opaque.
open hub color
    ## Opaque VGA black (`#000000`).
    const BLACK = 0x000000FF

    ## Opaque VGA blue (`#0000AA`).
    const BLUE = 0x0000AAFF

    ## Opaque VGA green (`#00AA00`).
    const GREEN = 0x00AA00FF

    ## Opaque VGA cyan (`#00AAAA`).
    const CYAN = 0x00AAAAFF

    ## Opaque VGA red (`#AA0000`).
    const RED = 0xAA0000FF

    ## Opaque VGA magenta (`#AA00AA`).
    const MAGENTA = 0xAA00AAFF

    ## Opaque VGA brown (`#AA5500`).
    const BROWN = 0xAA5500FF

    ## Opaque VGA light gray (`#AAAAAA`).
    const LIGHT_GRAY = 0xAAAAAAFF

    ## Opaque VGA dark gray (`#555555`).
    const DARK_GRAY = 0x555555FF

    ## Opaque VGA light blue (`#5555FF`).
    const LIGHT_BLUE = 0x5555FFFF

    ## Opaque VGA light green (`#55FF55`).
    const LIGHT_GREEN = 0x55FF55FF

    ## Opaque VGA light cyan (`#55FFFF`).
    const LIGHT_CYAN = 0x55FFFFFF

    ## Opaque VGA light red (`#FF5555`).
    const LIGHT_RED = 0xFF5555FF

    ## Opaque VGA light magenta (`#FF55FF`).
    const LIGHT_MAGENTA = 0xFF55FFFF

    ## Opaque VGA yellow (`#FFFF55`).
    const YELLOW = 0xFFFF55FF

    ## Opaque VGA white (`#FFFFFF`).
    const WHITE = 0xFFFFFFFF

    private fun quantizeComponent component:float
        if component != component
            print "Warning: NaN color component; using 0.0."
            return 0
        end

        if component <= 0.0
            return 0
        end

        if component >= 1.0
            return 255
        end

        return toInt (component * 255.0 + 0.5)
    end

    ## Creates an opaque color from integer RGB components.
    ## ---
    ## - red: Red component; only the low 8 bits are used.
    ## - green: Green component; only the low 8 bits are used.
    ## - blue: Blue component; only the low 8 bits are used.
    ##
    ## A packed RGBA integer with alpha 255.
    fun rgb red:int green:int blue:int
        return color.rgba red green blue 255
    end

    ## Creates an opaque color from normalized RGB components.
    ## Components are clamped to 0.0 through 1.0 and rounded to the nearest byte.
    ## NaN components print a warning and become zero.
    ## ---
    ## - red: Normalized red component.
    ## - green: Normalized green component.
    ## - blue: Normalized blue component.
    ##
    ## A packed RGBA integer with alpha 255.
    fun rgb red:float green:float blue:float
        return color.rgba red green blue 1.0
    end

    ## Creates a color from integer RGBA components.
    ## ---
    ## - red: Red component; only the low 8 bits are used.
    ## - green: Green component; only the low 8 bits are used.
    ## - blue: Blue component; only the low 8 bits are used.
    ## - alpha: Alpha component; only the low 8 bits are used.
    ##
    ## A packed RGBA integer.
    fun rgba red:int green:int blue:int alpha:int
        return (red & 0xFF) * 0x1000000 | (green & 0xFF) * 0x10000 | (blue & 0xFF) * 0x100 | (alpha & 0xFF)
    end

    ## Creates a color from normalized RGBA components.
    ## Components are clamped to 0.0 through 1.0 and rounded to the nearest byte.
    ## NaN components print a warning and become zero.
    ## ---
    ## - red: Normalized red component.
    ## - green: Normalized green component.
    ## - blue: Normalized blue component.
    ## - alpha: Normalized alpha component.
    ##
    ## A packed RGBA integer. A component of 0.5 becomes byte 128.
    fun rgba red:float green:float blue:float alpha:float
        redByte = color.quantizeComponent red
        greenByte = color.quantizeComponent green
        blueByte = color.quantizeComponent blue
        alphaByte = color.quantizeComponent alpha
        return color.rgba redByte greenByte blueByte alphaByte
    end

    ## Extracts the red byte from a packed RGBA integer.
    ## ---
    ## - value: Packed RGBA color; bits above the low 32 are ignored.
    ##
    ## The red component from 0 through 255.
    fun getRed value:int
        return (value & 0xFF000000) / 0x1000000
    end

    ## Extracts the green byte from a packed RGBA integer.
    ## ---
    ## - value: Packed RGBA color; bits above the low 32 are ignored.
    ##
    ## The green component from 0 through 255.
    fun getGreen value:int
        return (value & 0x00FF0000) / 0x10000
    end

    ## Extracts the blue byte from a packed RGBA integer.
    ## ---
    ## - value: Packed RGBA color; bits above the low 32 are ignored.
    ##
    ## The blue component from 0 through 255.
    fun getBlue value:int
        return (value & 0x0000FF00) / 0x100
    end

    ## Extracts the alpha byte from a packed RGBA integer.
    ## ---
    ## - value: Packed RGBA color; bits above the low 32 are ignored.
    ##
    ## The alpha component from 0 through 255.
    fun getAlpha value:int
        return value & 0xFF
    end

    ## Extracts normalized red from a packed RGBA integer.
    ## ---
    ## - value: Packed RGBA color; bits above the low 32 are ignored.
    ##
    ## The stored red byte divided by 255.0.
    fun getRedFloat value:int
        return (toFloat (color.getRed value)) / 255.0
    end

    ## Extracts normalized green from a packed RGBA integer.
    ## ---
    ## - value: Packed RGBA color; bits above the low 32 are ignored.
    ##
    ## The stored green byte divided by 255.0.
    fun getGreenFloat value:int
        return (toFloat (color.getGreen value)) / 255.0
    end

    ## Extracts normalized blue from a packed RGBA integer.
    ## ---
    ## - value: Packed RGBA color; bits above the low 32 are ignored.
    ##
    ## The stored blue byte divided by 255.0.
    fun getBlueFloat value:int
        return (toFloat (color.getBlue value)) / 255.0
    end

    ## Extracts normalized alpha from a packed RGBA integer.
    ## ---
    ## - value: Packed RGBA color; bits above the low 32 are ignored.
    ##
    ## The stored alpha byte divided by 255.0.
    fun getAlphaFloat value:int
        return (toFloat (color.getAlpha value)) / 255.0
    end
end

## A packed RGBA color value. Assigning or passing a Color copies it.
struct Color
    private packedValue = 0

    ## Creates a transparent black color.
    init
    end

    ## Creates a color from a packed RGBA integer.
    ## ---
    ## - value: Packed color; only the low 32 bits are used.
    init value:int
        this.value = value
    end

    ## The packed RGBA integer. Writing it retains only the low 32 bits.
    prop value
        return this.packedValue
    set
        this.packedValue = value & 0xFFFFFFFF
    end

    ## The red byte. Writing it uses the low 8 bits and preserves the other components.
    prop red
        return color.getRed this.value
    set
        this.value = color.rgba value this.green this.blue this.alpha
    end

    ## The green byte. Writing it uses the low 8 bits and preserves the other components.
    prop green
        return color.getGreen this.value
    set
        this.value = color.rgba this.red value this.blue this.alpha
    end

    ## The blue byte. Writing it uses the low 8 bits and preserves the other components.
    prop blue
        return color.getBlue this.value
    set
        this.value = color.rgba this.red this.green value this.alpha
    end

    ## The alpha byte. Writing it uses the low 8 bits and preserves the other components.
    prop alpha
        return color.getAlpha this.value
    set
        this.value = color.rgba this.red this.green this.blue value
    end

    ## Normalized red. Writes clamp to 0.0 through 1.0 and round to the nearest byte.
    ## NaN prints a warning and becomes zero. Other components are preserved.
    prop redFloat
        return color.getRedFloat this.value
    set
        this.value = color.rgba value this.greenFloat this.blueFloat this.alphaFloat
    end

    ## Normalized green. Writes clamp to 0.0 through 1.0 and round to the nearest byte.
    ## NaN prints a warning and becomes zero. Other components are preserved.
    prop greenFloat
        return color.getGreenFloat this.value
    set
        this.value = color.rgba this.redFloat value this.blueFloat this.alphaFloat
    end

    ## Normalized blue. Writes clamp to 0.0 through 1.0 and round to the nearest byte.
    ## NaN prints a warning and becomes zero. Other components are preserved.
    prop blueFloat
        return color.getBlueFloat this.value
    set
        this.value = color.rgba this.redFloat this.greenFloat value this.alphaFloat
    end

    ## Normalized alpha. Writes clamp to 0.0 through 1.0 and round to the nearest byte.
    ## NaN prints a warning and becomes zero. Other components are preserved.
    prop alphaFloat
        return color.getAlphaFloat this.value
    set
        this.value = color.rgba this.redFloat this.greenFloat this.blueFloat value
    end
end
