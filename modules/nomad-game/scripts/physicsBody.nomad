foreign class PhysicsBody
    foreign init world:PhysicsWorld type:body
    foreign prop valid:bool
    foreign prop x:float
    foreign prop y:float
    foreign prop angle:float
    foreign fun setTransform x:float y:float angle:float
    foreign fun setVelocity x:float y:float
    foreign fun addCircle center:PointF radius:float category:int mask:int sensor:bool return int
    foreign fun addRectangle rectangle:RectangleF category:int mask:int sensor:bool return int
    foreign fun setContactEvents shape:int enabled:bool
    foreign fun destroy
end
