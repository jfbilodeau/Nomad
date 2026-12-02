open hub game
    class Entity
        opacity = 1.0
        paused = false
        speed = 0.0
        visible = true
        z = 0.0

        private positionInvalidated = true
        private velocityInvalidated = true

        private init x:float y:float
            # Stage constructor results before field assignments for exception cleanup.
            rectangle = new Rectangle x y 0.0 0.0
            this.rectangle = rectangle
            previousPosition = new Point this.rectangle.x this.rectangle.y
            this.previousPosition = previousPosition
            velocity = new Point
            this.velocity = velocity
            destination = new Point
            this.destination = destination
        end

        fun pause
            this.paused = true
            this.velocityInvalidated = true
        end

        fun unpause
            this.paused = false
            this.velocityInvalidated = true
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
end
