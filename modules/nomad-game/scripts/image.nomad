## An image backed by a native texture. The image becomes invalid when its Game shuts down.
foreign class Image
    ## Resource name of the image.
    foreign prop name:string

    ## Image width in pixels.
    foreign prop width:int

    ## Image height in pixels.
    foreign prop height:int

    ## Whether the native texture is still available.
    foreign prop valid:bool
end
