// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/game/GameBindings.hpp>

#include <nomad/game/Game.hpp>
#include <nomad/game/PhysicsBody.hpp>
#include <nomad/game/PhysicsWorld.hpp>

#include <nomad/game/resource/AudioObject.hpp>
#include <nomad/game/resource/FontObject.hpp>
#include <nomad/game/resource/Texture.hpp>

#include <nomad/generated/game/Bindings.hpp>

#include <nomad/script/Runtime.hpp>

namespace nomad {

void bindGameTypes(Runtime& runtime) {
    generated::game::bindGameHubMembers<Game>(runtime);
    bindGameAudioHub(runtime);
    bindGameMusicHub(runtime);
    generated::game::bindImageMembers<Texture>(runtime);
    generated::game::bindPhysicsWorldMembers<PhysicsWorld>(runtime);
    generated::game::bindPhysicsBodyMembers<PhysicsBody>(runtime);
    generated::game::bindFontMembers<FontObject>(runtime);
    generated::game::bindAudioMembers<AudioObject>(runtime);
}

} // namespace nomad
