struct Rectangle
    x = 0
    y = 0
    width = 0
    height = 0

    init
    end

    init x:int y:int width:int height:int
        this.x = x
        this.y = y
        this.width = width
        this.height = height
    end

    prop left this.x
    prop top this.y
    prop right this.x + this.width
    prop bottom this.y + this.height
    prop topLeft new Point this.x this.y
    prop size new Point this.width this.height

    fun move deltaX:int deltaY:int
        this.x = this.x + deltaX
        this.y = this.y + deltaY
    end
end
