# Declare the `system` hub
open hub system
    class DelegateSignature
        private init
        end

        foreign prop name:string
        foreign prop parameterCount:int
        foreign prop returnTypeName:string
    end
end
