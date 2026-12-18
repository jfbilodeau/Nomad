delegate DiscoveredIntegerEntry return int

private fun hasDiscoveredEntry name:string
    for candidate in system.getFunctions DiscoveredIntegerEntry
        if candidate.isScriptEntry && candidate.module == ""
            if candidate.qualifiedName == name
                return true
            end
        end
    end

    return false
end

it "derives source entry names from relative paths and ignores other file extensions" fun
    expect (hasDiscoveredEntry "init")
    expect (hasDiscoveredEntry "entities.player")
    expect (hasDiscoveredEntry "scene.play.intro")
    expect !(hasDiscoveredEntry "notes")
    expect !(hasDiscoveredEntry "entities.readme")
    expect init == 1
    expect entities.player == 2
    expect scene.play.intro == 3
end
