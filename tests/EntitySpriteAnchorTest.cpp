// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <TestDirectory.hpp>
#include <TestGameEntity.hpp>
#include <TestGameGeometry.hpp>
#include <TestGameResources.hpp>
#include <TestSystemFunctions.hpp>

#include <nomad/game/Entity.hpp>
#include <nomad/game/EntityObject.hpp>
#include <nomad/game/Game.hpp>
#include <nomad/game/GameExecutionContext.hpp>
#include <nomad/game/Scene.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/script/Runtime.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/SystemFunctions.hpp>

#include <nomad/game/resource/Sprite.hpp>
#include <nomad/game/resource/ResourceManager.hpp>

#include <boost/test/unit_test.hpp>

using namespace nomad;
using namespace nomad::test;

BOOST_AUTO_TEST_SUITE(entity_sprite_anchor)

BOOST_AUTO_TEST_CASE(script_setter_changes_anchor_without_moving_entity)
{
    TestDirectory directory("nomad_entity_sprite_anchor");
    GameOptions options;
    options.resourcePath = directory.getPath().string();
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    compileSystemFunctions(runtime);
    VirtualMachine hostMachine(&runtime);
    auto game = Game::createHeadless(&runtime, options);
    game->setVirtualMachine(hostMachine);
    compileGameGeometry(*game->getRuntime());
    compileGameEntity(runtime);
    game->getRuntime()->initializeScripts();
    Scene scene(game.get(), 1);
    Entity entity(
        scene,
        game->getEntityVariables(),
        1,
        100.0f,
        75.0f,
        1
    );
    game->getCurrentContext()->reset(nullptr, &entity);

    auto machine = game->getRuntime()->createVirtualMachine();
    const Interpreter interpreterEvaluator(*machine);
    InterpreterContext interpreter(interpreterEvaluator);
    RuntimeValue receiver;
    receiver.setObjectValue(entity.getEntityObject());
    interpreter.setVariable("target", runtime.getTypeByName("Entity"), receiver);
    BOOST_REQUIRE(interpreter.getInterpreter().execute("target.setSpriteAnchor 12.0 8.0", interpreter));

    BOOST_TEST(entity.getX() == 100.0f);
    BOOST_TEST(entity.getY() == 75.0f);
    BOOST_TEST(entity.getSpriteX() == 12.0f);
    BOOST_TEST(entity.getSpriteY() == 8.0f);
    const auto& snapshot = entity.getSpriteAnchor();
    entity.setSpriteAnchor(PointF{-5.0f, 3.0f});
    BOOST_TEST(snapshot.getX() == 12.0f);
    BOOST_TEST(snapshot.getY() == 8.0f);
    generated::game::Entity alias(*machine, entity.getEntityObject());
    BOOST_TEST(alias.getSpriteX(*machine) == -5.0f);
    BOOST_TEST(alias.getSpriteY(*machine) == 3.0f);
    Entity other(scene, game->getEntityVariables(), 2, 20.0f, 30.0f, 1);
    game->getCurrentContext()->reset(nullptr, &other);
    BOOST_REQUIRE(interpreter.getInterpreter().execute("target.setSpriteAnchor (-7.0) 4.0", interpreter));
    BOOST_TEST(entity.getSpriteX() == -7.0f);
    BOOST_TEST(entity.getSpriteY() == 4.0f);
    BOOST_TEST(other.getSpriteX() == 0.0f);
    BOOST_TEST(other.getSpriteY() == 0.0f);
    BOOST_TEST(game->getCurrentContext()->getThisEntity() == &other);
    BOOST_REQUIRE(interpreter.getInterpreter().execute("target.spriteX = 9.0", interpreter));
    BOOST_TEST(alias.getSpriteX(*machine) == 9.0f);
    BOOST_TEST(alias.getSpriteY(*machine) == 4.0f);
    BOOST_REQUIRE(interpreter.getInterpreter().execute("target.spriteY = -2.0", interpreter));
    const generated::game::Entity otherAlias(*machine, other.getEntityObject());
    const auto otherValue = otherAlias.toValue(*machine);
    interpreter.setVariable("alternate", runtime.getTypeByName("Entity"), otherValue.getValue());
    BOOST_REQUIRE(interpreter.getInterpreter().execute("alternate.spriteY = -2.0", interpreter));
    BOOST_TEST(alias.getSpriteY(*machine) == -2.0f);
    BOOST_TEST(other.getSpriteY() == -2.0f);
    BOOST_TEST(entity.getX() == 100.0f);
    BOOST_TEST(entity.getY() == 75.0f);
    BOOST_TEST(entity.getDestination().getX() == 0.0f);
    BOOST_TEST(entity.getDestination().getY() == 0.0f);
}

BOOST_AUTO_TEST_CASE(source_anchor_overloads_work_without_native_game_resources) {
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    compileSystemFunctions(runtime);
    compileGameGeometry(runtime);
    compileGameEntity(runtime);
    runtime.initializeScripts();
    VirtualMachine machine(&runtime);
    auto entity = generated::game::Entity::create(machine, 7, 11.0f, 13.0f);
    BOOST_TEST(entity.getSpriteX(machine) == 0.0f);
    BOOST_TEST(entity.getSpriteY(machine) == 0.0f);
    entity.invokeSetSpriteAnchor(machine, 2.0f, 3.0f);
    BOOST_TEST(entity.getSpriteX(machine) == 2.0f);
    BOOST_TEST(entity.getSpriteY(machine) == 3.0f);
    auto anchor = generated::game::PointF::create(machine, -4.0f, 8.0f);
    entity.invokeSetSpriteAnchor(machine, anchor);
    anchor.setX(99.0f);
    BOOST_TEST(entity.getSpriteX(machine) == -4.0f);
    BOOST_TEST(entity.getSpriteY(machine) == 8.0f);
    BOOST_TEST(entity.getX(machine) == 11.0f);
    BOOST_TEST(entity.getY(machine) == 13.0f);
}

BOOST_AUTO_TEST_CASE(script_center_sprite_sets_half_width_and_height_offsets)
{
    TestDirectory directory("nomad_entity_center_sprite");
    GameOptions options;
    options.resourcePath = directory.getPath().string();
    const auto runtimeOwner = Runtime::create();
    auto& runtime = *runtimeOwner;
    compileSystemFunctions(runtime);
    VirtualMachine hostMachine(&runtime);
    auto game = Game::createHeadless(&runtime, options);
    game->setVirtualMachine(hostMachine);
    compileGameGeometry(*game->getRuntime());
    compileGameEntity(runtime);
    compileGameResources(runtime);
    game->getRuntime()->initializeScripts();
    Scene scene(game.get(), 1);
    Entity entity(
        scene,
        game->getEntityVariables(),
        1,
        100.0f,
        75.0f,
        1
    );
    const auto texture = game->getResources()->getTextures()->createTexture("test", 32, 18);
    const Sprite sprite(*game, "test", texture, Rectangle{0, 0, 32, 18}, Rectangle{0, 0, 32, 18});
    entity.setSprite(&sprite);
    game->getCurrentContext()->reset(nullptr, &entity);

    auto machine = game->getRuntime()->createVirtualMachine();
    const Interpreter interpreterEvaluator(*machine);
    InterpreterContext interpreter(interpreterEvaluator);
    BOOST_REQUIRE(interpreter.getInterpreter().execute("this.centerSprite", interpreter));

    BOOST_TEST(entity.getX() == 100.0f);
    BOOST_TEST(entity.getY() == 75.0f);
    BOOST_TEST(entity.getSpriteX() == 16.0f);
    BOOST_TEST(entity.getSpriteY() == 9.0f);
    const generated::game::Entity alias(*machine, entity.getEntityObject());
    BOOST_TEST(alias.getSpriteX(*machine) == 16.0f);
    BOOST_TEST(alias.getSpriteY(*machine) == 9.0f);
    BOOST_REQUIRE(entity.getSprite() != nullptr);
    BOOST_TEST(entity.getSprite()->getDescriptor().getObject() == sprite.getDescriptor().getObject());
}

BOOST_AUTO_TEST_SUITE_END()
