class PhysicsBody
    foreign init world:PhysicsWorld type:body
    foreign prop valid:bool
    foreign prop x:float
    foreign prop y:float
    foreign prop angle:float
    foreign fun setTransform x:float y:float angle:float
    foreign fun setVelocity x:float y:float
    foreign fun addCircle center:Point radius:float category:int mask:int sensor:bool
    foreign fun addRectangle rectangle:Rectangle category:int mask:int sensor:bool
    foreign fun destroy
end
