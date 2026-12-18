class Animation
    private init name:string variant:string direction:string frames:Sprite[]
        this.name = name
        this.variant = variant
        this.direction = direction
        this.frames = frames
    end

    prop frameCount this.frames.count

    fun nameIs name:string variant:string direction:string
        return this.name == name && this.variant == variant && this.direction == direction
    end
end
