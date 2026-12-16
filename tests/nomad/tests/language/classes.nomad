struct TemporaryFieldPoint
    number = 4
end

class TemporaryFieldBox
    point = new TemporaryFieldPoint
end

private fun makeTemporaryFieldBox
    return new TemporaryFieldBox
end

it "reads struct fields through temporary class receivers and copies" fun
    expect (new TemporaryFieldBox).point.number == 4
    expect (makeTemporaryFieldBox).point.number == 4
    copy = (new TemporaryFieldBox).point
    expect copy.number == 4
end

delegate CallbackStep value:int return int

struct CallbackPoint
    value = 41
end

class CoordinatesFirstClass
    fun apply first:int second:int operation:CallbackStep
        return CallbackStep.invoke (first + second) operation
    end

    fun apply point:CallbackPoint operation:CallbackStep
        return CallbackStep.invoke point.value operation
    end
end

class PointFirstClass
    fun apply point:CallbackPoint operation:CallbackStep
        return CallbackStep.invoke point.value operation
    end

    fun apply first:int second:int operation:CallbackStep
        return CallbackStep.invoke (first + second) operation
    end
end

struct CoordinatesFirstStruct
    fun apply first:int second:int operation:CallbackStep
        return CallbackStep.invoke (first + second) operation
    end

    fun apply point:CallbackPoint operation:CallbackStep
        return CallbackStep.invoke point.value operation
    end
end

struct PointFirstStruct
    fun apply point:CallbackPoint operation:CallbackStep
        return CallbackStep.invoke point.value operation
    end

    fun apply first:int second:int operation:CallbackStep
        return CallbackStep.invoke (first + second) operation
    end
end

fun incrementCallbackValue value:int
    return value + 1
end

fun retainCallbackStep operation:CallbackStep
    return operation
end

it "binds callbacks when class coordinate overloads precede point overloads" fun
    expect callbackOrders.classCoordinatesFirst == 47
end

it "binds callbacks when class point overloads precede coordinate overloads" fun
    expect callbackOrders.classPointFirst == 47
end

it "binds callbacks when struct coordinate overloads precede point overloads" fun
    expect callbackOrders.structCoordinatesFirst == 47
end

it "binds callbacks when struct point overloads precede coordinate overloads" fun
    expect callbackOrders.structPointFirst == 47
end

delegate DeferredNotice
delegate DeferredOperation input:int notice:DeferredNotice return int

class DeferredCallbackReceiver
    fun apply value:int operation:DeferredOperation
        return DeferredOperation.invoke value DeferredNotice.empty operation
    end

    fun apply first:int second:int operation:DeferredOperation
        return DeferredOperation.invoke (first + second) DeferredNotice.empty operation
    end
end

it "excludes captured values from trailing callback parameter ordering" fun
    offset = 1
    receiver = new DeferredCallbackReceiver
    result = receiver.apply 20 fun input notice
        return input + offset
    end

    expect result == 21
end

class NestedCallbackReceiver
    fun calculateWithStep first:int second:int operation:CallbackStep
        return CallbackStep.invoke (first + second) operation
    end
end

private fun nestedCallbackTotal first:int second:int
    return first + second
end

it "preserves nested value calls at callback argument boundaries" fun
    receiver = new NestedCallbackReceiver
    expect (receiver.calculateWithStep incrementCallbackValue 20 20 incrementCallbackValue) == 42
    expect (nestedCallbackTotal receiver.calculateWithStep 40 1 incrementCallbackValue 0) == 42
end

class PresentContents
    number = 0

    fun bump
        this.number = this.number + 1
    end
end

struct PresentPoint
    number = 0

    fun bump
        this.number = this.number + 1
    end
end

class PresentOwner
    present id = 0
    present contents = new PresentContents
    present point = new PresentPoint

    init id:int
        this.id = id
    end

    fun assignId other:PresentOwner id:int
        other.id = id
    end

    fun updateFromCallback id:int
        operation = retainCallbackStep fun value
            this.id = value
            return this.id
        end

        return CallbackStep.invoke id operation
    end
end

struct PresentRecord
    present id = 0
    present point = new PresentPoint

    init id:int
        this.id = id
    end

    fun withId other:PresentRecord id:int
        other.id = id
        return other
    end
end

it "assigns present fields inside their declaring types" fun
    owner = new PresentOwner 3
    other = new PresentOwner 5
    owner.assignId other 7
    expect owner.id == 3
    expect other.id == 7
    expect (owner.updateFromCallback 11) == 11
    expect owner.id == 11

    record = new PresentRecord 13
    updated = record.withId record 17
    expect record.id == 13
    expect updated.id == 17
end

it "allows shallow mutation through present fields without replacing them" fun
    owner = new PresentOwner 1
    owner.contents.bump
    owner.point.bump
    expect owner.contents.number == 1
    expect owner.point.number == 1

    owner.point.number = 9
    copiedPoint = owner.point
    copiedPoint.bump
    expect owner.point.number == 9
    expect copiedPoint.number == 10

    copiedContents = owner.contents
    copiedContents.bump
    expect owner.contents.number == 2

    record = new PresentRecord 2
    record.point.bump
    expect record.point.number == 1
end
