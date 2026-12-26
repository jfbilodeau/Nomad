// Copyright (c) 2024-2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/resource/Animation.hpp>

#include <nomad/collections/Array1dObject.hpp>

#include <nomad/game/Game.hpp>

#include <nomad/game/resource/ResourceManager.hpp>
#include <nomad/game/resource/Sprite.hpp>

#include <nomad/log/Logger.hpp>

#include <nomad/script/CompositeType.hpp>
#include <nomad/script/RuntimeValueGuard.hpp>

#include <algorithm>

namespace nomad {

namespace {

generated::game::Animation createAnimationDescriptor(
    Game& game,
    const NomadString& name,
    const NomadString& variant,
    const NomadString& direction,
    const std::vector<Sprite*>& frames
) {
    auto& machine = game.getVirtualMachine();
    const auto& elementType = generated::game::Sprite::bind(*game.getRuntime()).getType();
    const auto values = Array1dObjectRef::adopt(
        new Array1dObject(&elementType, static_cast<NomadInteger>(frames.size()))
    );
    for (auto index = NomadIndex{0}; index < frames.size(); ++index) {
        RuntimeValue value;
        if (frames[index] != nullptr) {
            const auto& descriptor = frames[index]->getDescriptor();
            const auto local = descriptor.toValue(machine);
            value.setObjectValue(local.getValue().getObjectValue());
        }

        values->setValue(static_cast<NomadInteger>(index), value);
    }

    return generated::game::Animation::create(machine, name, variant, direction, values);
}

} // namespace

///////////////////////////////////////////////////////////////////////////////
// Animation
Animation::Animation(
    Game& game,
    const NomadString& name,
    const NomadString& variant,
    const NomadString& direction,
    const std::vector<Sprite*>& frames
):
    m_game(game),
    m_descriptor(createAnimationDescriptor(game, name, variant, direction, frames))
{}

bool Animation::nameIs(const NomadString& name, const NomadString& variant, const NomadString& direction) const {
    auto descriptor = m_descriptor;

    return descriptor.invokeNameIs(m_game.getVirtualMachine(), name, variant, direction);
}

NomadString Animation::getName() const {
    return m_descriptor.getName(m_game.getVirtualMachine());
}

NomadString Animation::getVariant() const {
    return m_descriptor.getVariant(m_game.getVirtualMachine());
}

NomadString Animation::getDirection() const {
    return m_descriptor.getDirection(m_game.getVirtualMachine());
}

NomadIndex Animation::getFrameCount() const {
    return static_cast<NomadIndex>(m_descriptor.getFrameCount(m_game.getVirtualMachine()));
}

std::optional<Sprite> Animation::getFrame(const NomadIndex index) const {
    auto& machine = m_game.getVirtualMachine();
    const auto frames = m_descriptor.getFrames(machine);
    if (index >= frames->getCount()) {
        return std::nullopt;
    }

    RuntimeValue value;
    const RuntimeValueGuard guard(*frames->getElementType(), &value);
    frames->getValue(static_cast<NomadInteger>(index), value);
    if (value.getObjectValue() == nullptr) {
        return std::nullopt;
    }

    return Sprite(m_game, generated::game::Sprite(machine, value.getObjectValue()));
}

std::optional<Sprite> Animation::getLastFrame() const {
    const auto count = getFrameCount();

    return count == 0 ? std::nullopt : getFrame(count - 1);
}

const generated::game::Animation& Animation::getDescriptor() const {
    return m_descriptor;
}

///////////////////////////////////////////////////////////////////////////////
// AnimationManager


AnimationManager::AnimationManager(ResourceManager* resources):
    m_resources(resources)
{}

NomadId AnimationManager::registerAnimation(
    const NomadString& name,
    const NomadString& variant,
    const NomadString& direction,
    const std::vector<Sprite*>& frames
) {
    auto animation_id = toNomadId(m_animations.size());

    m_animations.emplace_back(
        std::make_unique<Animation>(
            *m_resources->getGame(),
            name,
            variant,
            direction,
            frames
        )
    );

    return animation_id;
}

const Animation* AnimationManager::getAnimation(
    const NomadString& name,
    const NomadString& variant,
    const NomadString& direction
) {
    auto it = std::ranges::find_if(
        m_animations,
        [&](const auto& animation) {
            return animation->nameIs(name, variant, direction);
        }
    );

    if (it != m_animations.end()) {
        return it->get();
    }

    // Animation does not exist. Attempt to create it.
    std::vector<Sprite*> frames;

    auto prefix = name + "." + variant + "." + direction + ".";

    m_resources->getSprites()->getSpritesByPrefix(prefix, frames);

    if (frames.empty()) {
        log::error("No frames found for animation prefix: " + prefix);

        return nullptr;
    }

    // Sort sprites by name.
    std::sort(frames.begin(), frames.end(), [](const Sprite* a, const Sprite* b) {
        return a->getName() < b->getName();
    });

    auto animation_id = registerAnimation(
        name,
        variant,
        direction,
        frames
    );

    return m_animations[animation_id].get();
}

void AnimationManager::clearAnimations() noexcept {
    m_animations.clear();
}

} // nomad
