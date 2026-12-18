## Mathematical functions and constants.
hub math
    const PI = 3.141592653589793
    const DOOM_PI = 3.141592657

    fun absolute value:float
        return +value
    end

    fun absolute value:int
        assert value != (-9223372036854775807 - 1)
        return +value
    end

    foreign fun arcCosine value:float return float
    foreign fun arcSine value:float return float
    foreign fun arcTangent value:float return float
    foreign fun atan2 y:float x:float return float
    foreign fun ceiling value:float return float
    fun clamp value:float minimum:float maximum:float
        assert !(minimum > maximum)
        if minimum != minimum
            return minimum
        end

        if maximum != maximum
            return maximum
        end

        if value < minimum
            return minimum
        end

        if value > maximum
            return maximum
        end

        return value
    end

    fun clamp value:int minimum:int maximum:int
        assert minimum <= maximum
        if value < minimum
            return minimum
        end

        if value > maximum
            return maximum
        end

        return value
    end

    foreign fun cosine angle:float return float
    foreign fun exponential value:float return float
    foreign fun floor value:float return float
    foreign fun hypotenuse x:float y:float return float
    foreign fun logarithm value:float return float
    foreign fun logarithm10 value:float return float
    foreign fun maximum first:float second:float return float
    fun maximum first:int second:int
        if first > second
            return first
        end

        return second
    end

    foreign fun minimum first:float second:float return float
    fun minimum first:int second:int
        if first < second
            return first
        end

        return second
    end

    foreign fun power base:float exponent:float return float
    foreign fun round value:float return float
    foreign fun sine angle:float return float
    foreign fun squareRoot value:float return float
    foreign fun tangent angle:float return float
    fun toDegrees radians:float
        return radians * (180.0 / math.PI)
    end

    fun toRadians degrees:float
        return degrees * (math.PI / 180.0)
    end

    foreign fun truncate value:float return float
end
