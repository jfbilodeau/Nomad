// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#pragma once

#include <nomad/script/NomadObject.hpp>
#include <nomad/script/Reference.hpp>

namespace nomad {

class Game;
class WindowMouseObject;
class WindowResolutionObject;

class WindowObject final : public NomadObject {
public:
    explicit WindowObject(Game& game);
    WindowObject(const WindowObject&) = delete;
    WindowObject& operator=(const WindowObject&) = delete;
    ~WindowObject() override;

    [[nodiscard]] Game& getGame() const;
    [[nodiscard]] WindowMouseObject* getMouse() const;
    [[nodiscard]] WindowResolutionObject* getResolution() const;
    void detachGame() noexcept;

private:
    Game* m_game;
    Reference<WindowMouseObject> m_mouse;
    Reference<WindowResolutionObject> m_resolution;
};

} // namespace nomad
