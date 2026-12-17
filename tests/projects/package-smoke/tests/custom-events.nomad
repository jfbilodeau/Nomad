delegate CustomEvent value:float

private fun setEntityCustomEvent target:game.Entity callback:CustomEvent
    target.customEvent = callback
end

private fun setSceneCustomEvent target:game.Scene callback:CustomEvent
    target.customEvent = callback
end

private fun invokeSceneCustomEvent target:game.Scene value:float
    callback = target.customEvent
    if !CustomEvent.isEmpty callback
        CustomEvent.invoke value callback
    end
end

private fun broadcastCustomEvent entities:game.Entity[] value:float
    invoked = 0
    for entity in entities
        callback = entity.customEvent
        if !CustomEvent.isEmpty callback
            CustomEvent.invoke value callback
            invoked = invoked + 1
        end
    end

    return invoked
end

it "broadcasts custom-event fields over an empty game query" fun
    entities = game.select fun entity
        return true
    end

    expect (broadcastCustomEvent entities 2.5) == 0
end
