## Game settings, resource loading, and access to scenes and the window.
open hub game
    ## The packed RGBA clear color of the game window. Only the low 32 bits are used.
    foreign prop clearColor:int set

    ## The name of the game.
    foreign prop name:string set

    ## The organization that made the game.
    foreign prop organization:string set

    ## The master game volume from 0.0 to 1.0. Values outside this range are clamped.
    foreign prop volume:float set

    ## Creates a controllable instance of a preloaded sound effect.
    ## ---
    ## - audioName: Extensionless dotted resource name.
    ##
    ## A new Audio instance with its own playback track.
    ## Missing resources or unavailable playback raise a runtime error.
    foreign fun loadAudio audioName:string return Audio

    ## Loads a font for displaying text.
    ## ---
    ## - fontName: Resource name of the font file.
    ## - fontSize: Font point size.
    ##
    ## A Font that remains referenced while it is in use.
    foreign fun loadFont fontName:string fontSize:int return Font

    ## Loads an image from a PNG file.
    ## ---
    ## - imageName: Resource name without the .png extension.
    ##
    ## An Image object. Each call loads a separate image,
    ## including repeated calls with the same name.
    foreign fun loadImage imageName:string return Image
end

## Global sound-effect volume, automatic pause, and playback controls.
open hub game.audio
    ## Whether pausing the game automatically pauses playing sound effects.
    foreign prop pauseAutomatically:bool set

    ## The sound-effect volume from 0.0 to 1.0. Values outside this range are clamped.
    foreign prop volume:float set

    ## Pauses every playing sound effect.
    foreign fun pauseAll

    ## Resumes every paused sound effect.
    foreign fun resumeAll

    ## Stops every playing or paused sound effect.
    foreign fun stopAll
end

## Music playback state, volume, and automatic pause.
open hub game.music
    ## Whether the current music track repeats indefinitely.
    foreign prop looping:bool

    ## Whether pausing the game automatically pauses playing music.
    foreign prop pauseAutomatically:bool set

    ## Whether music is currently paused.
    foreign prop paused:bool

    ## Whether music is currently playing.
    foreign prop playing:bool

    ## The music volume from 0.0 to 1.0. Values outside this range are clamped.
    foreign prop volume:float set
end
