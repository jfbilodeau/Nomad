foreign class PhysicsWorld
    foreign init gravityX:float gravityY:float
    foreign prop valid:bool
    foreign fun step timeStep:float
    foreign fun forEachCollision handler:PhysicsCollisionHandler
    foreign fun destroy
end
