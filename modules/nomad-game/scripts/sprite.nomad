class Sprite
    private init name:string texture:Texture source:Rectangle frame:Rectangle
        this.name = name
        this.texture = texture
        this.source = source
        this.frame = frame
    end

    prop width this.source.width
    prop height this.source.height
end
