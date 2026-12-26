// Copyright (c) 2026 Jean-Francois Bilodeau (@jfbilodeau).

#include <nomad/game/GameModuleBindings.hpp>

#include <nomad/game/Game.hpp>
#include <nomad/game/PhysicsBody.hpp>
#include <nomad/game/PhysicsWorld.hpp>

#include <nomad/game/resource/AudioObject.hpp>
#include <nomad/game/resource/FontObject.hpp>
#include <nomad/game/resource/Texture.hpp>

#include <nomad/generated/game/Bindings.hpp>

namespace nomad {

void GameModuleBindings::bindImplementations(Runtime& runtime) {
    auto& game = generated::game::GameHubInstance<Game>::getInstance(runtime).getNative();
    generated::game::bindImageMembers<Texture>(runtime);
    generated::game::bindPhysicsWorldMembers<PhysicsWorld>(runtime);
    generated::game::bindPhysicsBodyMembers<PhysicsBody>(runtime);
    generated::game::bindFontMembers<FontObject>(runtime);
    generated::game::bindAudioMembers<AudioObject>(runtime);
    game.registerBodyFunctions();
    game.registerFontFunctions();
}

void GameModuleBindings::registerBindings(Runtime& runtime) {
    generated::game::registerBindings(runtime);
}

void GameModuleBindings::releaseBindings() noexcept {
    generated::game::releaseBindings();
}

} // namespace nomad
