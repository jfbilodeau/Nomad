open hub reopenedFixture
    value = 20

    fun second
        return 22
    end
end

it "reopens hubs across source files and resolves forward calls" fun
    expect reopenedFixture.first == 42
end

const HUB_GLOBAL_VALUE = 1

hub nestedHubFixture
    const parentValue = 2

    open hub inner
        const localValue = 3

        fun calculate
            return nestedHubFixture.inner.localValue + nestedHubFixture.parentValue + HUB_GLOBAL_VALUE
        end
    end
end

open hub nestedHubFixture.inner
    fun read
        return nestedHubFixture.inner.calculate
    end
end

it "prefixes nested hub declarations without introducing implicit lookup" fun
    expect nestedHubFixture.inner.read == 6
end

hub enumHubFixture
    enum State
        Ready
        Busy
    end

    state = enumHubFixture.State.Ready
    name = "test"

    fun describe value:enumHubFixture.State
        if value == enumHubFixture.State.Ready
            return $"{enumHubFixture.name}:{enumHubFixture.state == enumHubFixture.State.Ready}"
        end

        return "busy"
    end
end

it "resolves hub enum values and qualified format expressions" fun
    expect (enumHubFixture.describe enumHubFixture.State.Ready) == "test:true"
end

private fun readForwardStaticSecond
    return forwardStaticHub.second
end

hub forwardStaticHub
    first = readForwardStaticSecond
    second = 10
end

it "makes forward static values available to runtime initializers" fun
    expect forwardStaticHub.first == 10
end

open hub orderedFirstHub
    first = 10
end

hub orderedSecondHub
    second = orderedFirstHub.first + 1
end

open hub orderedFirstHub
    third = orderedSecondHub.second + 1
end

it "preserves cross-hub initialization order when a hub is reopened" fun
    expect orderedFirstHub.third == 12
end

private fun changeRuntimeHubValue
    returnAfterRuntimeHubCall.first = returnAfterRuntimeHubCall.first + 1
    return returnAfterRuntimeHubCall.first
end

hub returnAfterRuntimeHubCall
    first = 10
    second = changeRuntimeHubValue
    third = returnAfterRuntimeHubCall.first
    fourth = 5
end

it "does not propagate stale static values across runtime initializer calls" fun
    expect returnAfterRuntimeHubCall.second == 11
    expect returnAfterRuntimeHubCall.fourth == 5
    expect returnAfterRuntimeHubCall.third == 11
end

private fun readLaterRuntimeHubValue
    return defaultRuntimeHub.later
end

private fun calculateLaterRuntimeHubValue
    return 42
end

hub defaultRuntimeHub
    first = readLaterRuntimeHubValue
    later = calculateLaterRuntimeHubValue
end

it "provides safe typed defaults before later runtime values initialize" fun
    expect defaultRuntimeHub.later == 42
    expect defaultRuntimeHub.first == 0
end

hub firstFormattedHub
    const title = "first"
    value = 10
    text = $"{firstFormattedHub.title}:{firstFormattedHub.value + 1}"
end

hub secondFormattedHub
    const title = "second"
    value = 20
    text = $"{secondFormattedHub.title}:{secondFormattedHub.value + 1}"
end

it "retains each declaring hub when formatting initialized expressions" fun
    expect $"{firstFormattedHub.text}/{secondFormattedHub.text}" == "first:11/second:21"
end

hub firstSimpleFormattedHub
    const title = "first"
    text = $"{firstSimpleFormattedHub.title}"
end

hub secondSimpleFormattedHub
    const title = "second"
    text = $"{secondSimpleFormattedHub.title}"
end

it "keeps simple format initializers independent across hub scopes" fun
    expect $"{firstSimpleFormattedHub.text}/{secondSimpleFormattedHub.text}" == "first/second"
end

private class PrivateCounterState
    value = 0
end

private const PRIVATE_COUNTER_INCREMENT = 2

hub privateCounterFixture
    private state = new PrivateCounterState

    private fun advance
        privateCounterFixture.state.value = privateCounterFixture.state.value + PRIVATE_COUNTER_INCREMENT
        return privateCounterFixture.state.value
    end

    fun next
        return privateCounterFixture.advance
    end
end

it "initializes private hub references and calls qualified private members" fun
    expect privateCounterFixture.next == 2
    expect privateCounterFixture.next == 4
    expect privateCounterFixture.next == 6
end

hub formattedPropertyFixture
    reads = 0

    prop next
        formattedPropertyFixture.reads = formattedPropertyFixture.reads + 1
        return formattedPropertyFixture.reads
    end

    prop text $"property {formattedPropertyFixture.reads}"
end

it "formats hub property getters in source order without retaining their results" fun
    before = system.objectCount
    expect $"{formattedPropertyFixture.next}:{formattedPropertyFixture.next}" == "1:2"
    expect formattedPropertyFixture.reads == 2
    expect $"{formattedPropertyFixture.text}" == "property 2"
    expect system.objectCount == before
end
