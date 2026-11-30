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

    class Child
        label = ""

        init label:string
            this.label = label
        end
    end

    class Configuration
        value = 5
    end

    class Counter
        private foreign init initial:int

        foreign prop value:int
        private set

        foreign fun advance amount:int return int
        foreign fun append suffix:string return string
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

    foreign prop current:int
    private set

    foreign prop snapshot:foreignApi.Data

    fun replaceCurrent amount:int
        foreignApi.current = amount
    end
end
