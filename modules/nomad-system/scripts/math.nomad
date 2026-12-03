# Declare the `math` hub
hub math
    const PI = 3.141592653589793
    const DOOM_PI = 3.141592657

    foreign fun absolute value:float return float
    foreign fun absolute value:int return int
    foreign fun arcCosine value:float return float
    foreign fun arcSine value:float return float
    foreign fun arcTangent value:float return float
    foreign fun atan2 y:float x:float return float
    foreign fun ceiling value:float return float
    foreign fun clamp value:float minimum:float maximum:float return float
    foreign fun clamp value:int minimum:int maximum:int return int
    foreign fun cosine angle:float return float
    foreign fun exponential value:float return float
    foreign fun floor value:float return float
    foreign fun hypotenuse x:float y:float return float
    foreign fun logarithm value:float return float
    foreign fun logarithm10 value:float return float
    foreign fun maximum first:float second:float return float
    foreign fun maximum first:int second:int return int
    foreign fun minimum first:float second:float return float
    foreign fun minimum first:int second:int return int
    foreign fun power base:float exponent:float return float
    foreign fun round value:float return float
    foreign fun sine angle:float return float
    foreign fun squareRoot value:float return float
    foreign fun tangent angle:float return float
    foreign fun toDegrees radians:float return float
    foreign fun toRadians degrees:float return float
    foreign fun truncate value:float return float
end
