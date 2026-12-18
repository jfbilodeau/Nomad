struct RectangleF
    x = 0.0
    y = 0.0
    width = 0.0
    height = 0.0

    init
    end

    init x:float y:float width:float height:float
        this.x = x
        this.y = y
        this.width = width
        this.height = height
    end

    prop left this.x
    prop top this.y
    prop right this.x + this.width
    prop bottom this.y + this.height
    prop topLeft new PointF this.x this.y
    prop size new PointF this.width this.height

    fun move deltaX:float deltaY:float
        this.x = this.x + deltaX
        this.y = this.y + deltaY
    end
end
