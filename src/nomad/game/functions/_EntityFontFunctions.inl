// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

BEGIN_ENTITY_FUNCTION(setText)
    [this, ENTITY_FUNCTION_NAME](VirtualMachine* interpreter) {
        auto* font = interpreter->getParameter(0).asObject<FontObject>();
        const auto& text = interpreter->getStringParameter(1)->getString();

        BEGIN_ENTITY_BLOCK()

        entity->setFont(font);
        entity->setText(text);

        END_ENTITY_BLOCK()
    }, {
        defParameter("font", m_runtime->getTypeByName("Font"), NomadParamDoc("Font to use")),
        defParameter("text", m_runtime->getStringType(), NomadParamDoc("Text to set")),
    },
    m_runtime->getVoidType(),
    NomadDoc("Set the font and text to display on an entity.")
END_ENTITY_FUNCTION()
