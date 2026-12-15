## Physics body movement modes.
enum body
    ## A fixed body that does not move during simulation.
    static

    ## A body moved by forces and collisions.
    dynamic

    ## A body moved by its configured velocity rather than forces.
    kinematic
end

## Collision shape kinds.
enum BodyShape
    ## No collision shape.
    None

    ## A rectangular collision shape.
    Rectangle

    ## A circular collision shape.
    Circle
end
