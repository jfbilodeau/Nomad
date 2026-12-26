class SelectionVisitCounter
    count = 0
end

it "returns an empty entity array without invoking predicates in an empty game" fun
    visits = new SelectionVisitCounter
    matches = game.select fun entity
        visits.count = visits.count + 1
        return entity.visible
    end

    expect matches.count == 0
    expect visits.count == 0
end
