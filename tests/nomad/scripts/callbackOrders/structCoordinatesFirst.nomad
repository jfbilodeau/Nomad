receiver = new CoordinatesFirstStruct
point = new CallbackPoint
expect (receiver.apply point incrementCallbackValue) == 42
expect (receiver.apply 20 21 incrementCallbackValue) == 42
first = receiver.apply point fun number
    return number + 3
end

expect first == 44
second = receiver.apply 20 21 fun number
    return number + 4
end

expect second == 45
offset = 5
saved = retainCallbackStep fun number
    return number + offset
end

expect (receiver.apply point saved) == 46
return receiver.apply point then number
    return number + 6
