open hub game
    ## Creates a controllable instance of a preloaded sound effect.
    ## ---
    ## audioName: Extensionless dotted resource name.
    ## ---
    ## A new Audio instance with its own playback track.
    ## Missing resources or unavailable playback raise a runtime error.
    foreign fun loadAudio audioName:string return Audio

    ## Loads a font for displaying text.
    ## ---
    ## fontName: Resource name of the font file.
    ## fontSize: Font point size.
    ## ---
    ## A Font that remains referenced while it is in use.
    foreign fun loadFont fontName:string fontSize:int return Font

    ## Loads an image from a PNG file.
    ## ---
    ## imageName: Resource name without the .png extension.
    ## ---
    ## An integer texture ID. Each call loads a separate texture,
    ## including repeated calls with the same name.
    foreign fun loadImage imageName:string return int
end
