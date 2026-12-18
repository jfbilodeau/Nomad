struct Point
    x = 0
    y = 0

    init
    end

    init x:int y:int
        this.x = x
        this.y = y
    end

    fun move deltaX:int deltaY:int
        this.x = this.x + deltaX
        this.y = this.y + deltaY
    end
end
