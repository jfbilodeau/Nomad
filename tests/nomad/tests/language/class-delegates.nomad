class OwnedCallbackReceiver
    delegate Measure value:int return int
    delegate Equivalent value:int return int
    number = 40
    callback = OwnedCallbackReceiver.Measure.empty

    fun calculate value:int
        return this.number + value
    end

    fun captured offset:int
        return keepOwnedCallback fun value
            return this.number + value + offset
        end
    end

    fun continued offset:int
        return keepOwnedCallback then value
        return this.number + value + offset
    end
end

open class ExternalCallbackReceiver
    number = 7

    fun calculate value:int
        return this.number + value
    end
end

delegate ExternalCallbackReceiver.Measure value:int return int

private fun keepOwnedCallback callback:OwnedCallbackReceiver.Measure
    return callback
end

private fun keepEquivalentOwnedCallback callback:OwnedCallbackReceiver.Equivalent
    return callback
end

private fun keepExternalCallback callback:ExternalCallbackReceiver.Measure
    return callback
end

it "invokes class-owned callbacks without passing their bound receiver again" fun
    receiver = new OwnedCallbackReceiver
    callback = keepOwnedCallback bind receiver calculate
    expect (OwnedCallbackReceiver.Measure.invoke 2 callback) == 42
    equivalent = keepEquivalentOwnedCallback callback
    expect (OwnedCallbackReceiver.Equivalent.invoke 3 equivalent) == 43
    captured = receiver.captured 1
    expect (OwnedCallbackReceiver.Measure.invoke 1 captured) == 42
    continued = receiver.continued 2
    expect (OwnedCallbackReceiver.Measure.invoke 2 continued) == 44
    explicit = keepOwnedCallback bind receiver fun value
        return this.number + value
    end
    expect (OwnedCallbackReceiver.Measure.invoke 3 explicit) == 43
end

it "stores and clears class-owned callbacks in ordinary fields" fun
    receiver = new OwnedCallbackReceiver
    expect OwnedCallbackReceiver.Measure.isEmpty receiver.callback
    receiver.callback = keepOwnedCallback bind receiver calculate
    expect (OwnedCallbackReceiver.Measure.invoke 2 receiver.callback) == 42
    receiver.callback = OwnedCallbackReceiver.Measure.empty
    expect OwnedCallbackReceiver.Measure.isEmpty receiver.callback
end

it "declares receiver callbacks outside an open owning class" fun
    callback = keepExternalCallback bind (new ExternalCallbackReceiver) calculate
    expect (ExternalCallbackReceiver.Measure.invoke 2 callback) == 9
end
