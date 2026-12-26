## Runtime information, function discovery, and orderly application shutdown.
open hub system
    ## The invalid engine ID sentinel (-1).
    const INVALID_ID = -1

    ## Number of live Nomad objects across all runtimes and host-owned references.
    foreign prop objectCount:int

    ## Finds script functions compatible with the supplied signature.
    ## ---
    ## - signature: Delegate signature selector used to match functions.
    ##
    ## An array of callable closures with the selected signature.
    foreign fun getFunctions signature:delegate<T> return T[]

    ## Read-only metadata describing a delegate signature, not an executable callback.
    class DelegateSignature
        private init
        end

        ## Qualified name of the declared signature.
        foreign prop name:string

        ## Number of declared parameters.
        foreign prop parameterCount:int

        ## Source name of the return type.
        foreign prop returnTypeName:string
    end

    ## A script function and its captured values, with read-only source metadata.
    class Closure
        private init
        end

        ## Unqualified function name.
        foreign prop name:string

        ## Qualified function name.
        foreign prop qualifiedName:string

        ## Module that owns the function.
        foreign prop module:string

        ## Basename of the function's source file.
        foreign prop fileName:string

        ## Source path relative to the function's source root.
        foreign prop sourcePath:string

        ## Whether the function is a source-file entry point.
        foreign prop isScriptEntry:bool
    end
end
