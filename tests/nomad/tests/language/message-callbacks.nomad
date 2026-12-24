delegate EventNestedClosure value:int return int

class EventCallbackReceiver
    message Measure value:int return int
    message Equivalent value:int return int
    private message OnCreate
    number = 40
    callback:EventCallbackReceiver.Measure
    private created:EventCallbackReceiver.OnCreate

    fun calculate value:int
        return this.number + value
    end

    fun register handler:EventCallbackReceiver.Measure
        this.callback = handler
    end

    fun triggerOn target:EventCallbackReceiver value:int
        return this.callback.invoke target value
    end

    fun continued offset:int
        return keepEventCallback then value
        return this.number + value + offset
    end

    fun capturedCreator
        creator = this
        return keepEventCallback fun value
            return this.number + creator.number + value
        end
    end

    fun initialize
        this.created = this.keepCreateCallback fun
            this.number = 50
        end
        this.created.invoke this
    end

    private fun keepCreateCallback callback:EventCallbackReceiver.OnCreate
        return callback
    end
end

struct EventDefaultValues
    count:int
    label:string
    enabled:bool
end

class EventDefaultHolder
    values:EventDefaultValues
end

struct EventPayload
    number = 2
    label = "source"
end

struct EventEmptyPayload
end

hub eventValueProbe
    emptyCalls = 0
end

class EventValueReceiver
    message Transform payload:EventPayload return EventPayload
    message Empty payload:EventEmptyPayload return EventEmptyPayload
    number = 40

    fun transform payload:EventPayload
        payload.number = payload.number + this.number
        payload.label = $"target {this.number}"
        return payload
    end

    fun empty payload:EventEmptyPayload
        eventValueProbe.emptyCalls = eventValueProbe.emptyCalls + 1
        return payload
    end
end

class EventCallbackRouter
    message Route callback:EventCallbackReceiver.Measure return int

    fun forward callback:EventCallbackReceiver.Measure
        return callback.invoke (new EventCallbackReceiver) 2
    end

    fun create
        operation = keepRouterEvent EventCallbackRouter.forward
        return operation.invoke (new EventCallbackRouter) fun value
            return this.number + value
        end
    end

    fun createNamed
        operation = keepRouterEvent EventCallbackRouter.forward
        return operation.invoke (new EventCallbackRouter) EventCallbackReceiver.calculate
    end
end

private fun keepRouterEvent callback:EventCallbackRouter.Route
    return callback
end

private fun keepEventTransform callback:EventValueReceiver.Transform
    return callback
end

private fun keepEmptyEvent callback:EventValueReceiver.Empty
    return callback
end

private fun keepEventCallback callback:EventCallbackReceiver.Measure
    return callback
end

private fun equivalentEventCallback callback:EventCallbackReceiver.Equivalent
    return callback
end

private fun keepEventClosure callback:EventNestedClosure
    return callback
end

it "invokes the same message method on different selected instances" fun
    first = new EventCallbackReceiver
    second = new EventCallbackReceiver
    second.number = 50
    first.register EventCallbackReceiver.calculate
    expect (first.callback.invoke first 2) == 42
    expect (first.triggerOn second 2) == 52
    equivalent = equivalentEventCallback first.callback
    expect (equivalent.invoke second 3) == 53
end

it "captures message data while taking this from invocation" fun
    selected = new EventCallbackReceiver
    offset = 2
    callback = keepEventCallback fun value
        nested = keepEventClosure fun amount
            return this.number + amount + offset
        end
        return EventNestedClosure.invoke value nested
    end
    offset = 100
    expect (callback.invoke selected 1) == 43
    selected.number = 50
    expect (callback.invoke selected 2) == 54
    continued = EventCallbackReceiver.continued 2
    expect (continued.invoke selected 3) == 55
    creator = new EventCallbackReceiver
    retained = creator.capturedCreator
    creator = new EventCallbackReceiver
    creator.number = 100
    expect (retained.invoke selected 2) == 92
end

it "stores defaults clears message fields and invokes private zero-argument messages" fun
    receiver = new EventCallbackReceiver
    expect EventCallbackReceiver.Measure.isEmpty receiver.callback
    receiver.callback = keepEventCallback EventCallbackReceiver.calculate
    expect (receiver.callback.invoke receiver 2) == 42
    receiver.callback = EventCallbackReceiver.Measure.empty
    expect EventCallbackReceiver.Measure.isEmpty receiver.callback
    receiver.initialize
    expect receiver.number == 50
end

it "default-initializes typed stored fields through their ordinary value types" fun
    holder = new EventDefaultHolder
    expect holder.values.count == 0
    expect holder.values.label == ""
    expect holder.values.enabled == false
    holder.values.count = 42
    copied = holder.values
    expect copied.count == 42
end

it "passes complete and empty struct values through message invocation" fun
    receiver = new EventValueReceiver
    payload = new EventPayload
    operation = keepEventTransform EventValueReceiver.transform
    result = operation.invoke receiver payload
    expect result.number == 42
    expect result.label == "target 40"
    expect payload.number == 2
    expect payload.label == "source"
    empty = keepEmptyEvent EventValueReceiver.empty
    callsBefore = eventValueProbe.emptyCalls
    returned = empty.invoke receiver (new EventEmptyPayload)
    expect eventValueProbe.emptyCalls == callsBefore + 1
end

it "infers nested message receivers without binding the enclosing method" fun
    expect (EventCallbackRouter.create) == 42
    expect (EventCallbackRouter.createNamed) == 42
end

delegate DeferredReceiverAction

class DeferredReceiverAssignment
    number = 40

    fun consume first:int second:int callback:DeferredReceiverAction
        DeferredReceiverAction.invoke callback
    end

    fun consume value:int callback:DeferredReceiverAction
        DeferredReceiverAction.invoke callback
    end

    fun update
        this.consume 1 fun
            this.number = this.number + 2
        end
    end
end

it "preserves lexical this assignments while an overloaded callback signature is pending" fun
    receiver = new DeferredReceiverAssignment
    receiver.update
    expect receiver.number == 42
end

it "keeps message and event usable as ordinary identifiers outside class declarations" fun
    message = 20
    event = 22
    expect message + event == 42
end
