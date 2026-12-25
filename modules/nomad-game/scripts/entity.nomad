open class Entity
    ## A callback invoked on a selected entity, with that entity as this.
    message OnCreation

    ## An update callback invoked with the entity being updated as this.
    message OnUpdate

    ## An arrival handler invoked with the entity that reached its destination as this.
    message OnArrival

    ## A handler invoked with the animated entity as this when an animation cycle ends.
    message OnAnimationEnd

    ## A handler called when a collision begins.
    message OnBeginCollision other:Entity[]

    ## A handler called when a collision ends.
    message OnEndCollision other:Entity[]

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

    ## The layer containing this entity.
    foreign prop layer:int set

    ## The name of the displayed sprite. Assigning it selects that sprite.
    foreign prop spriteName:string set

    ## The displayed sprite's width in pixels, or zero when no sprite is selected.
    foreign prop spriteWidth:int

    ## The displayed sprite's height in pixels, or zero when no sprite is selected.
    foreign prop spriteHeight:int

    ## The text displayed by this entity.
    foreign prop text:string set

    ## The point of the text anchored at this entity's text position.
    foreign prop textAlignment:alignment set

    ## The packed RGBA color used to draw the text.
    foreign prop textColor:int set

    ## The font used to draw the text.
    foreign prop textFont:Font set

    ## The maximum width of the text.
    foreign prop textWidth:float set

    ## The maximum height of the text.
    foreign prop textHeight:float set

    ## The spacing between lines of text.
    foreign prop textLineSpacing:float set

    ## The horizontal text offset from this entity's position.
    foreign prop textX:float set

    ## The vertical text offset from this entity's position.
    foreign prop textY:float set

    ## The distance moved since the previous position was recorded.
    prop distanceMoved math.hypotenuse (this.x - this.previousPosition.x) (this.y - this.previousPosition.y)

    ## Whether this entity's position differs from its previous position.
    prop hasMoved this.x != this.previousPosition.x || this.y != this.previousPosition.y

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
    private onAnimationEnd:Entity.OnAnimationEnd
    private onArriveAtDestination:Entity.OnArrival
    private onUpdateCallback:Entity.OnUpdate
    private onBeginCollisionCallback:Entity.OnBeginCollision
    private onEndCollisionCallback:Entity.OnEndCollision
    private beginCollisionMasks = new int[0]
    private beginCollisionHandlers = new Entity.OnBeginCollision[0]
    private endCollisionMasks = new int[0]
    private endCollisionHandlers = new Entity.OnEndCollision[0]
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
        this.playAnimationThen variant duration repeat reverse Entity.OnAnimationEnd.empty
    end

    ## Plays an animation and calls a handler when each cycle completes.
    ## ---
    ## - variant: Animation variant to play.
    ## - duration: Number of updates per animation frame.
    ## - repeat: Whether playback repeats.
    ## - reverse: Whether frames play in reverse order.
    ## - onAnimationEnd: Message invoked with this entity as this. An empty value disables the notification.
    fun playAnimationThen variant:string duration:int repeat:bool reverse:bool onAnimationEnd:Entity.OnAnimationEnd
        this.animationVariant = variant
        this.animationDuration = duration
        this.animationRepeat = repeat
        this.animationReverse = reverse
        this.onAnimationEnd = onAnimationEnd
        this.animationDirty = true
    end

    fun moveTo x:float y:float speed:float
        this.moveToThen x y speed Entity.OnArrival.empty
    end

    ## Moves to a destination and calls a handler on arrival.
    ## ---
    ## - x: Destination x coordinate.
    ## - y: Destination y coordinate.
    ## - speed: Movement speed in pixels per second.
    ## - onArriveAtDestination: Message invoked once with this entity as this. An empty value disables the notification.
    fun moveToThen x:float y:float speed:float onArriveAtDestination:Entity.OnArrival
        this.destination.x = x
        this.destination.y = y
        this.speed = speed
        this.onArriveAtDestination = onArriveAtDestination
        this.velocityInvalidated = true
        this.movingToDestination = true
    end

    fun moveTo destination:PointF speed:float
        this.moveToThen destination.x destination.y speed Entity.OnArrival.empty
    end

    ## Moves to a destination and calls a handler on arrival.
    ## ---
    ## - destination: Destination coordinates.
    ## - speed: Movement speed in pixels per second.
    ## - onArriveAtDestination: Message invoked once with this entity as this. An empty value disables the notification.
    fun moveToThen destination:PointF speed:float onArriveAtDestination:Entity.OnArrival
        this.moveToThen destination.x destination.y speed onArriveAtDestination
    end

    ## Sets the handler called when this entity updates.
    ## ---
    ## - callback: Message invoked with this entity as this. An empty value disables the handler.
    fun onUpdate callback:Entity.OnUpdate
        this.onUpdateCallback = callback
    end

    ## Sets the handler called when a collision begins.
    ## ---
    ## - callback: Message receiving this entity as this and an array of counterpart entities.
    fun onBeginCollision callback:Entity.OnBeginCollision
        this.onBeginCollisionCallback = callback
    end

    ## Sets the handler called when a collision ends.
    ## ---
    ## - callback: Message receiving this entity as this and an array of counterpart entities.
    fun onEndCollision callback:Entity.OnEndCollision
        this.onEndCollisionCallback = callback
    end

    ## Sets the handler for collisions beginning with a matching mask.
    ## ---
    ## - mask: Bits matched against the counterpart's collision category.
    ## - callback: Message receiving this entity as this and the counterpart array. An empty value disables the notification.
    fun onBeginCollisionWith mask:int callback:Entity.OnBeginCollision
        count = this.beginCollisionMasks.count
        for value in this.beginCollisionMasks
            if value == mask
                count = count - 1
            end
        end

        masks = new int[count + 1]
        handlers = new Entity.OnBeginCollision[count + 1]
        destination = 0
        for index in range 0 this.beginCollisionMasks.count
            if this.beginCollisionMasks[index] != mask
                masks[destination] = this.beginCollisionMasks[index]
                handlers[destination] = this.beginCollisionHandlers[index]
                destination = destination + 1
            end
        end

        masks[destination] = mask
        handlers[destination] = callback
        this.beginCollisionMasks = masks
        this.beginCollisionHandlers = handlers
    end

    ## Sets the handler for collisions ending with a matching mask.
    ## ---
    ## - mask: Bits matched against the counterpart's collision category.
    ## - callback: Message receiving this entity as this and the counterpart array. An empty value disables the notification.
    fun onEndCollisionWith mask:int callback:Entity.OnEndCollision
        count = this.endCollisionMasks.count
        for value in this.endCollisionMasks
            if value == mask
                count = count - 1
            end
        end

        masks = new int[count + 1]
        handlers = new Entity.OnEndCollision[count + 1]
        destination = 0
        for index in range 0 this.endCollisionMasks.count
            if this.endCollisionMasks[index] != mask
                masks[destination] = this.endCollisionMasks[index]
                handlers[destination] = this.endCollisionHandlers[index]
                destination = destination + 1
            end
        end

        masks[destination] = mask
        handlers[destination] = callback
        this.endCollisionMasks = masks
        this.endCollisionHandlers = handlers
    end

    private fun findBeginCollisionHandler mask:int
        for index in range 0 this.beginCollisionMasks.count
            if this.beginCollisionMasks[index] == mask
                return this.beginCollisionHandlers[index]
            end
        end

        return Entity.OnBeginCollision.empty
    end

    private fun findEndCollisionHandler mask:int
        for index in range 0 this.endCollisionMasks.count
            if this.endCollisionMasks[index] == mask
                return this.endCollisionHandlers[index]
            end
        end

        return Entity.OnEndCollision.empty
    end

    private fun notifyBeginCollision other:Entity[]
        callback = this.onBeginCollisionCallback
        if !(Entity.OnBeginCollision.isEmpty callback)
            callback.invoke this other
        end
    end

    private fun notifyEndCollision other:Entity[]
        callback = this.onEndCollisionCallback
        if !(Entity.OnEndCollision.isEmpty callback)
            callback.invoke this other
        end
    end

    private fun triggerBeginCollision other:Entity[] mask:int
        this.notifyBeginCollision other
        masks = this.beginCollisionMasks
        handlers = this.beginCollisionHandlers
        for index in range 0 masks.count
            callback = handlers[index]
            if (masks[index] & mask) != 0 && !(Entity.OnBeginCollision.isEmpty callback)
                callback.invoke this other
            end
        end
    end

    private fun triggerEndCollision other:Entity[] mask:int
        this.notifyEndCollision other
        masks = this.endCollisionMasks
        handlers = this.endCollisionHandlers
        for index in range 0 masks.count
            callback = handlers[index]
            if (masks[index] & mask) != 0 && !(Entity.OnEndCollision.isEmpty callback)
                callback.invoke this other
            end
        end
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
            return Entity.OnArrival.empty
        end

        deltaX = this.destination.x - this.rectangle.x
        deltaY = this.destination.y - this.rectangle.y
        distance = math.hypotenuse deltaX deltaY
        frameSpeed = this.speed / framesPerSecond

        if distance > frameSpeed
            angle = math.atan2 deltaY deltaX
            this.setVelocity ((math.cosine angle) * frameSpeed) ((math.sine angle) * frameSpeed)
            return Entity.OnArrival.empty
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
