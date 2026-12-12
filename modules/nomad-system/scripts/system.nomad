# Declare the `system` hub
open hub system
    foreign prop objectCount:int

    foreign fun getFunctions signature:delegate<T> return T[]

    class DelegateSignature
        private init
        end

        foreign prop name:string
        foreign prop parameterCount:int
        foreign prop returnTypeName:string
    end

    class Closure
        private init
        end

        foreign prop name:string
        foreign prop qualifiedName:string
        foreign prop module:string
        foreign prop fileName:string
        foreign prop sourcePath:string
        foreign prop isScriptEntry:bool
    end
end
