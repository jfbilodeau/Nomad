hub Test
    delegate TestScript
    delegate TestCallback

    class TestInstance
        name = ""
        callback = Test.TestCallback.empty
        expectationCount = 0
        failureCount = 0

        init name:string callback:Test.TestCallback
            this.name = name
            this.callback = callback
        end
    end

    private instances = new List<Test.TestInstance>
    private currentName = "<suite>"

    expectationCount = 0
    failureCount = 0
    passedCount = 0
    failedCount = 0

    prop count Test.instances.count

    private fun recordExpectation condition:bool description:string file:string line:int
        Test.expectationCount = Test.expectationCount + 1
        if condition
            return
        end

        Test.failureCount = Test.failureCount + 1
        print $"{file}:{line}: FAIL {Test.currentName}: {description}"
    end

    fun run
        for script in system.getFunctions Test.TestScript
            if script.isScriptEntry and script.module == ""
                Test.TestScript.invoke script
            end
        end

        if Test.instances.count == 0
            print "No tests registered."
            return 1
        end

        for instance in Test.instances
            Test.currentName = instance.name
            expectationsBefore = Test.expectationCount
            failuresBefore = Test.failureCount
            Test.TestCallback.invoke instance.callback
            instance.expectationCount = Test.expectationCount - expectationsBefore
            instance.failureCount = Test.failureCount - failuresBefore

            if instance.failureCount == 0
                Test.passedCount = Test.passedCount + 1
                print $"PASS {instance.name}"
            else
                Test.failedCount = Test.failedCount + 1
                print $"FAIL {instance.name}"
            end
        end

        Test.currentName = "<suite>"
        print $"Tests: {Test.instances.count}; passed: {Test.passedCount}; failed: {Test.failedCount}; expectations: {Test.expectationCount}; failed expectations: {Test.failureCount}"
        if Test.failureCount > 0
            return 1
        end

        return 0
    end
end

fun test name:string callback:Test.TestCallback
    Test.instances.append (new Test.TestInstance name callback)
end

fun expect condition:bool file:filename line:linenumber
    Test.recordExpectation condition "Expectation failed" file line
end

fun expect condition:bool description:string file:filename line:linenumber
    Test.recordExpectation condition description file line
end
