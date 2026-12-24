params entity:game.Entity

this.setSprite "sprites.checker"
this.sprite.x = 32.0
this.sprite.y = 32.0
entity.onUpdate fun
    followMouse this
end
this.text.color = 0xFFF
