hub foreignApi
    enum Mode
        Ready
        Finished
    end

    struct Data
        number = 0
        label = ""

        init number:int label:string
            this.number = number
            this.label = label
        end
    end

    struct Empty
    end

    delegate Measure value:int return int
    delegate Equivalent renamed:int return int
    delegate TextTransform value:string return string
    delegate DataTransform value:foreignApi.Data return foreignApi.Data
    delegate EmptyTransform value:foreignApi.Empty return foreignApi.Empty
    delegate Action
    delegate HigherOrder operation:foreignApi.Measure return foreignApi.Measure
    delegate Recursive next:foreignApi.Recursive return foreignApi.Recursive

    class Child
        label = ""

        init label:string
            this.label = label
        end
    end

    class Configuration
        value = 5
    end

    class ArrayHolder
        init
        end

        init values:foreignApi.Child[]
            this.values = values
        end

        prop items this.values
        set this.values = value

        fun echo values:Array1<foreignApi.Child>
            return values
        end
    end

    struct ArrayState
        init
        end

        init values:foreignApi.Child[]
            this.values = values
        end
    end

    delegate ArrayTransform values:foreignApi.Child[] return foreignApi.Child[]

    class DelegateHolder
        init operation:foreignApi.Measure
            this.operation = operation
        end

        prop callback this.operation
        set this.operation = value
    end

    class Counter
        private foreign init initial:int

        foreign prop value:int
        private set

        foreign prop [index:int]:string

        foreign fun advance amount:int return int
        foreign fun append suffix:string return string
        foreign fun apply value:int operation:foreignApi.Measure return int
        private foreign fun reset amount:int

        fun make initial:int
            return new foreignApi.Counter initial
        end

        fun replace amount:int
            this.value = amount
        end

        fun clear amount:int
            this.reset amount
        end

        prop doubled this.value * 2
    end

    foreign fun echo value:int return int
    foreign fun echo value:string return string
    foreign fun echoMode value:foreignApi.Mode return foreignApi.Mode
    foreign fun echoData value:foreignApi.Data tail:int return foreignApi.Data
    foreign fun echoChild value:foreignApi.Child return foreignApi.Child
    foreign fun echoConfiguration value:foreignApi.Configuration return foreignApi.Configuration
    foreign fun echoDelegate operation:foreignApi.Measure return foreignApi.Measure
    foreign fun echoTextDelegate operation:foreignApi.TextTransform return foreignApi.TextTransform
    foreign fun echoDataDelegate operation:foreignApi.DataTransform return foreignApi.DataTransform
    foreign fun echoEmptyDelegate operation:foreignApi.EmptyTransform return foreignApi.EmptyTransform
    foreign fun echoAction operation:foreignApi.Action return foreignApi.Action
    foreign fun echoHigherOrder operation:foreignApi.HigherOrder return foreignApi.HigherOrder
    foreign fun echoChildren values:foreignApi.Child[] tail:int return foreignApi.Child[]
    foreign fun echoStrings values:string[] tail:int return string[]
    foreign fun echoIntegers values:int[] return int[]
    foreign prop children:foreignApi.Child[]

    sharedChildren = new foreignApi.Child[0]

    fun keepArray operation:foreignApi.ArrayTransform
        return operation
    end

    fun makeArrayTransform
        return foreignApi.keepArray fun values
            return values
        end
    end

    foreign prop current:int
    private set

    foreign prop snapshot:foreignApi.Data

    fun replaceCurrent amount:int
        foreignApi.current = amount
    end

    fun keep operation:foreignApi.Measure
        return operation
    end

    fun keepText operation:foreignApi.TextTransform
        return operation
    end

    fun keepData operation:foreignApi.DataTransform
        return operation
    end

    fun keepEmpty operation:foreignApi.EmptyTransform
        return operation
    end

    fun keepAction operation:foreignApi.Action
        return operation
    end

    fun keepHigherOrder operation:foreignApi.HigherOrder
        return operation
    end

    fun makeMeasure offset:int
        return foreignApi.keep fun value
            return offset + value
        end
    end

    fun makeText prefix:string
        return foreignApi.keepText fun value
            if value.length == 0
                return prefix
            end

            return value
        end
    end

    fun makeData offset:int
        return foreignApi.keepData fun value
            value.number = value.number + offset
            return value
        end
    end

    fun makeEmpty
        return foreignApi.keepEmpty fun value
            return value
        end
    end

    fun makeAction counter:foreignApi.Child
        return foreignApi.keepAction fun
            counter.label = "invoked"
        end
    end

    fun makeHigherOrder
        return foreignApi.keepHigherOrder fun operation
            return operation
        end
    end
end
