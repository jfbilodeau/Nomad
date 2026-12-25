// Copyright (c) 2026 Jean-Francois Bilodeau (@jfbilodeau).

#include <nomad/game/GameBindings.hpp>

#include <nomad/game/Entity.hpp>
#include <nomad/game/EntityObject.hpp>
#include <nomad/game/Game.hpp>

#include <nomad/game/resource/FontObject.hpp>
#include <nomad/game/resource/Sprite.hpp>

#include <nomad/script/ClassType.hpp>
#include <nomad/script/Property.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <utility>

namespace nomad {

void bindGameEntityMembers(Runtime& runtime) {
    const auto* type = runtime.getTypeByName("Entity");
    const auto* classType = type != nullptr ? type->asClassType() : nullptr;
    if (classType == nullptr) {
        throw GameException("Entity bindings require the script-declared Entity class");
    }

    const auto bindProperty = [&runtime, classType](
        const NomadStringView name,
        NativeFunctionFn getter,
        NativeFunctionFn setter = {}
    ) {
        const auto* property = classType->getProperty(name);
        if (property == nullptr) {
            throw GameException("Entity bindings require script-declared property '" + NomadString(name) + "'");
        }

        runtime.bindNativeMethod(property->getGetterCallableId(), std::move(getter));
        if (setter) {
            runtime.bindNativeMethod(property->getSetterCallableId(), std::move(setter));
        }
    };

    bindProperty("layer", [](VirtualMachine* machine) {
        machine->setIntegerResult(machine->getThisAs<EntityObject>()->getEntity().getLayer());
    }, [](VirtualMachine* machine) {
        machine->getThisAs<EntityObject>()->getEntity().setLayer(machine->getIntegerParameter(0));
    });
    bindProperty("spriteName", [](VirtualMachine* machine) {
        machine->setStringResult(machine->getThisAs<EntityObject>()->getEntity().getSpriteName());
    }, [](VirtualMachine* machine) {
        machine->getThisAs<EntityObject>()->getEntity().setSpriteName(machine->getStringParameter(0)->getString());
    });
    bindProperty("spriteWidth", [](VirtualMachine* machine) {
        const auto* sprite = machine->getThisAs<EntityObject>()->getEntity().getSprite();
        if (sprite == nullptr) {
            log::warning("Attempted to read width of null sprite");
        }

        machine->setIntegerResult(sprite != nullptr ? sprite->getWidth() : 0);
    });
    bindProperty("spriteHeight", [](VirtualMachine* machine) {
        const auto* sprite = machine->getThisAs<EntityObject>()->getEntity().getSprite();
        if (sprite == nullptr) {
            log::warning("Attempted to read height of null sprite");
        }

        machine->setIntegerResult(sprite != nullptr ? sprite->getHeight() : 0);
    });
    bindProperty("text", [](VirtualMachine* machine) {
        machine->setStringResult(machine->getThisAs<EntityObject>()->getEntity().getText());
    }, [](VirtualMachine* machine) {
        machine->getThisAs<EntityObject>()->getEntity().setText(machine->getStringParameter(0)->getString());
    });
    bindProperty("textAlignment", [](VirtualMachine* machine) {
        machine->setIntegerResult(static_cast<NomadInteger>(
            machine->getThisAs<EntityObject>()->getEntity().getTextAlignment()
        ));
    }, [](VirtualMachine* machine) {
        machine->getThisAs<EntityObject>()->getEntity().setTextAlignment(
            static_cast<Alignment>(machine->getIntegerParameter(0))
        );
    });
    bindProperty("textColor", [](VirtualMachine* machine) {
        machine->setIntegerResult(machine->getThisAs<EntityObject>()->getEntity().getTextColor().rgba);
    }, [](VirtualMachine* machine) {
        machine->getThisAs<EntityObject>()->getEntity().setTextColor(
            Color{Rgba{machine->getIntegerParameter(0)}}
        );
    });
    bindProperty("textFont", [](VirtualMachine* machine) {
        auto* font = machine->getThisAs<EntityObject>()->getEntity().getFont();
        addRef(font);
        machine->getResult().setObjectValue(font);
    }, [](VirtualMachine* machine) {
        machine->getThisAs<EntityObject>()->getEntity().setFont(machine->getParameter(0).asObject<FontObject>());
    });
    bindProperty("textWidth", [](VirtualMachine* machine) {
        machine->setFloatResult(machine->getThisAs<EntityObject>()->getEntity().getTextWidth());
    }, [](VirtualMachine* machine) {
        machine->getThisAs<EntityObject>()->getEntity().setTextWidth(machine->getFloatParameter(0));
    });
    bindProperty("textHeight", [](VirtualMachine* machine) {
        machine->setFloatResult(machine->getThisAs<EntityObject>()->getEntity().getTextHeight());
    }, [](VirtualMachine* machine) {
        machine->getThisAs<EntityObject>()->getEntity().setTextHeight(machine->getFloatParameter(0));
    });
    bindProperty("textLineSpacing", [](VirtualMachine* machine) {
        machine->setFloatResult(machine->getThisAs<EntityObject>()->getEntity().getTextLineSpacing());
    }, [](VirtualMachine* machine) {
        machine->getThisAs<EntityObject>()->getEntity().setTextLineSpacing(machine->getFloatParameter(0));
    });
    bindProperty("textX", [](VirtualMachine* machine) {
        machine->setFloatResult(machine->getThisAs<EntityObject>()->getEntity().getTextX());
    }, [](VirtualMachine* machine) {
        machine->getThisAs<EntityObject>()->getEntity().setTextX(machine->getFloatParameter(0));
    });
    bindProperty("textY", [](VirtualMachine* machine) {
        machine->setFloatResult(machine->getThisAs<EntityObject>()->getEntity().getTextY());
    }, [](VirtualMachine* machine) {
        machine->getThisAs<EntityObject>()->getEntity().setTextY(machine->getFloatParameter(0));
    });
}

} // namespace nomad
