hub adapters
    enum Mode
        Ready
        Finished
    end

    struct Data
        value = 0
        label = ""

        init
        end

        init number:int text:string
            this.value = number
            this.label = text
        end

        prop doubled this.value * 2
        private set this.value = value / 2

        fun add amount:int
            this.value = this.value + amount
            return this.value
        end
    end

    struct Empty
        prop answer 42
    end

    class Child
        label = ""

        init text:string
            this.label = text
        end

        fun append suffix:string
            this.label = $"{this.label}{suffix}"
            return this.label
        end
    end

    class Configuration
        value = 5
    end

    delegate Inspect value:int return int

    struct Bundle
        private hidden = "retained"
        private count = 7
        data = new adapters.Data 3 "nested"
        child = new adapters.Child "child"

        init operation:adapters.Inspect
            this.operation = operation
        end

        prop next
            this.count = this.count + 1
            return this.count
        end

        fun produceChild
            return this.child
        end

        fun inspect value:int
            return adapters.Inspect.invoke value this.operation
        end
    end

    class Owner
        message Measure value:int return int

        private _v = new adapters.Data
        private hidden = 10
        data = new adapters.Data
        child = new adapters.Child "initial"
        active = true
        mode = adapters.Mode.Ready
        configuration = new adapters.Configuration

        init number:int
            this.data.value = number
        end

        private init
        end

        fun setVel x:int y:int
            this._v.value = x + y
        end

        fun setVel other:adapters.Data
            this._v = other
        end

        prop vel this._v
        private set this._v = value

        prop childReference this.child
        prop position this.data
        set this.data = value
        prop settings this.configuration
        set this.configuration = value

        private prop secret this.hidden

        fun add amount:int
            return this.data.add amount
        end

        fun add suffix:string
            return this.child.append suffix
        end

        fun takeChild other:adapters.Child
            this.child = other
            return this.child
        end

        fun takeData other:adapters.Data
            this.data = other
            return this.data
        end

        fun takeConfiguration other:adapters.Configuration
            this.configuration = other
            return this.configuration
        end

        fun makeEmpty
            return new adapters.Empty
        end

        private fun internal
            return this.hidden
        end
    end

    count = 2
    text = "initial"
    owner = new adapters.Owner 2
    const INITIAL = 4
    private const HIDDEN = 20

    prop doubled adapters.count * 2
    set adapters.count = value / 2

    prop readOnly adapters.count
    private set adapters.count = value

    prop data new adapters.Data adapters.count "hub"
    set adapters.count = value.value

    fun add amount:int
        adapters.count = adapters.count + amount
        return adapters.count
    end

    fun append suffix:string
        adapters.text = $"{adapters.text}{suffix}"
        return adapters.text
    end

    fun acceptOwner value:adapters.Owner
        return value
    end

    fun acceptConfiguration value:adapters.Configuration
        return value
    end

    fun acceptData value:adapters.Data
        return value
    end

    fun echoMode value:adapters.Mode
        return value
    end

    fun makeBundle
        return new adapters.Bundle fun value
            return value + 7
        end

        fun makeOwnerMeasure offset:int
            return adapters.keepOwnerMeasure fun value
                return this.data.value + value + offset
            end
        end

        fun makeOwnerMethod
            return adapters.keepOwnerMeasure adapters.Owner.add
        end

        private fun keepOwnerMeasure operation:adapters.Owner.Measure
            return operation
        end
    end
end

hub adapters.nested
    label = "nested"

    fun echo text:string
        return $"{adapters.nested.label}{text}"
    end
end
