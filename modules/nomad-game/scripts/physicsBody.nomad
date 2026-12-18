## A rigid body in a PhysicsWorld.
foreign class PhysicsBody
    ## Creates a body in the supplied physics world.
    ## ---
    ## - world: World that contains the body.
    ## - type: Static, dynamic, or kinematic body mode.
    foreign init world:PhysicsWorld type:body

    ## Whether the native body still exists.
    foreign prop valid:bool

    ## Horizontal position in the physics world.
    foreign prop x:float

    ## Vertical position in the physics world.
    foreign prop y:float

    ## Rotation angle in radians.
    foreign prop angle:float

    ## Sets the body's position and rotation.
    ## ---
    ## - x: Horizontal position.
    ## - y: Vertical position.
    ## - angle: Rotation in radians.
    foreign fun setTransform x:float y:float angle:float

    ## Sets linear velocity.
    ## ---
    ## - x: Horizontal velocity.
    ## - y: Vertical velocity.
    foreign fun setVelocity x:float y:float

    ## Adds a circle shape and returns its identifier.
    ## ---
    ## - center: Center relative to the body.
    ## - radius: Circle radius.
    ## - category: Collision category bits.
    ## - mask: Collision mask bits.
    ## - sensor: Whether the shape is a sensor.
    foreign fun addCircle center:PointF radius:float category:int mask:int sensor:bool return int

    ## Adds a rectangle shape and returns its identifier.
    ## ---
    ## - rectangle: Rectangle relative to the body.
    ## - category: Collision category bits.
    ## - mask: Collision mask bits.
    ## - sensor: Whether the shape is a sensor.
    foreign fun addRectangle rectangle:RectangleF category:int mask:int sensor:bool return int

    ## Enables or disables contact events for a shape.
    ## ---
    ## - shape: Shape identifier returned by addCircle or addRectangle.
    ## - enabled: Whether contact events are enabled.
    foreign fun setContactEvents shape:int enabled:bool

    ## Removes the native body from its physics world.
    foreign fun destroy
end
