## UTF-8 text with Unicode-aware queries and transformations.
foreign class string
    ## Number of Unicode code points. Invalid UTF-8 raises a runtime error.
    foreign prop length:int

    ## Number of bytes in the UTF-8 text.
    foreign prop byteLength:int

    ## Whether the string is empty.
    foreign prop isEmpty:bool

    ## Unicode code point at a zero-based index.
    ## Invalid UTF-8 or an out-of-range index raises a runtime error.
    foreign prop [index:int]:int

    ## Tests whether text occurs in this string.
    ## ---
    ## - text: Text to find. Both strings must contain valid UTF-8.
    foreign fun contains text:string return bool

    ## Tests whether the string ends with text.
    ## ---
    ## - text: Suffix to find. Both strings must contain valid UTF-8.
    foreign fun endsWith text:string return bool

    ## Tests whether the string starts with text.
    ## ---
    ## - text: Prefix to find. Both strings must contain valid UTF-8.
    foreign fun startsWith text:string return bool

    ## Returns a lowercase copy using Unicode casing.
    foreign fun toLower return string

    ## Returns an uppercase copy using Unicode casing.
    foreign fun toUpper return string

    ## Returns a copy without leading or trailing whitespace.
    foreign fun trim return string

    ## Returns a copy without trailing whitespace.
    foreign fun trimEnd return string

    ## Returns a copy without leading whitespace.
    foreign fun trimStart return string
end
