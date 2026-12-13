delegate AudioCompletion

foreign class Audio
    foreign prop volume:float set
    foreign prop playing:bool
    foreign prop paused:bool
    foreign prop looping:bool
    foreign fun play
    foreign fun playLoop
    ## Plays the sound effect once and invokes the callback when it finishes naturally.
    ## ---
    ## - callback: Function to execute after the sound effect finishes.
    foreign fun playOnceThen callback:AudioCompletion
    foreign fun pause
    foreign fun resume
    foreign fun stop
end
