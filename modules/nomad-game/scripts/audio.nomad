delegate AudioCompletion

## A sound effect that can be played, paused, resumed, stopped, looped, and adjusted independently.
foreign class Audio
    ## Instance volume, clamped to the range 0.0 through 1.0.
    foreign prop volume:float set

    ## Whether the sound effect is currently playing.
    foreign prop playing:bool

    ## Whether the sound effect is paused.
    foreign prop paused:bool

    ## Whether the playback track is configured to loop.
    foreign prop looping:bool

    ## Plays the sound effect once from the beginning.
    foreign fun play

    ## Plays the sound effect repeatedly from the beginning.
    foreign fun playLoop

    ## Plays the sound effect once and invokes the callback when it finishes naturally.
    ## ---
    ## - callback: Function to execute after the sound effect finishes.
    foreign fun playOnceThen callback:AudioCompletion

    ## Pauses the sound effect.
    foreign fun pause

    ## Resumes the paused sound effect.
    foreign fun resume

    ## Stops playback and cancels any pending completion callback.
    foreign fun stop
end
