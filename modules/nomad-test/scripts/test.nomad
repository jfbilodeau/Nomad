## Test discovery, execution, assertions, and result reporting.
hub test
    delegate TestScript
    delegate TestCallback

    class TestInstance
        name = ""
        callback = test.TestCallback.empty
        expectationCount = 0
        failureCount = 0

        init name:string callback:test.TestCallback
            this.name = name
            this.callback = callback
        end
    end

    private instances = new List<test.TestInstance>
    private currentName = "<suite>"

    expectationCount = 0
    failureCount = 0
    passedCount = 0
    failedCount = 0

    prop count test.instances.count

    private fun recordExpectation condition:bool description:string file:string line:int
        test.expectationCount = test.expectationCount + 1
        if condition
            return
        end

        test.failureCount = test.failureCount + 1
        print $"{file}:{line}: FAIL {test.currentName}: {description}"
    end

    fun run
        return test.run "" ""
    end

    fun run module:string namePrefix:string
        for script in system.getFunctions test.TestScript
            if script.isScriptEntry && script.module == module
                if namePrefix == "" || (script.qualifiedName.startsWith namePrefix)
                    test.TestScript.invoke script
                end
            end
        end

        if test.instances.count == 0
            print "No tests registered."
            return 1
        end

        for instance in test.instances
            test.currentName = instance.name
            expectationsBefore = test.expectationCount
            failuresBefore = test.failureCount
            test.TestCallback.invoke instance.callback
            instance.expectationCount = test.expectationCount - expectationsBefore
            instance.failureCount = test.failureCount - failuresBefore

            if instance.failureCount == 0
                test.passedCount = test.passedCount + 1
                print $"PASS {instance.name}"
            else
                test.failedCount = test.failedCount + 1
                print $"FAIL {instance.name}"
            end
        end

        test.currentName = "<suite>"
        print $"Tests: {test.instances.count}; passed: {test.passedCount}; failed: {test.failedCount}; expectations: {test.expectationCount}; failed expectations: {test.failureCount}"
        if test.failureCount > 0
            return 1
        end

        return 0
    end
end

fun it name:string callback:test.TestCallback
    test.instances.append (new test.TestInstance name callback)
end

fun expect condition:bool file:filename line:linenumber
    test.recordExpectation condition "Expectation failed" file line
end

fun expect condition:bool description:string file:filename line:linenumber
    test.recordExpectation condition description file line
end
