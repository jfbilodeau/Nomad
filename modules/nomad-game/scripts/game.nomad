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

    ## Creates a new scene.
    ## An unbound initializer raises a runtime error.
    ## ---
    ## - function: Function that initializes the scene in its scene context.
    ##
    ## The allocated scene ID. Creation and initialization are queued.
    fun createScene function:game.SceneCallback
        return game.createSceneThen function game.SceneCallback.empty
    end

    ## Creates a new scene using an exact script-function name.
    ## Missing names are logged and raise a runtime error.
    ## ---
    ## - functionName: Exact name of the function that initializes the scene.
    ##
    ## The allocated scene ID. Creation and initialization are queued.
    fun createSceneByName functionName:string
        return game.createSceneByNameThen functionName game.SceneCallback.empty
    end

    ## Creates a scene by name and executes a function after its initializer.
    ## Missing initializer names are logged and raise a runtime error.
    ## ---
    ## - functionName: Exact name of the function that initializes the scene.
    ## - postCreateFunction: Function to execute afterward in the same scene context. An empty callback is ignored.
    ##
    ## The allocated scene ID. Creation and both callbacks are queued.
    foreign fun createSceneByNameThen functionName:string postCreateFunction:game.SceneCallback return int

    ## Creates a scene and executes a function after its initializer.
    ## ---
    ## - function: Function that initializes the scene in its scene context.
    ## - postCreateFunction: Function to execute afterward in the same scene context. An empty callback is ignored.
    ##
    ## The allocated scene ID. Creation and both callbacks are queued.
    foreign fun createSceneThen function:game.SceneCallback postCreateFunction:game.SceneCallback return int

    ## Returns the current entity.
    ## Raises a runtime error outside an entity context.
    foreign fun entity return game.Entity

    ## Returns true if this function is executing in a scene.
    foreign fun isInScene return bool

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

    ## Returns the current scene.
    ## Raises a runtime error outside a scene context.
    foreign fun scene return game.Scene

    ## Finds matching entities across every scene and layer.
    ## Candidates are snapshotted before predicates run, including the current entity if it matches.
    ## Predicates run synchronously without implicitly changing the current scene or entity context.
    ## An unbound predicate raises a runtime error.
    ## ---
    ## - predicate: Tests each candidate entity.
    ##
    ## A snapshot array of matching entity references in scene traversal order, then entity insertion order.
    ## The references do not keep native entities or scenes alive.
    foreign fun select predicate:game.SelectPredicate return game.Entity[]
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

## Debug console and physics-drawing settings.
hub game.debug
    ## Whether physics debug drawing is visible. Only has an effect in debug mode.
    ## Saved to `debug.json` when changed.
    foreign prop draw:bool set

    ## Debug console visibility and UI scale.
    hub console
        ## The debug console UI scale, clamped between 0.8 and 2.0.
        ## Saved to `debug.json` when changed. Non-finite values are ignored.
        foreign prop scale:float set

        ## Whether the debug console is visible. Only has an effect in debug mode.
        ## Saved to `debug.json` when changed.
        foreign prop visible:bool set
    end

end

## Music streaming, playback state, volume, and automatic pause.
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

    ## Streams and repeatedly plays a music resource from the music directory.
    ## ---
    ## - name: The extensionless dotted name of a streamed music resource.
    foreign fun play name:string

    ## Streams and plays a music resource once from the music directory.
    ## ---
    ## - name: The extensionless dotted name of a streamed music resource.
    foreign fun playOnce name:string

    ## Streams a music resource once and invokes a callback when it finishes naturally.
    ## ---
    ## - name: The extensionless dotted name of a streamed music resource.
    ## - callback: Function to execute after the music finishes.
    foreign fun playThen name:string callback:AudioCompletion

    ## Pauses the current music track.
    foreign fun pause

    ## Resumes the paused music track.
    foreign fun resume

    ## Stops the current music track and releases its stream.
    foreign fun stop
end
