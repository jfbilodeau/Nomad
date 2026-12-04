// Copyright (c) 2023-2026 Jean-François Bilodeau (@jfbilodeau).

BEGIN_ENTITY_FUNCTION(body.circle)
    [this, ENTITY_FUNCTION_NAME](VirtualMachine* interpreter) {
        const auto bodyType = static_cast<BodyType>(interpreter->getIntegerParameter(0));
        const auto radius = interpreter->getFloatParameter(1);

        BEGIN_ENTITY_BLOCK()

        entity->setCircleBody(bodyType, radius);

        END_ENTITY_BLOCK()
    }, {
        defParameter("bodyType", m_runtime->getTypeByName("body"), NomadParamDoc("Body type.")),
        defParameter("radius", m_runtime->getFloatType(), NomadParamDoc("Radius of the circle body.")),
    },
    m_runtime->getVoidType(),
    NomadDoc("Set the circle body of the entity.")
END_ENTITY_FUNCTION()

BEGIN_ENTITY_FUNCTION(body.none)
    [this, ENTITY_FUNCTION_NAME](VirtualMachine* /*interpreter*/) {
        BEGIN_ENTITY_BLOCK()

        entity->setNoBody();

        END_ENTITY_BLOCK()
    },
    {},
    m_runtime->getVoidType(),
    NomadDoc("Set no body on the entity.")
END_ENTITY_FUNCTION()

BEGIN_ENTITY_FUNCTION(body.rectangle)
    [this, ENTITY_FUNCTION_NAME](VirtualMachine* interpreter) {
        const auto bodyType = static_cast<BodyType>(interpreter->getIntegerParameter(0));
        const auto width = interpreter->getFloatParameter(1);
        const auto height = interpreter->getFloatParameter(2);

        BEGIN_ENTITY_BLOCK()

        entity->setRectangleBody(bodyType, width, height);

        END_ENTITY_BLOCK()
    }, {
        defParameter("bodyType", m_runtime->getTypeByName("body"), NomadParamDoc("Body type.")),
        defParameter("width", m_runtime->getFloatType(), NomadParamDoc("Width of the rectangle body.")),
        defParameter("height", m_runtime->getFloatType(), NomadParamDoc("Height of the rectangle body.")),
    },
    m_runtime->getVoidType(),
    NomadDoc("Set the rectangle body of the entity.")
END_ENTITY_FUNCTION()
