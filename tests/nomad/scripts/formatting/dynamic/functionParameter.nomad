private fun render value:int
    template = "Value: {value}"
    return $template
end

return render 42
