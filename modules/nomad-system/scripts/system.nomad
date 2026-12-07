# Declare the `system` hub
open hub system
    foreign fun getFunctions signature:delegate<T> return T[]

    class DelegateSignature
        private init
        end

        foreign prop name:string
        foreign prop parameterCount:int
        foreign prop returnTypeName:string
    end
end
