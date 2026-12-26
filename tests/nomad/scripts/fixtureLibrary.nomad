const MIGRATION_SHARED = 12

enum MigrationSharedState
    idle
    walking
end

fun fixtureTriple value:int
    return value * 3
end

fun fixtureForwardAnswer
    return 41
end

fun fixtureWalkingState
    return MigrationSharedState.walking
end

fun fixtureWriteScore
    global.score = 25
end

fun fixtureReadScore
    return global.score + 1
end

open hub reopenedFixture
    fun first
        return reopenedFixture.second + reopenedFixture.value
    end
end 
