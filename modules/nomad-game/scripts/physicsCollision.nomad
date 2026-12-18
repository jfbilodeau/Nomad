enum PhysicsCollisionKind
    SensorBegin
    SensorEnd
    ContactBegin
    ContactEnd
end

struct PhysicsCollision
    kind = PhysicsCollisionKind.SensorBegin
    firstShape = 0
    secondShape = 0

    init kind:PhysicsCollisionKind firstShape:int secondShape:int
        this.kind = kind
        this.firstShape = firstShape
        this.secondShape = secondShape
    end
end

delegate PhysicsCollisionHandler collision:PhysicsCollision
