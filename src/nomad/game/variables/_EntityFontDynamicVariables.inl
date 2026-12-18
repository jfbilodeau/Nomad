// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

m_runtime->registerDynamicVariable(
    VARIABLE_NAME_PREFIX ".text.font",
    [this](VirtualMachine* /*interpreter*/, const RuntimeValue& value) {
        BEGIN_ENTITY_BLOCK("Attempted to set font of null entity")

        entity->setFont(value.asObject<FontObject>());

        END_ENTITY_BLOCK
    },
    [this](VirtualMachine* /*interpreter*/, RuntimeValue& value) {
        BEGIN_SINGLE_ENTITY_BLOCK("Attempted to get font of null entity")

        auto* font = entity->getFont();
        addRef(font);
        value.setObjectValue(font);

        END_SINGLE_ENTITY_BLOCK(NOMAD_DEFAULT_INTEGER)
    },
    m_runtime->getTypeByName("Font"),
    NomadDoc("The font of the entity.")
);
