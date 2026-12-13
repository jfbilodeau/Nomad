## A two-dimensional physics world.
foreign class PhysicsWorld
    ## Creates a world with the supplied gravity.
    ## ---
    ## - gravityX: Horizontal gravity.
    ## - gravityY: Vertical gravity.
    foreign init gravityX:float gravityY:float

    ## Whether the native physics world still exists.
    foreign prop valid:bool

    ## Advances the physics simulation.
    ## ---
    ## - timeStep: Time in seconds; must be finite and nonnegative.
    foreign fun step timeStep:float

    ## Invokes the handler for each collision in the current snapshot.
    ## ---
    ## - handler: Function to execute for each collision.
    foreign fun forEachCollision handler:PhysicsCollisionHandler

    ## Destroys the native world and invalidates its bodies.
    foreign fun destroy
end
