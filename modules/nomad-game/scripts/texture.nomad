## Native texture metadata. The texture becomes invalid when its Game shuts down.
foreign class Texture
    ## Resource name of the texture.
    foreign prop name:string

    ## Texture width in pixels.
    foreign prop width:int

    ## Texture height in pixels.
    foreign prop height:int

    ## Whether the native texture is still available.
    foreign prop valid:bool
end
