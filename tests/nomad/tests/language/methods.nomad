class ForeignFieldFixture
    foreign = 3

    fun read
        return this.foreign + 4
    end
end

class ForeignMethodFixture
    fun foreign value:int
        return value + 4
    end
end

private fun readForeignParameter foreign:int
    return foreign + 4
end

it "keeps contextual foreign and former native spellings available as identifiers" fun
    foreign = 3
    foreign = foreign + 4
    expect foreign == 7
    holder = new ForeignFieldFixture
    expect holder.read == 7
    expect (ForeignMethodFixture.foreign 3) == 7
    expect foreignFunction == 7
    expect (readForeignParameter 3) == 7
    native = 3
    native = native + 4
    expect native == 7
end

class InferredReceiverCalculator
    base = 7

    fun offset
        return 2
    end

    fun ready
        return true
    end

    fun read
        if InferredReceiverCalculator.ready
            return (InferredReceiverCalculator.offset) + this.base
        end

        return 0
    end

    fun render pattern:string
        if InferredReceiverCalculator.ready
            return $(pattern)
        end

        return ""
    end
end

it "infers receivers independently of preceding static calls" fun
    owner = new InferredReceiverCalculator
    expect (owner.render "{this.base}") == "7"
    expect owner.read == 9
end

class StaticFactorialCalculator
    fun factorial value:int
        if value <= 1
            return 1
        end

        return value * (StaticFactorialCalculator.factorial (value - 1))
    end
end

it "infers return types for recursive auto-static methods" fun
    expect (StaticFactorialCalculator.factorial 5) == 120
end

class ClassShortcutMeasure
    private stored = 1

    fun change amount:int
        this.stored = amount - 1
    end

    prop width this.stored + 1
    # Comments and blank lines do not detach a shortcut setter.

    set this.change value
    private prop secret this.stored
    set this.stored = value
    prop doubled this.width * 2
    prop protectedWidth this.stored + 1
    private set this.stored = value - 1

    fun reset
        this.protectedWidth = 4
        this.secret = 3
    end
end

struct StructShortcutMeasure
    private stored = 1

    fun change amount:int
        this.stored = amount - 1
    end

    prop width this.stored + 1
    # Comments and blank lines do not detach a shortcut setter.

    set this.change value
    private prop secret this.stored
    set this.stored = value
    prop doubled this.width * 2
    prop protectedWidth this.stored + 1
    private set this.stored = value - 1

    fun reset
        this.protectedWidth = 4
        this.secret = 3
    end
end

it "uses expressions statements and explicit receivers in class shortcut properties" fun
    owner = new ClassShortcutMeasure
    owner.width = 8
    expect owner.doubled == 16
    owner.reset
    expect owner.width == 4
end

it "uses expressions statements and explicit receivers in struct shortcut properties" fun
    owner = new StructShortcutMeasure
    owner.width = 8
    expect owner.doubled == 16
    owner.reset
    expect owner.width == 4
end

class PrivateClassCounter
    private stored = 1

    init start:int
        this.stored = start
    end

    private prop internalWidth
        return this.stored + 1
    set
        this.stored = value - 1
    end

    prop width
        return this.internalWidth
    private set # Owner-only write.
        this.internalWidth = value
    end

    private fun advance
        this.width = this.width + 1
    end

    fun update other:PrivateClassCounter
        other.stored = 3
        this.width = 8
        this.advance
        return other.internalWidth + this.width
    end
end

struct PrivateStructCounter
    private stored = 1

    init start:int
        this.stored = start
    end

    private prop internalWidth
        return this.stored + 1
    set
        this.stored = value - 1
    end

    prop width
        return this.internalWidth
    private set # Owner-only write.
        this.internalWidth = value
    end

    private fun advance
        this.width = this.width + 1
    end

    fun update other:PrivateStructCounter
        other.stored = 3
        this.width = 8
        this.advance
        return other.internalWidth + this.width
    end
end

it "grants class members private access to other instances of their declaring type" fun
    counter = new PrivateClassCounter 1
    other = new PrivateClassCounter 1
    expect counter.width == 2
    expect (counter.update other) == 13
    expect other.width == 4
    expect counter.width == 9
end

it "grants struct members private access while preserving copied arguments" fun
    counter = new PrivateStructCounter 1
    other = new PrivateStructCounter 1
    expect counter.width == 2
    expect (counter.update other) == 13
    expect other.width == 2
    expect counter.width == 9
end

struct PrivateSetterPoint
    x = 1

    fun move
        this.x = 9
    end
end

class ClassPrivateSnapshotOwner
    private stored = new PrivateSetterPoint

    prop position
        return this.stored
    private set
        this.stored = value
    end
end

struct StructPrivateSnapshotOwner
    private stored = new PrivateSetterPoint

    prop position
        return this.stored
    private set
        this.stored = value
    end
end

it "allows edits to public struct snapshots returned by class properties with private setters" fun
    owner = new ClassPrivateSnapshotOwner
    owner.position.x = 7
    owner.position.move
    expect owner.position.x == 1
end

it "allows edits to public struct snapshots returned by struct properties with private setters" fun
    owner = new StructPrivateSnapshotOwner
    owner.position.x = 7
    owner.position.move
    expect owner.position.x == 1
end

private class PropertySecret
    value = 7
end

private struct PropertyPrivateState
    child = new PropertySecret

    fun read value:PropertySecret
        return value.value
    end

    prop item
        return this.child
    end
end

class PrivateBackingOwner
    private state = new PropertyPrivateState

    private fun read value:PropertySecret
        return value.value
    end

    private prop item
        return this.state.item
    end

    fun read
        return this.item.value
    end
end

it "uses private types in private backing members and private-owner APIs" fun
    expect (new PrivateBackingOwner).read == 7
end

struct ForwardPropertyMeasure
    stored = 0.0

    prop width
        return this.height + (forwardPropertyOffset)
    set
        this.stored = value - (forwardPropertyOffset)
    end

    prop height
        return this.stored
    end
end

private fun forwardPropertyOffset
    return 1.5
end

it "infers property types through forward getters and function calls" fun
    measure = new ForwardPropertyMeasure
    measure.width = 4.5
    expect measure.height == 3.0
    expect measure.width == 4.5
end

struct EmptyPropertyValue
    prop ready
        return true
    end
end

struct TemporaryPropertyCounter
    stored = 1

    prop copy
        return this
    end

    prop width
        return this.stored
    set
        this.stored = value
    end
end

private fun changePropertyCopy value:TemporaryPropertyCounter
    value.width = 20
end

it "uses ordinary value receivers for properties on empty temporary and copied structs" fun
    expect (new EmptyPropertyValue).ready
    counter = new TemporaryPropertyCounter
    changePropertyCopy counter
    expect counter.width == 1
    copy = counter.copy
    copy.width = 5
    counter.copy.width = 7
    expect counter.width == 1
    expect (new TemporaryPropertyCounter).width == 1
    (new TemporaryPropertyCounter).width = 8
    expect counter.width == 1
end

class ForwardMethodCalculator
    fun first
        return this.second
    end

    fun second
        return 42
    end

    fun factorial value:int
        if value <= 1
            return 1
        end

        return value * (this.factorial (value - 1))
    end
end

it "returns values through forward and recursive method calls" fun
    owner = new ForwardMethodCalculator
    expect owner.first == 42
    expect (owner.factorial 5) == 120
end
