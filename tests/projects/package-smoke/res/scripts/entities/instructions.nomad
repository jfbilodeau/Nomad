params entity:Entity

this.text.alignment = alignment.topLeft
entity.textColor = color.rgb 240 240 240
entity.textFont = global.font
this.keyCount = 0
this.clickCount = 0

this.onPress "keyboard" fun
    keyPressed entity
end
this.onPress "click" fun
    mouseClicked entity
end
this.onPress "fullscreen" toggleFullscreen
this.onPress "quit" quit

refreshInstructions entity

if global.automated
    keyPressed entity
    mouseClicked entity
    assert this.keyCount == 1
    assert this.clickCount == 1
    this.onTimer 10 false quit
end

fun refreshInstructions entity:Entity
    entity.text = $"NOMAD PACKAGING SMOKE TEST\n\nMove mouse: checkerboard follows pointer.\nSpace: keyboard counter. Left click: click counter.\nF11: fullscreen. Escape or window close: quit.\n\nKeyboard presses: {this.keyCount}\nMouse clicks: {this.clickCount}\n\nPass: readable text and a cyan/orange checkerboard.\nAudio playback is not tested."
end