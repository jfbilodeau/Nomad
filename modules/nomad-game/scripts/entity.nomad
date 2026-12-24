open class Entity
    ## A callback invoked on a selected entity, with that entity as this.
    message CreationMessage

    ## An update callback invoked with the entity being updated as this.
    message UpdateCallback

    ## An arrival handler invoked with the entity that reached its destination as this.
    message ArrivalMessage

    ## A handler invoked with the animated entity as this when an animation cycle ends.
    message AnimationEndMessage

    animationDuration = 1
    animationRepeat = true
    animationReverse = false
    collisionMask = 0

    ## The ID assigned to this entity when it was created, local to its scene.
    present id = system.INVALID_ID

    mask = 0
    name = ""
    opacity = 1.0
    paused = false
    sensorMask = 0
    speed = 0.0
    spriteX = 0.0
    spriteY = 0.0
    visible = true
    z = 0.0

    private animationCountdown = 0
    private animationDirectionValue = "south"
    private animationDirty = false
    private animationFrameIndex = 0
    private animationNameValue = ""
    private animationVariantValue = "idle"
    private bodyHeightValue = 0.0
    private bodyInvalidated = true
    private bodyRadiusValue = 0.0
    private bodyShapeValue = BodyShape.None
    private bodyTypeValue = body.static
    private bodyWidthValue = 0.0
    private movingToDestination = false
    private onAnimationEnd:Entity.AnimationEndMessage
    private onArriveAtDestination:Entity.ArrivalMessage
    private onUpdateCallback:Entity.UpdateCallback
    private positionInvalidated = true
    private velocityInvalidated = true

    private init id:int x:float y:float
        this.id = id
        this.rectangle = new RectangleF x y 0.0 0.0
        this.previousPosition = new PointF this.rectangle.x this.rectangle.y
        this.velocity = new PointF
        this.destination = new PointF
        this.name = $"<entity{id}>"
    end

    fun setSpriteAnchor x:float y:float
        this.spriteX = x
        this.spriteY = y
    end

    fun setSpriteAnchor anchor:PointF
        this.setSpriteAnchor anchor.x anchor.y
    end

    fun setNoBody
        if this.bodyShapeValue == BodyShape.None
            return
        end

        this.bodyInvalidated = true
        this.bodyShapeValue = BodyShape.None
    end

    fun setCircleBody bodyType:body radius:float
        this.bodyInvalidated = true
        this.bodyShapeValue = BodyShape.Circle
        this.bodyTypeValue = bodyType
        this.bodyRadiusValue = radius
    end

    fun setRectangleBody bodyType:body width:float height:float
        this.bodyInvalidated = true
        this.bodyShapeValue = BodyShape.Rectangle
        this.bodyTypeValue = bodyType
        this.bodyWidthValue = width
        this.bodyHeightValue = height
    end

    ## Plays an animation without a completion handler.
    fun playAnimation variant:string duration:int repeat:bool reverse:bool
        this.playAnimationThen variant duration repeat reverse Entity.AnimationEndMessage.empty
    end

    ## Plays an animation and calls a handler when each cycle completes.
    ## ---
    ## - variant: Animation variant to play.
    ## - duration: Number of updates per animation frame.
    ## - repeat: Whether playback repeats.
    ## - reverse: Whether frames play in reverse order.
    ## - onAnimationEnd: Message invoked with this entity as this. An empty value disables the notification.
    fun playAnimationThen variant:string duration:int repeat:bool reverse:bool onAnimationEnd:Entity.AnimationEndMessage
        this.animationVariant = variant
        this.animationDuration = duration
        this.animationRepeat = repeat
        this.animationReverse = reverse
        this.onAnimationEnd = onAnimationEnd
        this.animationDirty = true
    end

    fun moveTo x:float y:float speed:float
        this.moveToThen x y speed Entity.ArrivalMessage.empty
    end

    ## Moves to a destination and calls a handler on arrival.
    ## ---
    ## - x: Destination x coordinate.
    ## - y: Destination y coordinate.
    ## - speed: Movement speed in pixels per second.
    ## - onArriveAtDestination: Message invoked once with this entity as this. An empty value disables the notification.
    fun moveToThen x:float y:float speed:float onArriveAtDestination:Entity.ArrivalMessage
        this.destination.x = x
        this.destination.y = y
        this.speed = speed
        this.onArriveAtDestination = onArriveAtDestination
        this.velocityInvalidated = true
        this.movingToDestination = true
    end

    fun moveTo destination:PointF speed:float
        this.moveToThen destination.x destination.y speed Entity.ArrivalMessage.empty
    end

    ## Moves to a destination and calls a handler on arrival.
    ## ---
    ## - destination: Destination coordinates.
    ## - speed: Movement speed in pixels per second.
    ## - onArriveAtDestination: Message invoked once with this entity as this. An empty value disables the notification.
    fun moveToThen destination:PointF speed:float onArriveAtDestination:Entity.ArrivalMessage
        this.moveToThen destination.x destination.y speed onArriveAtDestination
    end

    ## Sets the handler called when this entity updates.
    ## ---
    ## - callback: Message invoked with this entity as this. An empty value disables the handler.
    fun onUpdate callback:Entity.UpdateCallback
        this.onUpdateCallback = callback
    end

    private fun advanceAnimationCountdown
        this.animationCountdown = this.animationCountdown - 1
        return this.animationCountdown <= 0
    end

    private fun advanceAnimationFrame frameCount:int
        if this.animationReverse
            this.animationFrameIndex = this.animationFrameIndex - 1
            if this.animationFrameIndex <= 0
                if this.animationRepeat
                    this.animationFrameIndex = frameCount - 1
                end

                return true
            end
        else
            this.animationFrameIndex = this.animationFrameIndex + 1
            if this.animationFrameIndex >= frameCount
                if this.animationRepeat
                    this.animationFrameIndex = 0
                end

                return true
            end
        end

        return false
    end

    private fun reloadAnimationCountdown
        this.animationCountdown = this.animationDuration
    end

    private fun advanceMovement framesPerSecond:float
        if !this.movingToDestination
            return Entity.ArrivalMessage.empty
        end

        deltaX = this.destination.x - this.rectangle.x
        deltaY = this.destination.y - this.rectangle.y
        distance = math.hypotenuse deltaX deltaY
        frameSpeed = this.speed / framesPerSecond

        if distance > frameSpeed
            angle = math.atan2 deltaY deltaX
            this.setVelocity ((math.cosine angle) * frameSpeed) ((math.sine angle) * frameSpeed)
            return Entity.ArrivalMessage.empty
        end

        this.rectangle.x = this.destination.x
        this.rectangle.y = this.destination.y
        this.setVelocity 0.0 0.0
        this.movingToDestination = false
        return this.onArriveAtDestination
    end

    fun setVelocity x:float y:float
        if this.velocity.x != x || this.velocity.y != y
            this.velocity.x = x
            this.velocity.y = y
            this.velocityInvalidated = true
        end
    end

    fun setVelocity velocity:PointF
        this.setVelocity velocity.x velocity.y
    end

    fun setVelocityX x:float
        this.velocity.x = x
        this.velocityInvalidated = true
    end

    fun setVelocityY y:float
        this.velocity.y = y
        this.velocityInvalidated = true
    end

    fun move x:float y:float
        this.setVelocity x y
        this.movingToDestination = false
    end

    fun move velocity:PointF
        this.move velocity.x velocity.y
    end

    fun stopMoving
        this.move 0.0 0.0
    end

    fun pause
        this.paused = true
        this.velocityInvalidated = true
    end

    fun unpause
        this.paused = false
        this.velocityInvalidated = true
    end

    prop animationDirection
        return this.animationDirectionValue
    set
        if this.animationDirectionValue != value
            this.animationDirectionValue = value
            this.animationDirty = true
        end
    end

    prop animationName
        return this.animationNameValue
    set
        if this.animationNameValue != value
            this.animationNameValue = value
            this.animationDirty = true
        end
    end

    prop animationVariant
        return this.animationVariantValue
    set
        if this.animationVariantValue != value
            this.animationVariantValue = value
            this.animationDirty = true
        end
    end

    prop bodyHeight
        return this.bodyHeightValue
    end

    prop bodyRadius
        return this.bodyRadiusValue
    end

    prop bodyShape
        return this.bodyShapeValue
    end

    prop bodyType
        return this.bodyTypeValue
    end

    prop bodyWidth
        return this.bodyWidthValue
    end

    prop height
        return this.rectangle.height
    set
        this.rectangle.height = value
    end

    prop width
        return this.rectangle.width
    set
        this.rectangle.width = value
    end

    prop x
        return this.rectangle.x
    set
        this.rectangle.x = value
        this.destination.x = value
        this.positionInvalidated = true
    end

    prop y
        return this.rectangle.y
    set
        this.rectangle.y = value
        this.destination.y = value
        this.positionInvalidated = true
    end
end
