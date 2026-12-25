// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

namespace nomad {

class Runtime;

void bindGameAudioHub(Runtime& runtime);
void bindGameDebugHubs(Runtime& runtime);
void bindGameEntityMembers(Runtime& runtime);
void bindGameMusicHub(Runtime& runtime);
void bindGameSceneMembers(Runtime& runtime);
void bindGameTypes(Runtime& runtime);

} // namespace nomad
