// Copyright (c) 2026 Jean-François Bilodeau (@jfbilodeau).

#include <nomad/compiler/Compiler.hpp>
#include <nomad/compiler/CompilerContext.hpp>
#include <nomad/compiler/SourceLoader.hpp>

#include <nomad/collections/Array1dObject.hpp>

#include <nomad/game/Entity.hpp>
#include <nomad/game/EntityObject.hpp>
#include <nomad/game/Game.hpp>
#include <nomad/game/PhysicsBody.hpp>
#include <nomad/game/PhysicsCollision.hpp>
#include <nomad/game/PhysicsWorld.hpp>
#include <nomad/game/Scene.hpp>
#include <nomad/game/SceneObject.hpp>

#include <nomad/game/resource/Animation.hpp>
#include <nomad/game/resource/FontObject.hpp>
#include <nomad/game/resource/ResourceManager.hpp>
#include <nomad/game/resource/Sprite.hpp>
#include <nomad/game/resource/SpritePacker.hpp>

#include <nomad/generated/game/Bindings.hpp>

#include <nomad/interpreter/Interpreter.hpp>

#include <nomad/log/MemorySink.hpp>

#include <nomad/script/BaseTypes.hpp>
#include <nomad/script/ClassType.hpp>
#include <nomad/script/Hub.hpp>
#include <nomad/script/NativeFunction.hpp>
#include <nomad/script/NomadStringObject.hpp>
#include <nomad/script/Property.hpp>
#include <nomad/script/Runtime.hpp>
#include <nomad/script/RuntimeValueGuard.hpp>
#include <nomad/script/VirtualMachine.hpp>

#include <nomad/system/ProjectSession.hpp>
#include <nomad/system/SystemFunctions.hpp>

#include <LanguageTestFixture.hpp>
#include <TestDirectory.hpp>
#include <TestGameEntity.hpp>
#include <TestGameResources.hpp>
#include <TestSystemFunctions.hpp>
#include <TestGameGeometry.hpp>

#include <boost/scope_exit.hpp>
#include <boost/test/data/test_case.hpp>
#include <boost/test/unit_test.hpp>

#include <box2d/box2d.h>

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <initializer_list>
#include <limits>
#include <memory>
#include <stdexcept>
#include <utility>
#include <variant>
#include <vector>

using namespace nomad;
using namespace nomad::test;

namespace {

void executeEntityArrayFunction(
    VirtualMachine& machine,
    const CallableId functionId,
    const std::initializer_list<Entity*> entities
) {
    const auto array = Array1dObjectRef::adopt(new Array1dObject(
        machine.getRuntime()->getTypeByName("Entity"),
        static_cast<NomadInteger>(entities.size())
    ));
    auto index = NomadInteger{0};
    for (auto* entity : entities) {
        RuntimeValue value;
        value.setObjectValue(entity->getEntityObject());
        array->setValue(index++, value);
    }

    RuntimeValue argument;
    argument.setObjectValue(array.get());
    machine.executeFunction(functionId, {argument});
}

void checkSprite(const Entity& entity, const Sprite& expected) {
    const auto* actual = entity.getSprite();
    BOOST_REQUIRE(actual != nullptr);
    BOOST_TEST(actual->getDescriptor().getObject() == expected.getDescriptor().getObject());
}

struct ModuleGameFixture {
    TestDirectory directory{"nomad_module_game"};
    bool entryExecuted = false;
    std::unique_ptr<Runtime> runtimeOwner = Runtime::create();
    Runtime& runtime = *runtimeOwner;
    std::unique_ptr<VirtualMachine> virtualMachine = runtime.createVirtualMachine();
    GameOptions options;

    std::unique_ptr<Game> createGame(const bool headless = true) {
        auto game = Game::createForRuntime(&runtime, options, headless);
        game->setVirtualMachine(*virtualMachine);
        compileGameEntity(runtime);
        game->registerFontFunctions();

        return game;
    }

    Game* createHubOwnedGame() {
        auto& hub = generated::game::GameHubInstance<Game>::registerInstance(runtime, [this] {
            return Game::createForRuntime(&runtime, options, true);
        });
        auto* game = &hub.getNative();
        game->setVirtualMachine(*virtualMachine);
        compileGameEntity(runtime);
        game->registerFontFunctions();

        return game;
    }

    ModuleGameFixture() {
        SDL_SetHint(SDL_HINT_VIDEO_DRIVER, "dummy");
        SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "dummy");
        directory.write("text/text.csv", "key,en\ntitle,Module test\n");
        directory.write("scripts/init.nomad", "this is not valid Nomad code\n");
        options.resourcePath = directory.getPath().string();
        options.audio.directories = std::vector<NomadPath>{};
        options.sprites.directories = std::vector<NomadPath>{};
        runtime.registerNativeFunction(
            "markEntryExecuted",
            [this](VirtualMachine*) {
                entryExecuted = true;
            },
            {},
            runtime.getVoidType(),
            NomadDoc("")
        );
        auto compiler = runtime.createCompiler();
        configureSystemCompiler(*compiler);
        auto sources = loadGameGeometrySources();
        sources.sources.push_back({"init", {"init.nomad", "markEntryExecuted\n"}});
        CompilerContext context(compiler.get());
        compiler->registerSources(&context, sources);
        const auto compiled = compiler->compileFunctions(&context);
        const auto error = context.getFirstError();
        BOOST_REQUIRE_MESSAGE(compiled, (error ? formatDiagnostic(*error) : "Game fixture compilation failed"));
    }

    CallableId compile(const NomadString& name, const NomadString& source) {
        auto compiler = runtime.createCompiler();
        CompilerContext context(compiler.get());
        compiler->registerSources(&context, {{{name, {name + ".nomad", source}}}, {}});
        const auto compiled = compiler->compileFunctions(&context);
        const auto error = context.getFirstError();
        BOOST_REQUIRE_MESSAGE(compiled, (error ? formatDiagnostic(*error) : "Game source compilation failed"));

        return runtime.getScriptFunctionId(name);
    }

    CallableId compileObjectScript(
        const NomadString& receiverTypeName,
        const NomadString& name,
        const NomadString& source
    ) {
        auto compiler = runtime.createCompiler();
        CompilerContext context(compiler.get());
        compiler->registerSources(&context, {{
            {name, {name + ".nomad", source}, {}, {}, receiverTypeName}
        }, {}});
        const auto compiled = compiler->compileFunctions(&context);
        const auto error = context.getFirstError();
        const auto diagnostic = error.has_value() ? error->message : "Object script did not compile";
        BOOST_REQUIRE_MESSAGE(compiled, diagnostic);
        const auto method = runtime.resolveMethod(runtime.getTypeByName(receiverTypeName), name, {});
        BOOST_REQUIRE(method.isResolved());

        return method.id;
    }
};

} // namespace

BOOST_FIXTURE_TEST_SUITE(module_game, ModuleGameFixture)

BOOST_AUTO_TEST_CASE(script_body_enum_preserves_typed_receiver_and_array_body_configuration) {
    auto game = Game::createForRuntime(&runtime, options, true);
    game->setVirtualMachine(*virtualMachine);
    BOOST_TEST(runtime.getTypeByName("body") == nullptr);
    BOOST_TEST(runtime.getNativeFunction("this.body.circle") == nullptr);
    BOOST_TEST(runtime.getNativeFunction("other.body.rectangle") == nullptr);
    BOOST_CHECK_THROW(game->registerBodyFunctions(), GameException);
    compileGameEntity(runtime);
    game->registerBodyFunctions();
    const auto configure = compile(
        "configureBodies",
        "params receiver:Entity targets:Entity[]\n"
        "receiver.setCircleBody body.dynamic 3.0\n"
        "for target in targets\ntarget.setRectangleBody body.kinematic 4.0 5.0\nend"
    );
    const auto clear = compile(
        "clearBodies",
        "params receiver:Entity targets:Entity[]\n"
        "receiver.setNoBody\nfor target in targets\ntarget.setNoBody\nend"
    );
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    Entity receiver(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    Entity firstOther(scene, game->getEntityVariables(), 2, 0.0f, 0.0f, 0);
    Entity secondOther(scene, game->getEntityVariables(), 3, 0.0f, 0.0f, 0);
    const std::vector<Entity*> others{&firstOther, &secondOther};
    const auto targets = Array1dObjectRef::adopt(new Array1dObject(runtime.getTypeByName("Entity"), 2));
    for (auto index = NomadIndex{0}; index < others.size(); ++index) {
        RuntimeValue value;
        value.setObjectValue(others[index]->getEntityObject());
        targets->setValue(static_cast<NomadInteger>(index), value);
    }

    RuntimeValue receiverValue;
    receiverValue.setObjectValue(receiver.getEntityObject());
    RuntimeValue targetValues;
    targetValues.setObjectValue(targets.get());
    const std::vector arguments{receiverValue, targetValues};
    game->executeFunction(configure, &scene, &receiver, arguments);
    BOOST_CHECK(receiver.getBodyShape() == BodyShape::Circle);
    BOOST_CHECK(receiver.getBodyType() == BodyType::Dynamic);
    BOOST_TEST(receiver.getBodyRadius() == 3.0f);
    for (const auto* entity : others) {
        BOOST_CHECK(entity->getBodyShape() == BodyShape::Rectangle);
        BOOST_CHECK(entity->getBodyType() == BodyType::Kinematic);
        BOOST_TEST(entity->getBodyWidth() == 4.0f);
        BOOST_TEST(entity->getBodyHeight() == 5.0f);
    }

    game->executeFunction(clear, &scene, &receiver, arguments);
    BOOST_CHECK(receiver.getBodyShape() == BodyShape::None);
    for (const auto* entity : others) {
        BOOST_CHECK(entity->getBodyShape() == BodyShape::None);
    }
}

BOOST_AUTO_TEST_CASE(incompatible_body_enum_is_rejected) {
    auto game = Game::createForRuntime(&runtime, options, true);
    game->setVirtualMachine(*virtualMachine);
    compile("incompatibleBody", "enum body\nstatic\nkinematic\ndynamic\nend");
    BOOST_CHECK_EXCEPTION(
        game->registerBodyFunctions(),
        GameException,
        [](const GameException& error) {
            return NomadString{error.what()}.find("incompatible value 'dynamic'") != NomadString::npos;
        }
    );
    BOOST_TEST(runtime.getNativeFunction("this.body.circle") == nullptr);
    BOOST_TEST(runtime.getNativeFunction("other.body.rectangle") == nullptr);
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE(physics_resources)

BOOST_AUTO_TEST_CASE(physics_world_steps_match_existing_box2d_substeps) {
    PhysicsWorld actual(0.0f, 10.0f);
    PhysicsWorld expected(0.0f, 10.0f);
    const auto createBody = [](const b2WorldId world) {
        auto bodyDefinition = b2DefaultBodyDef();
        bodyDefinition.type = b2_dynamicBody;
        bodyDefinition.linearVelocity = {3.0f, -2.0f};
        const auto body = b2CreateBody(world, &bodyDefinition);
        const auto shapeDefinition = b2DefaultShapeDef();
        const b2Circle circle{{0.0f, 0.0f}, 1.0f};
        b2CreateCircleShape(body, &shapeDefinition, &circle);

        return body;
    };
    const auto actualBody = createBody(actual.getWorldId());
    const auto expectedBody = createBody(expected.getWorldId());
    for (auto index = 0; index < 4; ++index) {
        actual.step(0.25f);
        b2World_Step(expected.getWorldId(), 0.25f, 4);
    }

    const auto actualPosition = b2Body_GetPosition(actualBody);
    const auto expectedPosition = b2Body_GetPosition(expectedBody);
    BOOST_TEST(actualPosition.x == expectedPosition.x, boost::test_tools::tolerance(0.00001f));
    BOOST_TEST(actualPosition.y == expectedPosition.y, boost::test_tools::tolerance(0.00001f));
    BOOST_TEST(actualPosition.x > 0.0f);
    BOOST_TEST(b2Body_GetLinearVelocity(actualBody).y > 0.0f);
}

BOOST_AUTO_TEST_CASE(physics_body_owns_shapes_and_retains_its_world_without_cycles) {
    const auto objectsBefore = Runtime::getObjectCount();
    {
        auto world = PhysicsWorldRef::adopt(new PhysicsWorld(0.0f, 0.0f));
        auto body = PhysicsBodyRef::adopt(new PhysicsBody(world, BodyType::Dynamic));
        auto retained = body;
        const auto worldId = world->getWorldId();
        const auto bodyId = body->getBodyId();
        const auto shapeId = body->addCircle({0.0f, 0.0f}, 1.0f, 1, -1, false);
        world.reset();
        body.reset();
        BOOST_TEST(retained->getValid());
        BOOST_TEST(b2World_IsValid(worldId));
        retained->destroy();
        BOOST_TEST(!retained->getValid());
        BOOST_TEST(!b2Shape_IsValid(shapeId));
        BOOST_TEST(!b2Body_IsValid(bodyId));
        BOOST_TEST(!b2World_IsValid(worldId));
        BOOST_CHECK_NO_THROW(retained->destroy());
        BOOST_CHECK_THROW((void)retained->getX(), NomadException);

        const auto parent = PhysicsWorldRef::adopt(new PhysicsWorld(0.0f, 0.0f));
        const auto child = PhysicsBodyRef::adopt(new PhysicsBody(parent, BodyType::Kinematic));
        const auto rectangle = child->addRectangle({0.0f, 0.0f, 2.0f, 3.0f}, 1, -1, true);
        parent->destroy();
        BOOST_TEST(!child->getValid());
        BOOST_TEST(!b2Shape_IsValid(rectangle));
        BOOST_CHECK_THROW(child->setVelocity(0.0f, 0.0f), NomadException);
        BOOST_CHECK_NO_THROW(child->destroy());
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    const auto world = PhysicsWorldRef::adopt(new PhysicsWorld(0.0f, 0.0f));
    b2BodyId releasedBody = {};
    b2ShapeId releasedShape = {};
    {
        const auto body = PhysicsBodyRef::adopt(new PhysicsBody(world, BodyType::Static));
        releasedBody = body->getBodyId();
        releasedShape = body->addCircle({0.0f, 0.0f}, 0.0f, 1, -1, false);
    }

    BOOST_TEST(!b2Body_IsValid(releasedBody));
    BOOST_TEST(!b2Shape_IsValid(releasedShape));
    BOOST_TEST(world->getValid());
}

BOOST_AUTO_TEST_CASE(physics_body_shapes_preserve_local_geometry_filters_and_motion) {
    const auto world = PhysicsWorldRef::adopt(new PhysicsWorld(0.0f, 0.0f));
    PhysicsBody body(world, BodyType::Dynamic);
    const auto circleId = body.addCircle({-1.0f, 2.0f}, 3.0f, 4, -1, false);
    const auto rectangleId = body.addRectangle({2.0f, 3.0f, 4.0f, 6.0f}, 8, 2, true);
    BOOST_TEST(b2Body_GetShapeCount(body.getBodyId()) == 2);
    const auto circle = b2Shape_GetCircle(circleId);
    BOOST_TEST(circle.center.x == -1.0f);
    BOOST_TEST(circle.center.y == 2.0f);
    BOOST_TEST(circle.radius == 3.0f);
    const auto rectangle = b2Shape_GetPolygon(rectangleId);
    BOOST_TEST(rectangle.centroid.x == 4.0f);
    BOOST_TEST(rectangle.centroid.y == 6.0f);
    BOOST_TEST(b2Shape_GetFilter(circleId).categoryBits == 4U);
    BOOST_TEST(b2Shape_GetFilter(circleId).maskBits == std::numeric_limits<std::uint64_t>::max());
    BOOST_TEST(b2Shape_GetFilter(rectangleId).categoryBits == 8U);
    BOOST_TEST(b2Shape_GetFilter(rectangleId).maskBits == 2U);
    BOOST_TEST(!b2Shape_IsSensor(circleId));
    BOOST_TEST(b2Shape_IsSensor(rectangleId));
    BOOST_TEST(b2Body_GetUserData(body.getBodyId()) == nullptr);
    BOOST_TEST(b2Shape_GetUserData(circleId) == nullptr);
    body.setTransform(1.0f, -2.0f, 0.25f);
    body.setVelocity(2.0f, -3.0f);
    world->step(0.5f);
    BOOST_TEST(body.getX() == 2.0f, boost::test_tools::tolerance(0.001f));
    BOOST_TEST(body.getY() == -3.5f, boost::test_tools::tolerance(0.001f));
    const auto expectedAngle = b2Rot_GetAngle(b2MakeRot(0.25f));
    BOOST_TEST(body.getAngle() == expectedAngle, boost::test_tools::tolerance(0.0001f));
}

BOOST_AUTO_TEST_CASE(physics_body_invalid_inputs_preserve_existing_native_resources) {
    const auto world = PhysicsWorldRef::adopt(new PhysicsWorld(0.0f, 0.0f));
    BOOST_CHECK_THROW((void)PhysicsBody({}, BodyType::Dynamic), NomadException);
    BOOST_CHECK_THROW((void)PhysicsBody(world, static_cast<BodyType>(0)), NomadException);
    BOOST_TEST(b2World_GetCounters(world->getWorldId()).bodyCount == 0);
    PhysicsBody body(world, BodyType::Dynamic);
    const auto invalid = std::numeric_limits<NomadFloat>::quiet_NaN();
    const auto infinite = std::numeric_limits<NomadFloat>::infinity();
    const auto shape = body.addCircle({0.0f, 0.0f}, 1.0f, 1, -1, false);
    BOOST_CHECK_THROW(body.setTransform(invalid, 0.0f, 0.0f), NomadException);
    BOOST_CHECK_THROW(body.setTransform(0.0f, 0.0f, infinite), NomadException);
    BOOST_CHECK_THROW(body.setVelocity(0.0f, infinite), NomadException);
    BOOST_CHECK_THROW((void)body.addCircle({invalid, 0.0f}, 1.0f, 1, -1, false), NomadException);
    BOOST_CHECK_THROW((void)body.addCircle({0.0f, 0.0f}, -1.0f, 1, -1, false), NomadException);
    BOOST_CHECK_THROW((void)body.addRectangle({0.0f, 0.0f, 0.0f, 1.0f}, 1, -1, false), NomadException);
    BOOST_CHECK_THROW((void)body.addRectangle({0.0f, 0.0f, 1.0f, infinite}, 1, -1, false), NomadException);
    BOOST_TEST(body.getValid());
    BOOST_TEST(b2Shape_IsValid(shape));
    BOOST_TEST(b2Body_GetShapeCount(body.getBodyId()) == 1);
    BOOST_TEST(b2World_GetCounters(world->getWorldId()).bodyCount == 1);
    world->destroy();
    BOOST_CHECK_THROW((void)PhysicsBody(world, BodyType::Static), NomadException);
    BOOST_CHECK_THROW((void)body.getBodyId(), NomadException);
}

BOOST_AUTO_TEST_CASE(physics_collision_snapshots_preserve_destroyed_shape_identity_without_ownership) {
    const auto objectsBefore = Runtime::getObjectCount();
    std::vector<PhysicsCollision> saved;
    NomadInteger visitorToken = 0;
    {
        const auto world = PhysicsWorldRef::adopt(new PhysicsWorld(0.0f, 0.0f));
        PhysicsBody sensor(world, BodyType::Kinematic);
        PhysicsBody visitor(world, BodyType::Dynamic);
        const auto firstSensor = sensor.addCircle({0.0f, 0.0f}, 2.0f, 1, 2, true);
        const auto secondSensor = sensor.addCircle({1.0f, 0.0f}, 2.0f, 1, 2, true);
        const auto visitorShape = visitor.addCircle({0.0f, 0.0f}, 1.0f, 2, 1, false);
        visitorToken = getPhysicsShapeToken(visitorShape);
        world->step(1.0f / 60.0f);
        saved = world->getCollisions();
        const auto repeated = world->getCollisions();
        BOOST_REQUIRE(saved.size() == 2U);
        BOOST_REQUIRE(repeated.size() == saved.size());
        const auto nativeEvents = b2World_GetSensorEvents(world->getWorldId());
        for (auto index = NomadIndex{0}; index < saved.size(); ++index) {
            const auto& collision = saved[index];
            BOOST_CHECK(collision.kind == PhysicsCollisionKind::SensorBegin);
            BOOST_CHECK(B2_ID_EQUALS(collision.firstShape, nativeEvents.beginEvents[index].sensorShapeId));
            BOOST_CHECK(B2_ID_EQUALS(collision.secondShape, nativeEvents.beginEvents[index].visitorShapeId));
            BOOST_CHECK(B2_ID_EQUALS(collision.firstShape, repeated[index].firstShape));
            BOOST_TEST(getPhysicsShapeToken(collision.secondShape) == visitorToken);
        }

        visitor.destroy();
        world->step(1.0f / 60.0f);
        const auto ended = world->getCollisions();
        BOOST_REQUIRE(ended.size() == 2U);
        for (const auto& collision : ended) {
            BOOST_CHECK(collision.kind == PhysicsCollisionKind::SensorEnd);
            BOOST_TEST(getPhysicsShapeToken(collision.secondShape) == visitorToken);
            BOOST_TEST(!b2Shape_IsValid(collision.secondShape));
            BOOST_CHECK(
                B2_ID_EQUALS(collision.firstShape, firstSensor) ||
                B2_ID_EQUALS(collision.firstShape, secondSensor)
            );
        }

        world->destroy();
        BOOST_CHECK_THROW((void)world->getCollisions(), NomadException);
        BOOST_TEST(getPhysicsShapeToken(saved.front().secondShape) == visitorToken);
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    BOOST_TEST(getPhysicsShapeToken(saved.back().secondShape) == visitorToken);
}

BOOST_AUTO_TEST_CASE(contact_event_configuration_validates_shape_lifetime_and_body_ownership) {
    const auto world = PhysicsWorldRef::adopt(new PhysicsWorld(0.0f, 0.0f));
    const auto otherWorld = PhysicsWorldRef::adopt(new PhysicsWorld(0.0f, 0.0f));
    PhysicsBody first(world, BodyType::Dynamic);
    PhysicsBody second(world, BodyType::Static);
    PhysicsBody third(otherWorld, BodyType::Static);
    const auto shape = first.addCircle({0.0f, 0.0f}, 1.0f, 1, -1, false);
    const auto secondShape = second.addCircle({0.0f, 0.0f}, 1.0f, 1, -1, false);
    const auto thirdShape = third.addCircle({0.0f, 0.0f}, 1.0f, 1, -1, false);
    BOOST_TEST(!b2Shape_AreContactEventsEnabled(shape));
    first.setContactEvents(getPhysicsShapeId(getPhysicsShapeToken(shape)), true);
    BOOST_TEST(b2Shape_AreContactEventsEnabled(shape));
    first.setContactEvents(shape, false);
    BOOST_TEST(!b2Shape_AreContactEventsEnabled(shape));
    BOOST_CHECK_THROW(first.setContactEvents(secondShape, true), NomadException);
    BOOST_CHECK_THROW(first.setContactEvents(thirdShape, true), NomadException);
    BOOST_CHECK_THROW(first.setContactEvents({}, true), NomadException);
    BOOST_CHECK_THROW(first.setContactEvents(getPhysicsShapeId(std::numeric_limits<NomadInteger>::min()), true),
        NomadException);
    BOOST_CHECK_THROW(first.setContactEvents(getPhysicsShapeId(std::numeric_limits<NomadInteger>::max()), true),
        NomadException);
    second.destroy();
    BOOST_CHECK_THROW(first.setContactEvents(secondShape, true), NomadException);
    BOOST_TEST(!b2Shape_AreContactEventsEnabled(shape));
    first.destroy();
    BOOST_CHECK_THROW(first.setContactEvents(shape, true), NomadException);
}

BOOST_AUTO_TEST_CASE(collision_snapshot_groups_preserve_sensor_and_opt_in_contact_order) {
    const auto world = PhysicsWorldRef::adopt(new PhysicsWorld(0.0f, 0.0f));
    PhysicsBody fixed(world, BodyType::Static);
    PhysicsBody moving(world, BodyType::Dynamic);
    const auto fixedShape = fixed.addCircle({0.0f, 0.0f}, 1.0f, 4, 8, false);
    const auto movingShape = moving.addCircle({0.0f, 0.0f}, 1.0f, 8, 4, false);
    moving.setTransform(1.5f, 0.0f, 0.0f);
    world->step(1.0f / 60.0f);
    BOOST_TEST(world->getCollisions().empty());
    moving.setTransform(20.0f, 0.0f, 0.0f);
    world->step(1.0f / 60.0f);
    moving.setContactEvents(movingShape, true);
    moving.setTransform(1.5f, 0.0f, 0.0f);
    PhysicsBody sensor(world, BodyType::Kinematic);
    PhysicsBody visitor(world, BodyType::Dynamic);
    (void)sensor.addCircle({0.0f, 0.0f}, 2.0f, 1, 2, true);
    (void)visitor.addCircle({0.0f, 0.0f}, 1.0f, 2, 1, false);
    sensor.setTransform(100.0f, 0.0f, 0.0f);
    visitor.setTransform(100.0f, 0.0f, 0.0f);
    world->step(1.0f / 60.0f);
    const auto begun = world->getCollisions();
    BOOST_REQUIRE(begun.size() == 2U);
    BOOST_CHECK(begun[0].kind == PhysicsCollisionKind::SensorBegin);
    BOOST_CHECK(begun[1].kind == PhysicsCollisionKind::ContactBegin);
    moving.setTransform(20.0f, 0.0f, 0.0f);
    visitor.setTransform(120.0f, 0.0f, 0.0f);
    PhysicsBody replacementContact(world, BodyType::Dynamic);
    const auto replacementShape = replacementContact.addCircle({0.0f, 0.0f}, 1.0f, 8, 4, false);
    replacementContact.setContactEvents(replacementShape, true);
    replacementContact.setTransform(1.5f, 0.0f, 0.0f);
    PhysicsBody replacementVisitor(world, BodyType::Dynamic);
    (void)replacementVisitor.addCircle({0.0f, 0.0f}, 1.0f, 2, 1, false);
    replacementVisitor.setTransform(100.0f, 0.0f, 0.0f);
    world->step(1.0f / 60.0f);
    const auto mixed = world->getCollisions();
    BOOST_REQUIRE(mixed.size() == 4U);
    BOOST_CHECK(mixed[0].kind == PhysicsCollisionKind::SensorBegin);
    BOOST_CHECK(mixed[1].kind == PhysicsCollisionKind::SensorEnd);
    BOOST_CHECK(mixed[2].kind == PhysicsCollisionKind::ContactBegin);
    BOOST_CHECK(mixed[3].kind == PhysicsCollisionKind::ContactEnd);
    const auto contacts = b2World_GetContactEvents(world->getWorldId());
    BOOST_CHECK(B2_ID_EQUALS(mixed[2].firstShape, contacts.beginEvents[0].shapeIdA));
    BOOST_CHECK(B2_ID_EQUALS(mixed[2].secondShape, contacts.beginEvents[0].shapeIdB));
    BOOST_CHECK(B2_ID_EQUALS(mixed[3].firstShape, contacts.endEvents[0].shapeIdA));
    BOOST_CHECK(B2_ID_EQUALS(mixed[3].secondShape, contacts.endEvents[0].shapeIdB));
    replacementContact.destroy();
    world->step(1.0f / 60.0f);
    const auto destroyed = world->getCollisions();
    BOOST_REQUIRE(destroyed.size() == 1U);
    BOOST_CHECK(destroyed.front().kind == PhysicsCollisionKind::ContactEnd);
    BOOST_CHECK(
        B2_ID_EQUALS(destroyed.front().firstShape, replacementShape) ||
        B2_ID_EQUALS(destroyed.front().secondShape, replacementShape)
    );
    BOOST_TEST(!b2Shape_IsValid(replacementShape));
    BOOST_TEST(b2Shape_IsValid(fixedShape));
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_FIXTURE_TEST_SUITE(module_game, ModuleGameFixture)

BOOST_AUTO_TEST_CASE(scene_sensor_callbacks_resolve_entities_without_native_user_data) {
    auto game = createGame();
    std::vector<NomadInteger> observed;
    Entity* sensor = nullptr;
    Entity* visitor = nullptr;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "recordPhysicsNotice",
        [&](VirtualMachine* active) {
            BOOST_TEST(game->getCurrentContext()->getThisEntity() == sensor);
            auto* counterparts = active->getParameter(1).asObject<Array1dObject>();
            BOOST_REQUIRE(counterparts != nullptr);
            BOOST_REQUIRE(counterparts->getCount() == 1U);
            RuntimeValue counterpart;
            const RuntimeValueGuard owner(*runtime.getTypeByName("Entity"), &counterpart);
            counterparts->getValue(0, counterpart);
            BOOST_TEST(counterpart.getObjectValue() == visitor->getEntityObject());
            observed.push_back(active->getIntegerParameter(0));
        },
        {
            defParameter("code", runtime.getIntegerType(), ""),
            defParameter(
                "other",
                runtime.getTypeByName("Entity.OnBeginCollision")->asCallback()->getParameterType(0),
                ""
            )
        },
        runtime.getVoidType(),
        ""
    ).isValid());
    const auto begin = compile(
        "physicsBegin",
        "fun retainPhysicsBegin callback:Entity.OnBeginCollision\nreturn callback\nend\n"
        "return retainPhysicsBegin fun other\nrecordPhysicsNotice 1 other\nend"
    );
    const auto end = compile(
        "physicsEnd",
        "fun retainPhysicsEnd callback:Entity.OnEndCollision\nreturn callback\nend\n"
        "return retainPhysicsEnd fun other\nrecordPhysicsNotice 2 other\nend"
    );
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    auto sensorOwner = std::make_unique<Entity>(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    auto visitorOwner = std::make_unique<Entity>(scene, game->getEntityVariables(), 2, 1.0f, 0.0f, 0);
    sensor = sensorOwner.get();
    visitor = visitorOwner.get();
    sensor->setCircleBody(BodyType::Kinematic, 2.0f);
    sensor->setMask(1);
    sensor->setSensorMask(2);
    visitor->setCircleBody(BodyType::Dynamic, 1.0f);
    visitor->setMask(2);
    visitor->setCollisionMask(1);
    const Interpreter interpreter(*virtualMachine);
    const auto beginValue = interpreter.runFunction(begin, {});
    const auto endValue = interpreter.runFunction(end, {});
    sensor->setOnBeginCollisionWith(2, ClosureRef(beginValue.getValue().asObject<Closure>()));
    sensor->setOnEndCollisionWith(2, ClosureRef(endValue.getValue().asObject<Closure>()));
    scene.addEntity(std::move(sensorOwner));
    scene.addEntity(std::move(visitorOwner));
    scene.update(game.get());
    BOOST_TEST(observed == std::vector<NomadInteger>({1}));
    BOOST_TEST(b2Body_GetUserData(sensor->getPhysicsBody()->getBodyId()) == nullptr);
    BOOST_TEST(b2Body_GetUserData(visitor->getPhysicsBody()->getBodyId()) == nullptr);
    visitor->setLocation(20.0f, 0.0f);
    scene.update(game.get());
    BOOST_TEST(observed == std::vector<NomadInteger>({1, 2}));
    visitor->setLocation(1.0f, 0.0f);
    scene.update(game.get());
    BOOST_TEST(observed == std::vector<NomadInteger>({1, 2, 1}));
    const auto retained = PhysicsBodyRef(visitor->getPhysicsBody());
    scene.removeEntity(visitor);
    visitor = nullptr;
    BOOST_TEST(!retained->getValid());
    scene.update(game.get());
    BOOST_TEST(observed == std::vector<NomadInteger>({1, 2, 1}));
}

BOOST_AUTO_TEST_CASE(collision_messages_use_explicit_counterpart_arrays_and_nomad_mask_dispatch) {
    auto game = createGame();
    compile("explicitCollisionMessages", R"nomad(
class CollisionObservation
    stages = ""
    captured = ""
    other = new Entity[0]
end
fun installCollisionMessages target:Entity label:string
    observation = new CollisionObservation
    target.onBeginCollision fun other
        observation.stages = $"{observation.stages}begin;"
        observation.captured = label
        observation.other = other
        this.opacity = 0.25
        for entity in other
            entity.name = "counterpart"
        end
    end
    target.onBeginCollisionWith 2 fun other
        observation.stages = $"{observation.stages}obsolete;"
    end
    target.onBeginCollisionWith 2 fun other
        observation.stages = $"{observation.stages}mask2;"
        assert this.opacity == 0.25
    end
    target.onBeginCollisionWith 4 fun other
        observation.stages = $"{observation.stages}mask4;"
    end
    target.onEndCollision fun other
        observation.stages = $"{observation.stages}end;"
        observation.other = other
    end
    target.onEndCollisionWith 2 fun other
        observation.stages = $"{observation.stages}end2;"
    end
    label = "changed after registration"
    return observation
end
fun clearCollisionMessages target:Entity
    target.onBeginCollision Entity.OnBeginCollision.empty
    target.onBeginCollisionWith 2 Entity.OnBeginCollision.empty
    target.onBeginCollisionWith 4 Entity.OnBeginCollision.empty
    target.onEndCollision Entity.OnEndCollision.empty
    target.onEndCollisionWith 2 Entity.OnEndCollision.empty
end
fun retainedBegin target:Entity
    target.name = "unbound function"
end
)nomad");
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    Scene ambient(game.get(), 2);
    Entity target(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    Entity counterpart(scene, game->getEntityVariables(), 2, 0.0f, 0.0f, 0);
    Entity unrelated(ambient, game->getEntityVariables(), 3, 0.0f, 0.0f, 0);
    generated::game::Entity handle(*virtualMachine, target.getEntityObject());
    const auto reference = handle.toValue(*virtualMachine);
    const std::array arguments{
        reference,
        makeBindingStringValue(*runtime.getStringType(), "registration snapshot")
    };
    const Interpreter interpreter(*virtualMachine);
    game->getCurrentContext()->reset(&ambient, &unrelated);
    const auto observation = interpreter.runFunction(runtime.getScriptFunctionId("installCollisionMessages"), arguments);
    BOOST_TEST(game->getCurrentContext()->getScene() == &ambient);
    const auto inspect = interpreter.createObjectReceiver(
        *runtime.getTypeByName("CollisionObservation")->asClassType(),
        observation.getValue().getObjectValue()
    );
    const auto* installed = target.getOnBeginCollision().get();
    BOOST_CHECK_THROW(target.setOnBeginCollision(
        virtualMachine->createClosure(&runtime, runtime.getScriptFunctionId("retainedBegin"))
    ), NomadException);
    BOOST_TEST(target.getOnBeginCollision().get() == installed);
    target.triggerBeginCollision(&counterpart, 2);
    BOOST_TEST(inspect->getMemberValue("stages").getValue().getStringValue() == "begin;mask2;");
    BOOST_TEST(inspect->getMemberValue("captured").getValue().getStringValue() == "registration snapshot");
    const auto snapshot = getBindingArrayValue(inspect->getMemberValue("other"));
    BOOST_TEST(snapshot->getCount() == 1U);
    target.triggerBeginCollision(nullptr, 4);
    BOOST_TEST(inspect->getMemberValue("stages").getValue().getStringValue() == "begin;mask2;begin;mask4;");
    BOOST_TEST(getBindingArrayValue(inspect->getMemberValue("other"))->getCount() == 0U);
    BOOST_TEST(snapshot->getCount() == 1U);
    BOOST_TEST(counterpart.getName() == "counterpart");
    BOOST_TEST(unrelated.getOpacity() == 1.0f);
    target.triggerEndCollision(&counterpart, 2);
    BOOST_TEST(inspect->getMemberValue("stages").getValue().getStringValue() ==
        "begin;mask2;begin;mask4;end;end2;");
    const auto finalStages = inspect->getMemberValue("stages");
    (void)interpreter.runFunction(runtime.getScriptFunctionId("clearCollisionMessages"), {&reference, 1});
    target.triggerBeginCollision(&counterpart, 6);
    target.triggerEndCollision(nullptr, 2);
    BOOST_TEST(inspect->getMemberValue("stages").getValue().getStringValue() ==
        finalStages.getValue().getStringValue());
}

BOOST_AUTO_TEST_CASE(explicit_entity_properties_target_their_receiver_and_preserve_native_state) {
    auto game = createGame();
    compileGameResources(runtime);
    compile("explicitEntityProperties", R"nomad(
fun changeEntityProperties target:Entity
    target.layer = 3
    target.text = "text through a reference"
    target.textColor = 0x11223344
    target.textWidth = 42.0
    target.textHeight = 24.0
    target.textLineSpacing = 2.0
    target.textX = -3.0
    target.textY = 5.0
    assert target.distanceMoved == 5.0
    assert target.hasMoved
end
)nomad");
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    Entity target(scene, game->getEntityVariables(), 1, 3.0f, 4.0f, 0);
    Entity ambient(scene, game->getEntityVariables(), 2, 0.0f, 0.0f, 0);
    target.setPreviousPosition(PointF{0.0f, 0.0f});
    target.setCircleBody(BodyType::Dynamic, 1.0f);
    const auto world = PhysicsWorldRef::adopt(new PhysicsWorld(0.0f, 0.0f));
    target.beforeSimulationUpdate(world);
    const PhysicsBodyRef body(target.getPhysicsBody());
    game->getCurrentContext()->reset(&scene, &ambient);
    const auto reference = generated::game::Entity(*virtualMachine, target.getEntityObject()).toValue(*virtualMachine);
    (void)Interpreter(*virtualMachine).runFunction(runtime.getScriptFunctionId("changeEntityProperties"), {&reference, 1});
    BOOST_TEST(target.getLayer() == 3);
    BOOST_TEST(target.getText() == "text through a reference");
    BOOST_TEST(target.getTextColor().rgba == 0x11223344U);
    BOOST_TEST(target.getTextWidth() == 42.0f);
    BOOST_TEST(target.getTextHeight() == 24.0f);
    BOOST_TEST(target.getTextLineSpacing() == 2.0f);
    BOOST_TEST(target.getTextX() == -3.0f);
    BOOST_TEST(target.getTextY() == 5.0f);
    BOOST_TEST(ambient.getText().empty());
    BOOST_TEST(ambient.getLayer() == 0);
    BOOST_TEST(game->getCurrentContext()->getThisEntity() == &ambient);
    const auto texture = game->getResources()->getTextures()->createTexture("reference-sprite", 4, 3);
    (void)game->getResources()->getSprites()->registerSprite(
        "reference",
        texture,
        Rectangle{0, 0, 4, 3},
        Rectangle{0, 0, 4, 3}
    );
    generated::game::Entity handle(*virtualMachine, target.getEntityObject());
    handle.setSpriteName(*virtualMachine, "reference");
    BOOST_TEST(handle.getSpriteName(*virtualMachine) == "reference");
    BOOST_TEST(handle.getSpriteWidth(*virtualMachine) == 4);
    BOOST_TEST(handle.getSpriteHeight(*virtualMachine) == 3);
    handle.setSpriteName(*virtualMachine, "missing-reference");
    BOOST_TEST(handle.getSpriteName(*virtualMachine) == "reference");
    BOOST_TEST(ambient.getSprite() == nullptr);
    target.beforeSimulationUpdate(world);
    BOOST_TEST(!body->getValid());
    BOOST_TEST(target.getPhysicsBody()->getValid());
}

BOOST_AUTO_TEST_CASE(collision_message_removal_stops_later_mask_handlers) {
    auto game = createGame();
    auto laterHandler = false;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "removeCollisionReceiver",
        [&](VirtualMachine*) {
            auto* context = game->getCurrentContext();
            context->getScene()->removeEntity(context->getThisEntity());
        },
        {},
        runtime.getVoidType(),
        ""
    ).isValid());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "markLaterCollisionHandler",
        [&](VirtualMachine*) { laterHandler = true; },
        {},
        runtime.getVoidType(),
        ""
    ).isValid());
    compile(
        "collisionRemoval",
        "fun installCollisionRemoval target:Entity\n"
        "target.onBeginCollision fun other\nremoveCollisionReceiver\nend\n"
        "target.onBeginCollisionWith 1 fun other\nmarkLaterCollisionHandler\nend\nend"
    );
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    scene.addEntity(std::make_unique<Entity>(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0));
    auto* entity = scene.getEntityById(1);
    const auto value = generated::game::Entity(*virtualMachine, entity->getEntityObject()).toValue(*virtualMachine);
    (void)Interpreter(*virtualMachine).runFunction(
        runtime.getScriptFunctionId("installCollisionRemoval"),
        {&value, 1}
    );
    BOOST_CHECK_THROW(entity->triggerBeginCollision(nullptr, 1), NomadException);
    BOOST_TEST(scene.getEntityById(1) == nullptr);
    BOOST_TEST(!laterHandler);
    game->getCurrentContext()->reset(nullptr, nullptr);
}

BOOST_AUTO_TEST_CASE(other_is_an_ordinary_parameter_without_an_ambient_context_or_api) {
    auto game = createGame();
    BOOST_TEST(runtime.getContextId("other").isInvalid());
    BOOST_TEST(runtime.getDynamicVariableId("other").isInvalid());
    for (auto id = runtime.getFirstDynamicVariableId(); id.isValid(); id = runtime.getNextDynamicVariableId(id)) {
        BOOST_TEST(!runtime.getDynamicVariableName(id).starts_with("other."));
    }

    for (auto index = NomadIndex{0}; index < runtime.getCallableCount(); ++index) {
        const auto* callable = runtime.getCallable(CallableId{static_cast<NomadId>(index)});
        if (callable != nullptr) {
            BOOST_TEST(!callable->getQualifiedName().starts_with("other."));
        }
    }

    const auto update = compile(
        "ordinaryOtherParameter",
        "params other:Entity[]\nfor entity in other\nentity.name = \"explicit\"\nend"
    );
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    Entity entity(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    executeEntityArrayFunction(*virtualMachine, update, {&entity});
    executeEntityArrayFunction(*virtualMachine, update, {});
    BOOST_TEST(entity.getName() == "explicit");
}

BOOST_AUTO_TEST_CASE(scene_layer_changes_recreate_body_resources_in_the_destination_world) {
    auto game = createGame();
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    auto movingOwner = std::make_unique<Entity>(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    auto anchorOwner = std::make_unique<Entity>(scene, game->getEntityVariables(), 2, 100.0f, 0.0f, 1);
    auto* moving = movingOwner.get();
    auto* anchor = anchorOwner.get();
    moving->setCircleBody(BodyType::Dynamic, 1.0f);
    anchor->setRectangleBody(BodyType::Static, 2.0f, 3.0f);
    scene.addEntity(std::move(movingOwner));
    scene.addEntity(std::move(anchorOwner));
    scene.update(game.get());
    const auto previous = PhysicsBodyRef(moving->getPhysicsBody());
    const auto sourceWorld = b2Body_GetWorld(previous->getBodyId());
    const auto targetWorld = b2Body_GetWorld(anchor->getPhysicsBody()->getBodyId());
    BOOST_TEST(b2StoreWorldId(sourceWorld) != b2StoreWorldId(targetWorld));
    moving->setLayer(1);
    scene.update(game.get());
    scene.update(game.get());
    const auto migrated = PhysicsBodyRef(moving->getPhysicsBody());
    BOOST_TEST(!previous->getValid());
    BOOST_TEST(b2StoreWorldId(b2Body_GetWorld(migrated->getBodyId())) == b2StoreWorldId(targetWorld));
    scene.removeEntity(moving);
    BOOST_TEST(!migrated->getValid());
    scene.update(game.get());
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_AUTO_TEST_SUITE(physics_resources)

BOOST_AUTO_TEST_CASE(physics_world_destruction_invalidates_bodies_despite_retained_references) {
    auto world = PhysicsWorldRef::adopt(new PhysicsWorld(0.0f, 0.0f));
    auto retained = world;
    const auto worldId = world->getWorldId();
    const auto definition = b2DefaultBodyDef();
    const auto bodyId = b2CreateBody(worldId, &definition);
    world.reset();
    BOOST_REQUIRE(b2World_IsValid(worldId));
    retained->destroy();
    BOOST_TEST(!retained->getValid());
    BOOST_TEST(!b2World_IsValid(worldId));
    BOOST_TEST(!b2Body_IsValid(bodyId));
    BOOST_CHECK_THROW(retained->step(0.0f), NomadException);
    BOOST_CHECK_THROW((void)retained->getWorldId(), NomadException);
    BOOST_CHECK_NO_THROW(retained->destroy());

    b2WorldId releasedWorld = {};
    b2BodyId releasedBody = {};
    {
        const auto finalReference = PhysicsWorldRef::adopt(new PhysicsWorld(0.0f, 0.0f));
        releasedWorld = finalReference->getWorldId();
        releasedBody = b2CreateBody(releasedWorld, &definition);
    }

    BOOST_TEST(!b2World_IsValid(releasedWorld));
    BOOST_TEST(!b2Body_IsValid(releasedBody));
}

BOOST_AUTO_TEST_CASE(physics_world_rejects_nonfinite_gravity_and_invalid_timesteps) {
    const auto invalid = std::numeric_limits<NomadFloat>::quiet_NaN();
    const auto infinite = std::numeric_limits<NomadFloat>::infinity();
    BOOST_CHECK_THROW((void)PhysicsWorld(invalid, 0.0f), NomadException);
    BOOST_CHECK_THROW((void)PhysicsWorld(0.0f, infinite), NomadException);
    PhysicsWorld world(0.0f, 0.0f);
    for (const auto timeStep : {-1.0f, invalid, infinite}) {
        BOOST_CHECK_THROW(world.step(timeStep), NomadException);
    }

    BOOST_CHECK_NO_THROW(world.step(0.0f));
    BOOST_TEST(world.getValid());
}

BOOST_AUTO_TEST_SUITE_END()

BOOST_FIXTURE_TEST_SUITE(module_game, ModuleGameFixture)

BOOST_AUTO_TEST_CASE(source_custom_events_use_open_members_and_synchronous_nomad_broadcasts) {
    NomadStringObject::createEmpty()->releaseRef();

    auto game = createGame();
    std::vector<NomadInteger> observed;
    VirtualMachine* expectedCaller = nullptr;
    Scene* expectedScene = nullptr;
    Entity* expectedEntity = nullptr;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "observeCustomEvent",
        [&](VirtualMachine* active) {
            BOOST_TEST(active == expectedCaller);
            const auto* context = game->getCurrentContext();
            BOOST_TEST(context->getScene() == expectedScene);
            BOOST_TEST(context->getThisEntity() == expectedEntity);
            BOOST_TEST(active->getFloatParameter(1) == 2.5f);
            observed.push_back(active->getIntegerParameter(0));
        },
        {
            defParameter("marker", runtime.getIntegerType(), ""),
            defParameter("value", runtime.getFloatType(), "")
        },
        runtime.getVoidType(),
        ""
    ).isValid());
    compile("customEventSources", R"nomad(
delegate CustomEvent value:float
fun assignCustomEvent target:Entity callback:CustomEvent
    target.customEvent = callback
end
fun assignSceneCustomEvent target:Scene callback:CustomEvent
    target.customEvent = callback
end
fun installCustomEvents first:Entity last:Entity target:Scene
    captured = "retained after installation"
    assignCustomEvent first fun value
        assert captured == "retained after installation"
        assignCustomEvent first fun nextValue
            observeCustomEvent 11 nextValue
        end
        observeCustomEvent 1 value
    end
    assignCustomEvent last fun value
        assert captured == "retained after installation"
        observeCustomEvent 3 value
    end
    assignSceneCustomEvent target fun value
        assert captured == "retained after installation"
        observeCustomEvent 100 value
    end
    captured = "changed after registration"
end
fun broadcastCustomEvent target:Scene value:float
    entities = target.select fun entity
        return true
    end
    for entity in entities
        callback = entity.customEvent
        if !CustomEvent.isEmpty callback
            CustomEvent.invoke value callback
        end
    end
end
fun invokeSceneCustomEvent target:Scene value:float
    callback = target.customEvent
    if !CustomEvent.isEmpty callback
        CustomEvent.invoke value callback
    end
end
fun clearCustomEvent target:Entity
    target.customEvent = CustomEvent.empty
end
fun installSelfCapturingCustomEvent target:Entity
    assignCustomEvent target fun value
        assert target.id > 0
    end
end
)nomad");
    runtime.initializeScripts();
    const auto objectsBeforeScenes = Runtime::getObjectCount();
    {
        Scene first(game.get(), 1);
        Scene second(game.get(), 2);
        for (auto index = NomadId{1}; index <= 3; ++index) {
            first.addEntity(std::make_unique<Entity>(
                first,
                game->getEntityVariables(),
                index,
                0.0f,
                0.0f,
                index == 1 ? 1 : 2
            ));
        }

        second.addEntity(std::make_unique<Entity>(
            second,
            game->getEntityVariables(),
            1,
            0.0f,
            0.0f,
            2
        ));
        expectedScene = &second;
        expectedEntity = second.getEntityById(1);
        game->getCurrentContext()->reset(expectedScene, expectedEntity);
        VirtualMachine caller(&runtime);
        expectedCaller = &caller;
        const Interpreter interpreter(caller);
        const auto scene = generated::game::Scene(caller, first.getSceneObject()).toValue(caller);
        const auto firstEntity = generated::game::Entity(
            caller, first.getEntityById(1)->getEntityObject()
        ).toValue(caller);
        const auto lastEntity = generated::game::Entity(
            caller, first.getEntityById(3)->getEntityObject()
        ).toValue(caller);
        const std::array broadcastArguments{
            scene, InterpreterValue(runtime.getFloatType(), RuntimeValue{NomadFloat{2.5f}})
        };
        const auto broadcast = [&] {
            (void)interpreter.runFunction(runtime.getScriptFunctionId("broadcastCustomEvent"), broadcastArguments);
        };
        broadcast();
        BOOST_TEST(observed.empty());
        {
            VirtualMachine producer(&runtime);
            const Interpreter installer(producer);
            const std::array arguments{firstEntity, lastEntity, scene};
            (void)installer.runFunction(runtime.getScriptFunctionId("installCustomEvents"), arguments);
        }

        broadcast();
        BOOST_TEST(observed == std::vector<NomadInteger>({1, 3}), boost::test_tools::per_element());
        observed.clear();
        broadcast();
        BOOST_TEST(observed == std::vector<NomadInteger>({11, 3}), boost::test_tools::per_element());
        observed.clear();
        (void)interpreter.runFunction(runtime.getScriptFunctionId("invokeSceneCustomEvent"), broadcastArguments);
        BOOST_TEST(observed == std::vector<NomadInteger>({100}), boost::test_tools::per_element());
        (void)interpreter.runFunction(runtime.getScriptFunctionId("clearCustomEvent"), {&lastEntity, 1});
        observed.clear();
        broadcast();
        BOOST_TEST(observed == std::vector<NomadInteger>({11}), boost::test_tools::per_element());
        (void)interpreter.runFunction(runtime.getScriptFunctionId("installSelfCapturingCustomEvent"), {&firstEntity, 1});
    }

    game->getCurrentContext()->reset(nullptr, nullptr);
    BOOST_TEST(Runtime::getObjectCount() == objectsBeforeScenes);
}

BOOST_AUTO_TEST_CASE(sound_effect_controls_require_source_declarations) {
    auto game = Game::createForRuntime(&runtime, options, true);
    for (const auto* name : {"game.audio.pauseAll", "game.audio.resumeAll", "game.audio.stopAll"}) {
        BOOST_TEST(runtime.getNativeFunction(name) == nullptr);
    }

    game->setVirtualMachine(*virtualMachine);
    compileGameEntity(runtime);
    game->registerFontFunctions();
    for (const auto* name : {"game.audio.pauseAll", "game.audio.resumeAll", "game.audio.stopAll"}) {
        const auto* function = runtime.getNativeFunction(name);
        BOOST_REQUIRE(function != nullptr);
        BOOST_TEST(function->getParameters().empty());
        BOOST_TEST(function->getReturnType() == runtime.getVoidType());
        BOOST_CHECK_NO_THROW((void)function->getFn());
    }
}

BOOST_AUTO_TEST_CASE(music_controls_require_source_declarations) {
    auto game = Game::createForRuntime(&runtime, options, true);
    for (const auto* name : {
        "game.music.play", "game.music.playOnce", "game.music.playThen",
        "game.music.pause", "game.music.resume", "game.music.stop"
    }) {
        BOOST_TEST(runtime.getNativeFunction(name) == nullptr);
    }

    game->setVirtualMachine(*virtualMachine);
    compileGameEntity(runtime);
    game->registerFontFunctions();
    for (const auto* name : {
        "game.music.play", "game.music.playOnce", "game.music.playThen",
        "game.music.pause", "game.music.resume", "game.music.stop"
    }) {
        const auto* function = runtime.getNativeFunction(name);
        BOOST_REQUIRE(function != nullptr);
        BOOST_TEST(function->getReturnType() == runtime.getVoidType());
        BOOST_CHECK_NO_THROW((void)function->getFn());
    }

    const auto* playThen = runtime.getNativeFunction("game.music.playThen");
    BOOST_REQUIRE(playThen != nullptr);
    BOOST_REQUIRE(playThen->getParameters().size() == 2U);
    BOOST_TEST(playThen->getParameters()[0].type == runtime.getStringType());
    BOOST_TEST(playThen->getParameters()[1].type == runtime.getTypeByName("AudioCompletion"));
}

BOOST_AUTO_TEST_CASE(game_native_api_is_registered_under_hubs)
{
    auto game = createGame();

    for (const auto* hubName : {
        "game",
        "game.audio",
        "game.music",
        "game.debug",
        "game.debug.console",
    }) {
        BOOST_TEST(runtime.getHubId(hubName).isValid());
    }

    BOOST_TEST(runtime.getHubId("game.inventory").isInvalid());
    BOOST_TEST(runtime.getHubId("game.settings").isInvalid());
    BOOST_TEST(runtime.getHubId("game.debug.draw").isInvalid());
    BOOST_TEST(runtime.getHubProperty("game.debug.draw.visible") == nullptr);
    for (const auto* name : {
        "game.inventory.save", "game.inventory.load", "game.inventory.saveExists",
        "game.settings.save", "game.settings.load"
    }) {
        BOOST_TEST_CONTEXT(name) {
            BOOST_TEST(runtime.getFunctionId(name).isInvalid());
        }
    }

    const auto* gameHub = runtime.getHub(runtime.getHubId("game"));
    BOOST_REQUIRE(gameHub != nullptr);
    for (const auto* name : {"clearColor", "name", "organization", "volume"}) {
        const auto qualifiedName = "game." + NomadString(name);
        const auto* member = gameHub->getMember(name);
        BOOST_REQUIRE(member != nullptr);
        const auto* property = runtime.getHubProperty(qualifiedName);
        BOOST_REQUIRE(property != nullptr);
        BOOST_TEST(std::holds_alternative<PropertyId>(*member));
        BOOST_TEST(std::get<PropertyId>(*member) == property->getId());
        BOOST_TEST(runtime.getDynamicVariableId(qualifiedName).isInvalid());
    }

    const auto* createSceneMember = gameHub->getMember("createScene");
    BOOST_REQUIRE(createSceneMember != nullptr);
    BOOST_TEST(std::holds_alternative<HubFunctions>(*createSceneMember));

    const auto* sceneType = runtime.getTypeByName("Scene")->asClassType();
    BOOST_REQUIRE(sceneType != nullptr);
    for (const auto* name : {"cameraX", "cameraY", "name", "tint", "z"}) {
        BOOST_TEST(runtime.getDynamicVariableId("scene." + NomadString(name)).isInvalid());
    }

    for (const auto* name : {"name", "tint", "z"}) {
        BOOST_REQUIRE(sceneType->getVariable(name) != nullptr);
    }

    BOOST_TEST(sceneType->getVariable("tint")->getValueType() == runtime.getTypeByName("Color"));
    for (const auto* name : {"cameraX", "cameraY"}) {
        const auto* property = sceneType->getProperty(name);
        BOOST_REQUIRE(property != nullptr);
        BOOST_TEST(property->hasGetterCallable());
        BOOST_TEST(property->hasSetterCallable());
    }

    const auto* cameraFollow = sceneType->getMethod("cameraFollow");
    BOOST_REQUIRE(cameraFollow != nullptr);
    BOOST_TEST(cameraFollow->getReturnType() == runtime.getVoidType());
    BOOST_REQUIRE(cameraFollow->getParameters().size() == 1U);
    BOOST_TEST(cameraFollow->getParameters()[0].type == runtime.getIntegerType());
    const auto* setCameraPosition = sceneType->getMethod("setCameraPosition");
    BOOST_REQUIRE(setCameraPosition != nullptr);
    BOOST_TEST(setCameraPosition->getReturnType() == runtime.getVoidType());
    BOOST_REQUIRE(setCameraPosition->getParameters().size() == 2U);
    BOOST_TEST(setCameraPosition->getParameters()[0].type == runtime.getFloatType());
    BOOST_TEST(setCameraPosition->getParameters()[1].type == runtime.getFloatType());
    BOOST_TEST(runtime.getNativeFunctionId("scene.camera.follow").isInvalid());
    BOOST_TEST(runtime.getNativeFunctionId("scene.camera.setPosition").isInvalid());

    const auto* audioHub = runtime.getHub(runtime.getHubId("game.audio"));
    BOOST_REQUIRE(audioHub != nullptr);
    for (const auto* name : {"pauseAutomatically", "volume"}) {
        const auto qualifiedName = "game.audio." + NomadString(name);
        const auto* member = audioHub->getMember(name);
        BOOST_REQUIRE(member != nullptr);
        const auto* property = runtime.getHubProperty(qualifiedName);
        BOOST_REQUIRE(property != nullptr);
        BOOST_TEST(std::holds_alternative<PropertyId>(*member));
        BOOST_TEST(std::get<PropertyId>(*member) == property->getId());
        BOOST_TEST(runtime.getDynamicVariableId(qualifiedName).isInvalid());
    }

    for (const auto* name : {"pauseAll", "resumeAll", "stopAll"}) {
        const auto* member = audioHub->getMember(name);
        BOOST_REQUIRE(member != nullptr);
        BOOST_TEST(std::holds_alternative<HubFunctions>(*member));
    }

    const auto* musicHub = runtime.getHub(runtime.getHubId("game.music"));
    BOOST_REQUIRE(musicHub != nullptr);
    for (const auto* name : {"looping", "pauseAutomatically", "paused", "playing", "volume"}) {
        const auto qualifiedName = "game.music." + NomadString(name);
        const auto* member = musicHub->getMember(name);
        BOOST_REQUIRE(member != nullptr);
        const auto* property = runtime.getHubProperty(qualifiedName);
        BOOST_REQUIRE(property != nullptr);
        BOOST_TEST(std::holds_alternative<PropertyId>(*member));
        BOOST_TEST(std::get<PropertyId>(*member) == property->getId());
        BOOST_TEST(runtime.getDynamicVariableId(qualifiedName).isInvalid());
        const auto writable = NomadStringView(name) == "volume" || NomadStringView(name) == "pauseAutomatically";
        BOOST_TEST(property->hasSetterCallable() == writable);
    }

    for (const auto* name : {"play", "playOnce", "playThen", "pause", "resume", "stop"}) {
        const auto* member = musicHub->getMember(name);
        BOOST_REQUIRE(member != nullptr);
        BOOST_TEST(std::holds_alternative<HubFunctions>(*member));
    }

    for (const auto* qualifiedName : {
        "game.debug.console.scale", "game.debug.console.visible", "game.debug.draw"
    }) {
        const auto* property = runtime.getHubProperty(qualifiedName);
        BOOST_REQUIRE(property != nullptr);
        const auto* hub = property->getDeclaringHub();
        BOOST_REQUIRE(hub != nullptr);
        const auto name = NomadString(qualifiedName).substr(NomadString(qualifiedName).rfind('.') + 1);
        const auto* member = hub->getMember(name);
        BOOST_REQUIRE(member != nullptr);
        BOOST_TEST(std::holds_alternative<PropertyId>(*member));
        BOOST_TEST(std::get<PropertyId>(*member) == property->getId());
        BOOST_TEST(property->hasSetterCallable());
        BOOST_TEST(runtime.getDynamicVariableId(qualifiedName).isInvalid());
    }

    const auto* loadAudioMember = gameHub->getMember("loadAudio");
    BOOST_REQUIRE(loadAudioMember != nullptr);
    BOOST_TEST(std::holds_alternative<HubFunctions>(*loadAudioMember));
    BOOST_TEST(audioHub->getMember("load") == nullptr);

    BOOST_TEST(runtime.getContextId("inventory").isInvalid());
    BOOST_TEST(runtime.getContextId("settings").isInvalid());
    BOOST_TEST(runtime.getVariableContextIdByPrefix("game.inventory.gold").isInvalid());

    const auto declarationFunctionId = compile(
        "declareGameDataHubs",
        "hub game.inventory\n"
        "fun save\n"
        "return 42\n"
        "end\n"
        "end\n"
        "hub game.settings\n"
        "fun save\n"
        "return 7\n"
        "end\n"
        "end"
    );
    BOOST_TEST(declarationFunctionId.isValid());

    const auto* inventoryHub = runtime.getHub(runtime.getHubId("game.inventory"));
    BOOST_REQUIRE(inventoryHub != nullptr);
    const auto* inventorySaveMember = inventoryHub->getMember("save");
    BOOST_REQUIRE(inventorySaveMember != nullptr);
    BOOST_TEST(std::holds_alternative<HubFunctions>(*inventorySaveMember));
    RuntimeValue result;
    virtualMachine->executeFunction(runtime.getScriptFunctionId("game.inventory.save"), {}, result);
    BOOST_TEST(result.getIntegerValue() == 42);

    const auto* settingsHub = runtime.getHub(runtime.getHubId("game.settings"));
    BOOST_REQUIRE(settingsHub != nullptr);
    const auto* settingsSaveMember = settingsHub->getMember("save");
    BOOST_REQUIRE(settingsSaveMember != nullptr);
    BOOST_TEST(std::holds_alternative<HubFunctions>(*settingsSaveMember));
    virtualMachine->executeFunction(runtime.getScriptFunctionId("game.settings.save"), {}, result);
    BOOST_TEST(result.getIntegerValue() == 7);
}

BOOST_AUTO_TEST_CASE(borrowed_runtime_remains_usable_after_game_destruction)
{
    auto game = createGame();
    BOOST_TEST(game->getRuntime() == &runtime);
    game.reset();

    const auto functionId = compile("afterGame", "return 42\n");
    RuntimeValue result;
    virtualMachine->executeFunction(functionId, {}, result);
    BOOST_TEST(result.getIntegerValue() == 42);
}

BOOST_AUTO_TEST_CASE(current_scene_returns_stable_references_and_methods_use_their_receiver) {
    auto* game = createHubOwnedGame();
    const Interpreter interpreter(*virtualMachine);
    BOOST_TEST(runtime.getFunctionId("game.entity").isInvalid());
    BOOST_TEST(runtime.getFunctionId("game.scene").isInvalid());

    runtime.initializeScripts();
    Scene first(game, 1);
    Scene second(game, 2);
    first.addEntity(std::make_unique<Entity>(
        first,
        game->getEntityVariables(),
        1,
        0.0f,
        0.0f,
        0
    ));
    second.addEntity(std::make_unique<Entity>(
        second,
        game->getEntityVariables(),
        1,
        0.0f,
        0.0f,
        0
    ));
    game->getCurrentContext()->reset(&first, nullptr);
    const auto firstReference = generated::game::Scene(*virtualMachine, first.getSceneObject()).toValue(*virtualMachine);
    const auto alias = firstReference;
    BOOST_TEST(firstReference.getValue().getObjectValue() == alias.getValue().getObjectValue());
    BOOST_TEST(firstReference.getValue().getObjectValue() == first.getSceneObject());

    game->getCurrentContext()->reset(&second, nullptr);
    const auto secondReference = generated::game::Scene(*virtualMachine, second.getSceneObject()).toValue(*virtualMachine);
    BOOST_TEST(firstReference.getValue().getObjectValue() != secondReference.getValue().getObjectValue());
    const auto pauseId = compile("pauseSceneReference", "params target:Scene\ntarget.pauseAll");
    runtime.initializeScripts();
    virtualMachine->executeFunction(pauseId, {firstReference.getValue()});
    BOOST_TEST(first.getEntityById(1)->isPaused());
    BOOST_TEST(!second.getEntityById(1)->isPaused());
    BOOST_TEST(game->getCurrentContext()->getScene() == &second);

    const auto unpause = runtime.resolveMethod(firstReference.getType(), "unpauseAll", {});
    BOOST_REQUIRE(unpause.isResolved());
    (void)interpreter.runObjectMethod(firstReference, unpause.id, {});
    BOOST_TEST(!first.getEntityById(1)->isPaused());
    BOOST_TEST(runtime.getNativeFunctionId("scene.pauseAll").isInvalid());
    BOOST_TEST(runtime.getNativeFunctionId("scene.unpauseAll").isInvalid());
    BOOST_TEST(runtime.getNativeFunctionId("scene.onUpdate").isInvalid());
    BOOST_TEST(runtime.getNativeFunctionId("scene.onPostUpdate").isInvalid());
    BOOST_TEST(runtime.getDynamicVariableId("scene.camera.x").isInvalid());
    BOOST_TEST(runtime.getDynamicVariableId("scene.camera.y").isInvalid());
}

BOOST_AUTO_TEST_CASE(scene_references_expire_after_queued_removal_and_game_destruction) {
    auto* game = createHubOwnedGame();
    const auto firstInitializer = compile("initializeFirstScene", "params target:Scene\nglobal.firstScene = target");
    const auto secondInitializer = compile("initializeSecondScene", "params target:Scene\nglobal.secondScene = target");
    compile("readSceneIdentity", "fun readSceneId target:Scene\nreturn target.id\nend\n");
    runtime.initializeScripts();
    const auto firstId = game->createScene("first", virtualMachine->createClosure(&runtime, firstInitializer));
    const auto secondId = game->createScene("second", virtualMachine->createClosure(&runtime, secondInitializer));
    auto polls = 0;
    game->setExitHandler({}, [&] {

        return ++polls > 16 ||
            (game->getSceneById(firstId) != nullptr && game->getSceneById(secondId) != nullptr);
    });
    game->run();
    BOOST_REQUIRE(game->getSceneById(firstId) != nullptr);
    BOOST_REQUIRE(game->getSceneById(secondId) != nullptr);

    RuntimeValue firstValue;
    RuntimeValue secondValue;
    runtime.getContextVariableValue(runtime.getContextVariableId("global.firstScene"), firstValue);
    runtime.getContextVariableValue(runtime.getContextVariableId("global.secondScene"), secondValue);
    const auto* type = runtime.getTypeByName("Scene");
    const InterpreterValue firstReference(type, firstValue);
    const InterpreterValue secondReference(type, secondValue);
    generated::game::Scene firstHandle(*virtualMachine, firstValue.getObjectValue());
    generated::game::Scene secondHandle(*virtualMachine, secondValue.getObjectValue());
    const Interpreter interpreter(*virtualMachine);
    const auto idSnapshot = firstHandle.getId(*virtualMachine);
    BOOST_TEST(idSnapshot == firstId);
    BOOST_TEST(secondHandle.getId(*virtualMachine) == secondId);
    auto* secondScene = game->getSceneById(secondId);
    game->getCurrentContext()->reset(secondScene, nullptr);
    BOOST_TEST(interpreter.runFunction(
        runtime.getScriptFunctionId("readSceneId"),
        {&firstReference, 1}
    ).getValue().getIntegerValue() == firstId);
    BOOST_TEST(game->getCurrentContext()->getScene() == secondScene);
    InterpreterContext inspection(interpreter);
    inspection.setVariable("target", type, secondValue);
    BOOST_REQUIRE(interpreter.execute("target.id", inspection));
    BOOST_TEST(inspection.getResult()->getValue().getIntegerValue() == secondId);
    const auto remove = runtime.resolveMethod(type, "removeSelf", {});
    const auto pause = runtime.resolveMethod(type, "pauseAll", {});
    BOOST_REQUIRE(remove.isResolved());
    BOOST_REQUIRE(pause.isResolved());
    (void)interpreter.runObjectMethod(firstReference, remove.id, {});
    (void)interpreter.runObjectMethod(firstReference, pause.id, {});
    BOOST_TEST(game->getSceneById(firstId) != nullptr);

    polls = 0;
    game->setExitHandler({}, [&] {

        return ++polls > 16 || game->getSceneById(firstId) == nullptr;
    });
    game->run();
    BOOST_TEST(game->getSceneById(firstId) == nullptr);
    BOOST_TEST(game->getSceneById(secondId) != nullptr);
    const auto reportsRemovedScene = [](const NomadException& error) {

        return NomadString(error.what()).find("Scene is no longer available") != NomadString::npos;
    };
    BOOST_CHECK_EXCEPTION(
        (void)interpreter.runObjectMethod(firstReference, pause.id, {}),
        NomadException,
        reportsRemovedScene
    );
    const generated::game::Entity_OnCreation unboundInitializer(*virtualMachine);
    BOOST_CHECK_EXCEPTION(
        firstHandle.invokeCreateEntity(*virtualMachine, 0.0f, 0.0f, 0, unboundInitializer),
        NomadException,
        reportsRemovedScene
    );
    BOOST_CHECK_EXCEPTION(
        firstHandle.invokeCreateEntityByName(*virtualMachine, "missing.entity", 0.0f, 0.0f, 0),
        NomadException,
        reportsRemovedScene
    );
    BOOST_CHECK_EXCEPTION(
        firstHandle.invokeCreateTextByNameEntity(*virtualMachine, "missing.entity", 0.0f, 0.0f, 0, "text"),
        NomadException,
        reportsRemovedScene
    );
    const auto reportsMissingStoredState = [](const NomadException& error) {

        return NomadStringView(error.what()).find("Type wrapper: object receiver has no field storage") !=
            NomadStringView::npos;
    };
    const auto reportsMissingComputedState = [](const NomadException& error) {

        return NomadStringView(error.what()).find("Stored property receiver has no matching field storage") !=
            NomadStringView::npos;
    };
    const generated::game::Scene_OnUpdate emptyLifecycle(*virtualMachine);
    BOOST_CHECK_EXCEPTION(
        firstHandle.invokeOnUpdate(*virtualMachine, emptyLifecycle),
        NomadException,
        reportsMissingComputedState
    );
    BOOST_TEST(idSnapshot == firstId);
    BOOST_CHECK_EXCEPTION((void)firstHandle.getId(*virtualMachine), NomadException, reportsMissingStoredState);
    BOOST_CHECK_EXCEPTION((void)firstHandle.getName(*virtualMachine), NomadException, reportsMissingStoredState);
    BOOST_CHECK_EXCEPTION(
        firstHandle.setTint(*virtualMachine, generated::game::Color::create(*virtualMachine, 0)),
        NomadException,
        reportsMissingStoredState
    );
    BOOST_CHECK_EXCEPTION((void)firstHandle.getCameraX(*virtualMachine), NomadException, reportsMissingComputedState);
    BOOST_CHECK_EXCEPTION(
        firstHandle.invokeSetCameraPosition(*virtualMachine, 0.0f, 0.0f),
        NomadException,
        reportsMissingComputedState
    );
    (void)interpreter.runObjectMethod(secondReference, pause.id, {});
    generated::game::GameHubInstance<Game>::getInstance(runtime).shutdown();
    BOOST_CHECK_EXCEPTION(
        (void)interpreter.runObjectMethod(secondReference, pause.id, {}),
        NomadException,
        reportsRemovedScene
    );
    BOOST_CHECK_EXCEPTION((void)secondHandle.getZ(*virtualMachine), NomadException, reportsMissingStoredState);
    BOOST_CHECK_EXCEPTION(
        secondHandle.invokeOnPostUpdate(*virtualMachine, emptyLifecycle),
        NomadException,
        reportsMissingComputedState
    );
    BOOST_CHECK_EXCEPTION((void)secondHandle.getId(*virtualMachine), NomadException, reportsMissingStoredState);
    BOOST_CHECK_EXCEPTION(secondHandle.setCameraY(*virtualMachine, 0.0f), NomadException, reportsMissingComputedState);
    BOOST_CHECK_EXCEPTION(
        secondHandle.invokeCameraFollow(*virtualMachine, 1),
        NomadException,
        reportsMissingComputedState
    );
}

BOOST_AUTO_TEST_CASE(entity_update_messages_use_each_selected_receiver_and_preserve_registration_captures) {
    auto game = createGame();
    compile("selectedUpdateReceivers", R"nomad(
class UpdateRequester
    name = "requester"
    value = 17
    x = 100.0
    fun install target:Entity label:string
        requester = this
        target.onUpdate fun
            this.x = this.x + 1.0
            this.name = label
            requester.value = requester.value + 1
        end
        label = "changed after registration"
    end
end
fun installRequestedUpdate target:Entity label:string
    requester = new UpdateRequester
    requester.install target label
    return requester
end
)nomad");
    runtime.initializeScripts();
    Scene firstScene(game.get(), 1);
    Scene secondScene(game.get(), 2);
    Entity first(firstScene, game->getEntityVariables(), 7, 0.0f, 0.0f, 0);
    Entity second(secondScene, game->getEntityVariables(), 7, 10.0f, 0.0f, 0);
    const generated::game::Entity target(*virtualMachine, first.getEntityObject());
    const std::array arguments{
        target.toValue(*virtualMachine),
        makeBindingStringValue(*runtime.getStringType(), "captured")
    };
    const Interpreter interpreter(*virtualMachine);
    game->getCurrentContext()->reset(&secondScene, &second);
    const auto value = interpreter.runFunction(runtime.getScriptFunctionId("installRequestedUpdate"), arguments);
    BOOST_TEST(game->getCurrentContext()->getScene() == &secondScene);
    BOOST_TEST(game->getCurrentContext()->getThisEntity() == &second);
    first.update(&firstScene);
    BOOST_TEST(first.getX() == 1.0f);
    BOOST_TEST(first.getName() == "captured");
    BOOST_TEST(second.getX() == 10.0f);
    second.setOnUpdate(first.getOnUpdate());
    second.update(&secondScene);
    BOOST_TEST(first.getX() == 1.0f);
    BOOST_TEST(second.getX() == 11.0f);
    BOOST_TEST(second.getName() == "captured");
    const auto requester = interpreter.createObjectReceiver(
        *runtime.getTypeByName("UpdateRequester")->asClassType(), value.getValue().getObjectValue()
    );
    BOOST_TEST(requester->getMemberValue("value").getValue().getIntegerValue() == 19);
    BOOST_TEST(requester->getMemberValue("x").getValue().getFloatValue() == 100.0f);
    BOOST_TEST(requester->getMemberValue("name").getValue().getStringValue() == "requester");
    game->getCurrentContext()->reset(nullptr, nullptr);
}

BOOST_AUTO_TEST_CASE(native_entity_update_callbacks_replace_clear_and_propagate_errors) {
    auto game = createGame();
    std::vector<NomadInteger> stages;
    Entity* firstEntity = nullptr;
    Entity* secondEntity = nullptr;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "recordEntityUpdate",
        [&](VirtualMachine* active) {
            const auto stage = active->getIntegerParameter(0);
            const auto* expected = stage == 9 ? secondEntity : firstEntity;
            BOOST_TEST(active == virtualMachine.get());
            BOOST_TEST(game->getCurrentContext()->getScene() == expected->getScene());
            BOOST_TEST(game->getCurrentContext()->getThisEntity() == expected);
            stages.push_back(stage);
            if (stage == 80) {
                active->fault("Expected Entity update failure");
            }
        },
        {defParameter("stage", runtime.getIntegerType(), "")},
        runtime.getVoidType(),
        ""
    ).isValid());
    compile("replacingEntityUpdate", R"nomad(
fun installReplacingEntityUpdate target:Entity
    target.onUpdate fun
        recordEntityUpdate 1
        target.onUpdate fun
            recordEntityUpdate 2
            target.onUpdate Entity.OnUpdate.empty
            recordEntityUpdate 3
        end
        recordEntityUpdate 4
    end
end
fun keepEntityUpdate callback:game.EntityCallback
    return callback
end
fun keepEntityUpdateMessage callback:Entity.OnUpdate
    return callback
end
fun beforeReplacingEntityUpdate target:Entity
    return keepEntityUpdate fun
        recordEntityUpdate 6
        target.onUpdate fun
            recordEntityUpdate 5
        end
    end
end
fun nativeEntityUpdate
    return keepEntityUpdateMessage fun
        recordEntityUpdate 9
    end
end
fun failingEntityUpdate
    return keepEntityUpdateMessage fun
        recordEntityUpdate 80
    end
end
fun afterEntityFailure
    recordEntityUpdate 7
end
fun legacyEntityUpdate
end
fun legacyEntityArgument target:Entity
end
)nomad");
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    auto first = std::make_unique<Entity>(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    Entity second(scene, game->getEntityVariables(), 2, 0.0f, 0.0f, 0);
    firstEntity = first.get();
    secondEntity = &second;
    scene.addEntity(std::move(first));
    const generated::game::Entity target(*virtualMachine, firstEntity->getEntityObject());
    const auto reference = target.toValue(*virtualMachine);
    const Interpreter interpreter(*virtualMachine);
    (void)interpreter.runFunction(
        runtime.getScriptFunctionId("installReplacingEntityUpdate"),
        {&reference, 1}
    );
    const auto* installed = firstEntity->getOnUpdate().get();
    for (const auto* name : {"legacyEntityUpdate", "legacyEntityArgument"}) {
        BOOST_CHECK_THROW(
            firstEntity->setOnUpdate(virtualMachine->createClosure(&runtime, runtime.getScriptFunctionId(name))),
            NomadException
        );
        BOOST_TEST(firstEntity->getOnUpdate().get() == installed);
    }

    firstEntity->update(&scene);
    BOOST_TEST(stages == std::vector<NomadInteger>({1, 4}), boost::test_tools::per_element());
    firstEntity->update(&scene);
    firstEntity->update(&scene);
    BOOST_TEST(stages == std::vector<NomadInteger>({1, 4, 2, 3}), boost::test_tools::per_element());
    BOOST_TEST(firstEntity->getOnUpdate().get() == nullptr);
    const auto before = interpreter.runFunction(
        runtime.getScriptFunctionId("beforeReplacingEntityUpdate"),
        {&reference, 1}
    );
    firstEntity->addSystemBeforeUpdate("replace", ClosureRef(before.getValue().asObject<Closure>()));
    firstEntity->update(&scene);
    BOOST_TEST(stages == std::vector<NomadInteger>({1, 4, 2, 3, 6, 5}), boost::test_tools::per_element());
    firstEntity->removeSystem("replace");
    firstEntity->setOnUpdate({});
    const auto nativeUpdate = interpreter.runFunction(runtime.getScriptFunctionId("nativeEntityUpdate"), {});
    second.setOnUpdate(ClosureRef(nativeUpdate.getValue().asObject<Closure>()));
    second.update(&scene);
    BOOST_TEST(stages.back() == 9);
    second.setOnUpdate({});
    second.update(&scene);
    BOOST_TEST(stages.back() == 9);
    const auto failingUpdate = interpreter.runFunction(runtime.getScriptFunctionId("failingEntityUpdate"), {});
    firstEntity->setOnUpdate(ClosureRef(failingUpdate.getValue().asObject<Closure>()));
    firstEntity->addSystemAfterUpdate(
        "after",
        virtualMachine->createClosure(&runtime, runtime.getScriptFunctionId("afterEntityFailure"))
    );
    const auto frame = scene.getFrameNumber();
    BOOST_CHECK_EXCEPTION(
        scene.update(game.get()),
        NomadException,
        [](const NomadException& error) {
            return NomadStringView(error.what()).find("Expected Entity update failure") != NomadStringView::npos;
        }
    );
    BOOST_TEST(scene.getFrameNumber() == frame);
    BOOST_TEST(stages.back() == 80);
    BOOST_TEST(std::ranges::count(stages, NomadInteger{7}) == 0);
    game->getCurrentContext()->reset(nullptr, nullptr);
}

BOOST_AUTO_TEST_CASE(entity_update_messages_reject_receivers_removed_before_later_update_phases) {
    auto game = createGame();
    auto afterUpdate = false;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "removeUpdatedEntity",
        [&](VirtualMachine*) {
            auto* context = game->getCurrentContext();
            context->getScene()->removeEntity(context->getThisEntity());
        },
        {},
        runtime.getVoidType(),
        ""
    ).isValid());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "markRemovedEntityAfterUpdate",
        [&](VirtualMachine*) { afterUpdate = true; },
        {},
        runtime.getVoidType(),
        ""
    ).isValid());
    compile(
        "removedUpdateReceiver",
        "fun installRemovalUpdate target:Entity\n"
        "target.onUpdate fun\nremoveUpdatedEntity\nend\nend\n"
        "fun afterRemovedEntityUpdate\nmarkRemovedEntityAfterUpdate\nend\n"
    );
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    scene.addEntity(std::make_unique<Entity>(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0));
    auto* entity = scene.getEntityById(1);
    BOOST_REQUIRE(entity != nullptr);
    const generated::game::Entity target(*virtualMachine, entity->getEntityObject());
    const auto value = target.toValue(*virtualMachine);
    (void)Interpreter(*virtualMachine).runFunction(
        runtime.getScriptFunctionId("installRemovalUpdate"), {&value, 1}
    );
    entity->addSystemAfterUpdate(
        "after", virtualMachine->createClosure(&runtime, runtime.getScriptFunctionId("afterRemovedEntityUpdate"))
    );
    const auto frame = scene.getFrameNumber();
    BOOST_CHECK_EXCEPTION(
        scene.update(game.get()),
        NomadException,
        [](const NomadException& error) {
            return NomadString{error.what()}.find("Entity is no longer available") != NomadString::npos;
        }
    );
    BOOST_TEST(scene.getEntityById(1) == nullptr);
    BOOST_TEST(!afterUpdate);
    BOOST_TEST(scene.getFrameNumber() == frame);
    game->getCurrentContext()->reset(nullptr, nullptr);
}

BOOST_AUTO_TEST_CASE(native_entity_update_callbacks_use_source_storage_and_release_self_captures) {
    auto game = createGame();
    compileObjectScript(
        "Entity",
        "entities.updateStorage",
        "class EntityUpdateCounter\ncount = 0\nend\n"
        "this.updateCounter = new EntityUpdateCounter\n"
        "fun createUpdateState\n"
        "target = new Entity 73 0.0 0.0\ncounter = new EntityUpdateCounter\n"
        "target.updateCounter = counter\n"
        "target.onUpdate fun\ncounter.count = counter.count + 1\nend\n"
        "return target\nend\n"
        "fun invokeStoredUpdate\n"
        "this.onUpdateCallback.invoke this\nreturn this.updateCounter.count\nend\n"
        "fun retainUpdateOwner\n"
        "owner = this\ncounter = new EntityUpdateCounter\nthis.updateCounter = counter\n"
        "this.onUpdate fun\nassert owner.id > 0\ncounter.count = counter.count + 1\nend\nend"
    );
    runtime.initializeScripts();
    const auto* type = runtime.getTypeByName("Entity")->asClassType();
    const auto create = runtime.resolveMethod(type, "createUpdateState", {});
    const auto invoke = runtime.resolveMethod(type, "invokeStoredUpdate", {});
    const auto retain = runtime.resolveMethod(type, "retainUpdateOwner", {});
    BOOST_REQUIRE(create.isResolved());
    BOOST_REQUIRE(invoke.isResolved());
    BOOST_REQUIRE(retain.isResolved());
    const Interpreter interpreter(*virtualMachine);
    {
        const auto value = interpreter.runFunction(create.id, {});
        BOOST_REQUIRE(value.getValue().getObjectValue()->asScriptObject() != nullptr);
        BOOST_TEST(interpreter.runObjectMethod(value, invoke.id, {}).getValue().getIntegerValue() == 1);
        BOOST_TEST(interpreter.runObjectMethod(value, invoke.id, {}).getValue().getIntegerValue() == 2);
    }

    Scene scene(game.get(), 1);
    const auto objectsBeforeEntity = Runtime::getObjectCount();
    {
        auto entity = std::make_unique<Entity>(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
        const generated::game::Entity retained(*virtualMachine, entity->getEntityObject());
        const auto reference = retained.toValue(*virtualMachine);
        (void)interpreter.runObjectMethod(reference, retain.id, {});
        BOOST_TEST(entity->getOnUpdate().get() != nullptr);
        entity->update(&scene);
        entity.reset();
        BOOST_TEST(Runtime::getObjectCount() == objectsBeforeEntity + 1);
        BOOST_CHECK_THROW((void)retained.getOnUpdateCallback(*virtualMachine), NomadException);
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBeforeEntity);
    game->getCurrentContext()->reset(nullptr, nullptr);
}

BOOST_AUTO_TEST_CASE(native_scene_lifecycle_callbacks_use_selected_receivers_and_registration_captures) {
    auto game = createGame();
    compile("selectedSceneUpdateReceivers", R"nomad(
class SceneUpdateRequester
    value = 17
    z = 100
    fun install target:Scene label:string
        requester = this
        target.onUpdate fun
            this.z = this.z + 1
            this.name = label
            requester.value = requester.value + 1
        end
        target.onPostUpdate fun
            this.z = this.z + 10
        end
        label = "changed after registration"
    end
end
fun installRequestedSceneUpdate target:Scene label:string
    requester = new SceneUpdateRequester
    requester.install target label
    return requester
end
)nomad");
    runtime.initializeScripts();
    Scene first(game.get(), 1);
    Scene second(game.get(), 2);
    second.setZ(20);
    const auto target = generated::game::Scene(*virtualMachine, first.getSceneObject()).toValue(*virtualMachine);
    const std::array arguments{
        target,
        makeBindingStringValue(*runtime.getStringType(), "captured")
    };
    const Interpreter interpreter(*virtualMachine);
    game->getCurrentContext()->reset(&second, nullptr);
    const auto value = interpreter.runFunction(runtime.getScriptFunctionId("installRequestedSceneUpdate"), arguments);
    BOOST_TEST(game->getCurrentContext()->getScene() == &second);
    first.update(game.get());
    BOOST_TEST(first.getZ() == 11);
    BOOST_TEST(first.getName() == "captured");
    BOOST_TEST(second.getZ() == 20);
    second.setOnUpdate(first.getOnUpdateCallback());
    second.setOnPostUpdateCallback(first.getOnPostUpdateCallback());
    second.update(game.get());
    BOOST_TEST(first.getZ() == 11);
    BOOST_TEST(second.getZ() == 31);
    BOOST_TEST(second.getName() == "captured");
    const auto requester = interpreter.createObjectReceiver(
        *runtime.getTypeByName("SceneUpdateRequester")->asClassType(),
        value.getValue().getObjectValue()
    );
    BOOST_TEST(requester->getMemberValue("value").getValue().getIntegerValue() == 19);
    BOOST_TEST(requester->getMemberValue("z").getValue().getIntegerValue() == 100);
    game->getCurrentContext()->reset(nullptr, nullptr);
}

BOOST_AUTO_TEST_CASE(native_scene_lifecycle_callbacks_reject_removed_receivers_before_later_phases) {
    auto game = createGame();
    std::unique_ptr<Scene> scene;
    auto postUpdate = false;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "removeUpdatedScene",
        [&](VirtualMachine*) { scene.reset(); },
        {},
        runtime.getVoidType(),
        ""
    ).isValid());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "markRemovedScenePostUpdate",
        [&](VirtualMachine*) { postUpdate = true; },
        {},
        runtime.getVoidType(),
        ""
    ).isValid());
    compile(
        "removedSceneReceiver",
        "fun installSceneRemoval target:Scene\n"
        "target.onUpdate fun\nremoveUpdatedScene\nend\n"
        "target.onPostUpdate fun\nmarkRemovedScenePostUpdate\nend\nend\n"
    );
    runtime.initializeScripts();
    scene = std::make_unique<Scene>(game.get(), 1);
    const auto target = generated::game::Scene(*virtualMachine, scene->getSceneObject()).toValue(*virtualMachine);
    (void)Interpreter(*virtualMachine).runFunction(
        runtime.getScriptFunctionId("installSceneRemoval"),
        {&target, 1}
    );
    BOOST_CHECK_EXCEPTION(
        scene->update(game.get()),
        NomadException,
        [](const NomadException& error) {
            return NomadStringView(error.what()).find("Scene is no longer available") != NomadStringView::npos;
        }
    );
    BOOST_TEST(scene == nullptr);
    BOOST_TEST(!postUpdate);
    BOOST_TEST(game->getCurrentContext()->getScene() == nullptr);
}

BOOST_AUTO_TEST_CASE(native_scene_lifecycle_callbacks_replace_clear_and_propagate_errors) {
    auto* game = createHubOwnedGame();
    std::vector<NomadInteger> stages;
    Scene* firstScene = nullptr;
    Scene* secondScene = nullptr;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "recordLifecycleChange",
        [&](VirtualMachine* active) {
            const auto stage = active->getIntegerParameter(0);
            BOOST_TEST(active == virtualMachine.get());
            BOOST_TEST(game->getCurrentContext()->getScene() == (stage == 9 ? secondScene : firstScene));
            BOOST_TEST(game->getCurrentContext()->getThisEntity() == nullptr);
            stages.push_back(stage);
            if (stage == 80) {
                active->fault("Expected Scene pre-update failure");
            }
        },
        {defParameter("stage", runtime.getIntegerType(), "")},
        runtime.getVoidType(),
        ""
    ).isValid());
    compile("replacingSceneLifecycle", R"nomad(
fun installReplacingLifecycle target:Scene
    target.onUpdate fun
        recordLifecycleChange 1
        target.onUpdate fun
            recordLifecycleChange 2
            target.onUpdate Scene.OnUpdate.empty
            target.onPostUpdate Scene.OnUpdate.empty
        end
        target.onPostUpdate fun
            recordLifecycleChange 3
        end
    end
    target.onPostUpdate fun
        recordLifecycleChange 99
    end
end
fun keepSceneUpdate callback:Scene.OnUpdate
    return callback
end
fun nativeLifecycleUpdate
    return keepSceneUpdate fun
        recordLifecycleChange 9
    end
end
fun failingLifecycleUpdate
    return keepSceneUpdate fun
        recordLifecycleChange 80
    end
end
fun lifecycleAfterFailure
    return keepSceneUpdate fun
        recordLifecycleChange 7
    end
end
fun legacySceneUpdate
end
fun legacySceneArgument target:Scene
end
)nomad");
    runtime.initializeScripts();
    Scene first(game, 1);
    Scene second(game, 2);
    firstScene = &first;
    secondScene = &second;
    const Interpreter interpreter(*virtualMachine);
    const auto nativeUpdate = interpreter.runFunction(runtime.getScriptFunctionId("nativeLifecycleUpdate"), {});
    second.setOnUpdate(ClosureRef(nativeUpdate.getValue().asObject<Closure>()));
    game->getCurrentContext()->reset(&second, nullptr);
    const generated::game::Scene target(*virtualMachine, first.getSceneObject());
    const auto reference = target.toValue(*virtualMachine);
    (void)interpreter.runFunction(runtime.getScriptFunctionId("installReplacingLifecycle"), {&reference, 1});
    BOOST_TEST(game->getCurrentContext()->getScene() == &second);
    const auto* installed = first.getOnUpdateCallback().get();
    for (const auto* name : {"legacySceneUpdate", "legacySceneArgument"}) {
        BOOST_CHECK_THROW(
            first.setOnUpdate(virtualMachine->createClosure(&runtime, runtime.getScriptFunctionId(name))),
            NomadException
        );
        BOOST_TEST(first.getOnUpdateCallback().get() == installed);
    }

    first.update(game);
    BOOST_TEST(stages == std::vector<NomadInteger>({1, 3}), boost::test_tools::per_element());
    first.update(game);
    first.update(game);
    BOOST_TEST(stages == std::vector<NomadInteger>({1, 3, 2}), boost::test_tools::per_element());
    BOOST_TEST(first.getOnUpdateCallback().get() == nullptr);
    BOOST_TEST(first.getOnPostUpdateCallback().get() == nullptr);
    second.update(game);
    BOOST_TEST(stages.back() == 9);
    second.clearUpdate();
    const auto failingUpdate = interpreter.runFunction(runtime.getScriptFunctionId("failingLifecycleUpdate"), {});
    first.setOnUpdate(ClosureRef(failingUpdate.getValue().asObject<Closure>()));
    const auto afterFailure = interpreter.runFunction(runtime.getScriptFunctionId("lifecycleAfterFailure"), {});
    first.setOnPostUpdateCallback(ClosureRef(afterFailure.getValue().asObject<Closure>()));
    const auto frameBeforeFailure = first.getFrameNumber();
    BOOST_CHECK_EXCEPTION(
        first.update(game),
        NomadException,
        [](const NomadException& error) {
            return NomadStringView(error.what()).find("Expected Scene pre-update failure") != NomadStringView::npos;
        }
    );
    BOOST_TEST(first.getFrameNumber() == frameBeforeFailure);
    BOOST_TEST(stages.back() == 80);
    BOOST_TEST(std::ranges::count(stages, NomadInteger{7}) == 0);
    first.clearUpdate();
    first.update(game);
    BOOST_TEST(stages.back() == 7);
    first.clearPostUpdateCallback();
    const auto countAfterClear = stages.size();
    first.update(game);
    BOOST_TEST(stages.size() == countAfterClear);
}

BOOST_AUTO_TEST_CASE(native_scene_lifecycle_callbacks_use_source_storage_and_release_self_captures) {
    auto game = createGame();
    compileObjectScript(
        "Scene",
        "scenes.lifecycleStorage",
        "class SceneLifecycleCounter\ncount = 0\nend\n"
        "this.lifecycleCounter = new SceneLifecycleCounter\n"
        "fun createLifecycleState\n"
        "target = new Scene 73\ncounter = new SceneLifecycleCounter\n"
        "target.lifecycleCounter = counter\n"
        "target.onUpdate fun\ncounter.count = counter.count + 1\nend\n"
        "target.onPostUpdate fun\ncounter.count = counter.count + 10\nend\n"
        "return target\nend\n"
        "fun invokeStoredLifecycle\n"
        "this.onUpdateCallback.invoke this\n"
        "this.onPostUpdateCallback.invoke this\nreturn this.lifecycleCounter.count\nend\n"
        "fun retainLifecycleOwner\n"
        "owner = this\ncounter = new SceneLifecycleCounter\nthis.lifecycleCounter = counter\n"
        "this.onUpdate fun\nassert owner.id > 0\ncounter.count = counter.count + 1\nend\nend"
    );
    runtime.initializeScripts();
    const auto* type = runtime.getTypeByName("Scene")->asClassType();
    const auto create = runtime.resolveMethod(type, "createLifecycleState", {});
    const auto invoke = runtime.resolveMethod(type, "invokeStoredLifecycle", {});
    const auto retain = runtime.resolveMethod(type, "retainLifecycleOwner", {});
    BOOST_REQUIRE(create.isResolved());
    BOOST_REQUIRE(invoke.isResolved());
    BOOST_REQUIRE(retain.isResolved());
    const Interpreter interpreter(*virtualMachine);
    {
        const auto value = interpreter.runFunction(create.id, {});
        BOOST_REQUIRE(value.getValue().getObjectValue()->asScriptObject() != nullptr);
        BOOST_TEST(interpreter.runObjectMethod(value, invoke.id, {}).getValue().getIntegerValue() == 11);
        BOOST_TEST(interpreter.runObjectMethod(value, invoke.id, {}).getValue().getIntegerValue() == 22);
    }

    const auto objectsBeforeScene = Runtime::getObjectCount();
    auto scene = std::make_unique<Scene>(game.get(), 1);
    const generated::game::Scene retained(*virtualMachine, scene->getSceneObject());
    const auto reference = retained.toValue(*virtualMachine);
    (void)interpreter.runObjectMethod(reference, retain.id, {});
    BOOST_TEST(scene->getOnUpdateCallback().get() != nullptr);
    scene->update(game.get());
    scene.reset();
    BOOST_TEST(Runtime::getObjectCount() == objectsBeforeScene + 1);
    BOOST_CHECK_THROW((void)retained.getOnUpdateCallback(*virtualMachine), NomadException);
}

BOOST_AUTO_TEST_CASE(native_scene_storage_runs_source_defaults_and_private_constructor_with_failure_cleanup) {
    const auto sourceRuntimeOwner = Runtime::create();
    auto& sourceRuntime = *sourceRuntimeOwner;
    compileSystemFunctions(sourceRuntime);
    VirtualMachine machine(&sourceRuntime);
    auto game = Game::createForRuntime(&sourceRuntime, options, true);
    game->setVirtualMachine(machine);
    compileGameGeometry(sourceRuntime);
    auto constructions = 0;
    auto failConstruction = false;
    sourceRuntime.registerNativeFunction(
        "recordSceneConstruction",
        [&constructions, &failConstruction, &machine](VirtualMachine* active) {
            ++constructions;
            BOOST_TEST(active == &machine);
            BOOST_TEST(active->getFloatParameter(0) == 6.25f);
            if (failConstruction) {
                throw NomadException("Expected Scene constructor failure");
            }
        },
        {defParameter("cameraX", sourceRuntime.getFloatType(), "")},
        sourceRuntime.getVoidType(),
        ""
    );
    auto sources = loadGameEntitySources();
    auto resourceSources = loadGameResourceSources();
    for (const auto* scriptName : {"$game.color", "$game.scene"}) {
        const auto source = std::ranges::find(resourceSources.sources, scriptName, &ScriptSource::scriptName);
        BOOST_REQUIRE(source != resourceSources.sources.end());
        sources.sources.push_back(std::move(*source));
    }

    const auto sceneSource = std::ranges::find(sources.sources, "$game.scene", &ScriptSource::scriptName);
    BOOST_REQUIRE(sceneSource != sources.sources.end());
    auto& source = sceneSource->source.text;
    const auto cameraX = source.find("cameraXValue = 0.0");
    BOOST_REQUIRE(cameraX != NomadString::npos);
    source.replace(cameraX, NomadStringView{"cameraXValue = 0.0"}.size(), "cameraXValue = 6.25");
    const auto constructor = source.find("private init");
    BOOST_REQUIRE(constructor != NomadString::npos);
    const auto headerEnd = source.find('\n', constructor);
    BOOST_REQUIRE(headerEnd != NomadString::npos);
    source.insert(
        headerEnd + 1,
        "        assert this.id == system.INVALID_ID\n"
        "        this.cameraY = this.cameraX + 2.0\n"
        "        recordSceneConstruction this.cameraX\n"
    );
    source.insert(0, "class ScenePayload\nend\n");
    const auto fields = source.find("    private cameraFollowEntityId");
    BOOST_REQUIRE(fields != NomadString::npos);
    source.insert(fields, "    private payload = new ScenePayload\n");
    auto compiler = sourceRuntime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, sources);
    const auto compiled = compiler->compileFunctions(&context);
    const auto error = context.getFirstError();
    BOOST_REQUIRE_MESSAGE(compiled, (error ? formatDiagnostic(*error) : "Scene source did not compile"));
    bindGameEntityMembers(sourceRuntime);
    bindGameSceneMembers(sourceRuntime);
    sourceRuntime.initializeScripts();
    const auto objectsBefore = Runtime::getObjectCount();
    {
        Scene first(game.get(), 1);
        Scene second(game.get(), 2);
        BOOST_TEST(constructions == 2);
        BOOST_TEST(first.getId() == 1);
        BOOST_TEST(second.getId() == 2);
        BOOST_TEST(first.getCameraX() == 6.25f);
        BOOST_TEST(first.getCameraY() == 8.25f);
        first.setCameraPosition(15.0f, 25.0f);
        BOOST_TEST(second.getCameraX() == 6.25f);
        BOOST_TEST(second.getCameraY() == 8.25f);
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    failConstruction = true;
    BOOST_CHECK_EXCEPTION(
        static_cast<void>(Scene(game.get(), 3)),
        NomadException,
        [](const NomadException& exception) {
            return NomadStringView(exception.what()) == "Expected Scene constructor failure";
        }
    );
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(plain_scene_camera_members_use_nomad_state_without_a_native_scene) {
    auto game = createGame();
    compileObjectScript(
        "Scene",
        "scenes.cameraState",
        "fun createCameraState\n"
        "target = new Scene 73\nassert target.id == 73\n"
        "assert target.cameraFollowEntityId == system.INVALID_ID\n"
        "target.cameraFollow 17\nassert target.cameraFollowEntityId == 17\n"
        "target.cameraX = 4.5\nassert target.cameraY == 0.0\n"
        "assert target.cameraFollowEntityId == system.INVALID_ID\n"
        "target.cameraFollow 17\ntarget.cameraY = -8.25\nassert target.cameraX == 4.5\n"
        "assert target.cameraFollowEntityId == system.INVALID_ID\n"
        "target.cameraFollow 17\ntarget.setCameraPosition 12.5 13.5\n"
        "assert target.cameraX == 12.5\nassert target.cameraY == 13.5\n"
        "assert target.cameraFollowEntityId == system.INVALID_ID\n"
        "target.cameraFollow 0x100000011\nassert target.cameraFollowEntityId == 17\n"
        "target.cameraFollow -4294967279\nassert target.cameraFollowEntityId == 17\n"
        "target.cameraFollow 0x80000000\nassert target.cameraFollowEntityId == -2147483648\n"
        "target.cameraFollow 0xFFFFFFFF\nassert target.cameraFollowEntityId == system.INVALID_ID\n"
        "return target\nend"
    );
    runtime.initializeScripts();
    const auto* type = runtime.getTypeByName("Scene")->asClassType();
    const auto constructor = runtime.resolveMethod(type, "createCameraState", {});
    BOOST_REQUIRE(constructor.isResolved());
    const Interpreter interpreter(*virtualMachine);
    const auto value = interpreter.runFunction(constructor.id, {});
    BOOST_REQUIRE(value.getValue().getObjectValue()->asScriptObject() != nullptr);
    generated::game::Scene object(*virtualMachine, value.getValue().getObjectValue());
    object.setCameraX(*virtualMachine, -5.0f);
    BOOST_TEST(object.getCameraX(*virtualMachine) == -5.0f);
    BOOST_TEST(object.getCameraY(*virtualMachine) == 13.5f);
}

BOOST_AUTO_TEST_CASE(plain_scene_scalar_state_and_color_components_work_without_a_native_scene) {
    auto game = createGame();
    compileObjectScript(
        "Scene",
        "scenes.scalarState",
        "fun createScalarState\n"
        "first = new Scene 1\nsecond = new Scene 2\n"
        "first.name = \"source scene\"\nfirst.z = -43\n"
        "first.tint = new Color (color.rgba 1 2 3 4)\n"
        "copied = first.tint\ncopied.alphaFloat = 0.5\n"
        "assert copied.value == 0x01020380\nassert first.tint.value == 0x01020304\n"
        "first.tint.red = 255\nassert first.tint.value == 0xFF020304\n"
        "assert second.name == \"\"\nassert second.z == 0\nassert second.tint.value == 0\n"
        "return first\nend"
    );
    runtime.initializeScripts();
    const auto* type = runtime.getTypeByName("Scene")->asClassType();
    const auto constructor = runtime.resolveMethod(type, "createScalarState", {});
    BOOST_REQUIRE(constructor.isResolved());
    const Interpreter interpreter(*virtualMachine);
    const auto value = interpreter.runFunction(constructor.id, {});
    BOOST_REQUIRE(value.getValue().getObjectValue()->asScriptObject() != nullptr);
    const generated::game::Scene object(*virtualMachine, value.getValue().getObjectValue());
    BOOST_TEST(object.getName(*virtualMachine) == "source scene");
    BOOST_TEST(object.getZ(*virtualMachine) == -43);
    BOOST_TEST(object.getTint(*virtualMachine).getValue(*virtualMachine) == 0xFF020304);
}

BOOST_AUTO_TEST_CASE(plain_scene_tilemap_dimensions_use_integer_source_state_without_a_native_scene) {
    auto game = createGame();
    compileObjectScript(
        "Scene",
        "scenes.tileMapDimensions",
        "fun createTileMapState\n"
        "target = new Scene 73\n"
        "target.tileMapWidth = 16777217\ntarget.tileMapHeight = 3\n"
        "target.tileWidth = 17\ntarget.tileHeight = 5\n"
        "assert target.tileMapWidthInPixels == 285212689\n"
        "assert target.tileMapHeightInPixels == 15\nreturn target\nend"
    );
    runtime.initializeScripts();
    const auto* type = runtime.getTypeByName("Scene")->asClassType();
    const auto constructor = runtime.resolveMethod(type, "createTileMapState", {});
    BOOST_REQUIRE(constructor.isResolved());
    const Interpreter interpreter(*virtualMachine);
    const auto value = interpreter.runFunction(constructor.id, {});
    BOOST_REQUIRE(value.getValue().getObjectValue()->asScriptObject() != nullptr);
    const generated::game::Scene object(*virtualMachine, value.getValue().getObjectValue());
    BOOST_TEST(object.getTileMapWidth(*virtualMachine) == 16777217);
    BOOST_TEST(object.getTileMapWidthInPixels(*virtualMachine) == 285212689);
    BOOST_TEST(object.getTileMapHeightInPixels(*virtualMachine) == 15);
}

BOOST_AUTO_TEST_CASE(native_scene_object_fields_share_storage_and_keep_instances_independent) {
    auto game = createGame();
    const auto initializer = compileObjectScript(
        "Scene",
        "scenes.storedFields",
        "struct SceneState\nnumber = 0\ntext = \"\"\n"
        "fun add amount:int\nthis.number = this.number + amount\nreturn this.number\nend\nend\n"
        "this.counter = 10\nthis.label = \"initialized\"\nthis.state = new SceneState\n"
        "this.state.number = 3\nthis.state.text = \"initial state\"\n"
        "fun advance\nthis.counter = this.counter + 1\nthis.state.add 2\n"
        "this.state.text = \"compiled state\"\nreturn this.counter\nend\n"
        "return this.counter"
    );
    runtime.initializeScripts();
    Scene first(game.get(), 1);
    Scene second(game.get(), 2);
    const auto* type = runtime.getTypeByName("Scene")->asClassType();
    RuntimeValue firstValue;
    firstValue.setObjectValue(first.getSceneObject());
    RuntimeValue secondValue;
    secondValue.setObjectValue(second.getSceneObject());
    const InterpreterValue firstReference(type, firstValue);
    const InterpreterValue alias(type, firstValue);
    const InterpreterValue secondReference(type, secondValue);
    const Interpreter interpreter(*virtualMachine);
    auto firstReceiver = interpreter.createObjectReceiver(*type, first.getSceneObject());
    auto aliasReceiver = interpreter.createObjectReceiver(*type, alias.getValue().getObjectValue());
    auto secondReceiver = interpreter.createObjectReceiver(*type, second.getSceneObject());
    BOOST_TEST(firstReceiver->getMemberValue("counter").getValue().getIntegerValue() == 0);
    BOOST_TEST(firstReceiver->getMemberValue("label").getValue().getStringValue() == "");
    BOOST_TEST(firstReceiver->getMemberValue("state.number").getValue().getIntegerValue() == 0);
    BOOST_TEST(interpreter.runObjectMethod(firstReference, initializer, {}).getValue().getIntegerValue() == 10);
    const auto advance = runtime.resolveMethod(type, "advance", {});
    BOOST_REQUIRE(advance.isResolved());
    BOOST_TEST(interpreter.runObjectMethod(alias, advance.id, {}).getValue().getIntegerValue() == 11);
    BOOST_TEST(firstReceiver->getMemberValue("counter").getValue().getIntegerValue() == 11);
    BOOST_TEST(aliasReceiver->getMemberValue("state.number").getValue().getIntegerValue() == 5);
    BOOST_TEST(aliasReceiver->getMemberValue("state.text").getValue().getStringValue() == "compiled state");
    BOOST_TEST(secondReceiver->getMemberValue("counter").getValue().getIntegerValue() == 0);
    BOOST_TEST(secondReceiver->getMemberValue("label").getValue().getStringValue() == "");

    const auto state = firstReceiver->getMemberValue("state");
    secondReceiver->setMemberValue("state", state);
    const InterpreterValue number(runtime.getIntegerType(), RuntimeValue{NomadInteger{99}});
    secondReceiver->setMemberValue("state.number", number);
    BOOST_TEST(firstReceiver->getMemberValue("state.number").getValue().getIntegerValue() == 5);
    BOOST_TEST(secondReceiver->getMemberValue("state.number").getValue().getIntegerValue() == 99);
    InterpreterContext context(interpreter);
    context.setVariable("current", type, firstValue);
    BOOST_REQUIRE(interpreter.execute("current.counter = 25", context));
    BOOST_REQUIRE(interpreter.execute("current.state.add 4", context));
    BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 9);
    BOOST_TEST(aliasReceiver->getMemberValue("counter").getValue().getIntegerValue() == 25);
    BOOST_TEST(aliasReceiver->getMemberValue("state.number").getValue().getIntegerValue() == 9);
    BOOST_TEST(secondReceiver->getMemberValue("state.number").getValue().getIntegerValue() == 99);
}

BOOST_AUTO_TEST_CASE(native_scene_removal_releases_owned_fields_even_with_retained_self_references) {
    NomadStringObject::createEmpty()->releaseRef();

    auto game = createGame();
    const auto initializer = compileObjectScript(
        "Scene",
        "scenes.ownedFields",
        "class ScenePayload\nend\n"
        "this.payload = new ScenePayload\nthis.self = this\n"
        "this.counter = 42\nthis.label = $\"scene-{this.counter}\""
    );
    runtime.initializeScripts();
    const auto objectsBefore = Runtime::getObjectCount();
    auto scene = std::make_unique<Scene>(game.get(), 1);
    const auto* type = runtime.getTypeByName("Scene")->asClassType();
    RuntimeValue value;
    value.setObjectValue(scene->getSceneObject());
    const InterpreterValue reference(type, value);
    const Interpreter interpreter(*virtualMachine);
    auto receiver = interpreter.createObjectReceiver(*type, reference.getValue().getObjectValue());
    (void)interpreter.runObjectMethod(reference, initializer, {});
    BOOST_TEST(receiver->getMemberValue("label").getValue().getStringValue() == "scene-42");
    scene.reset();
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore + 1);
    const auto reportsMissingStorage = [](const NomadException& error) {

        return NomadString(error.what()).find("Stored property receiver has no matching field storage") !=
            NomadString::npos;
    };
    BOOST_CHECK_EXCEPTION(
        (void)receiver->getMemberValue("counter"), NomadException, reportsMissingStorage
    );
    const InterpreterValue replacement(runtime.getIntegerType(), RuntimeValue{NomadInteger{1}});
    BOOST_CHECK_EXCEPTION(
        receiver->setMemberValue("counter", replacement), NomadException, reportsMissingStorage
    );
    BOOST_TEST(reference.getValue().getObjectValue()->getReferenceCount() == 2U);
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore + 1);
}

BOOST_AUTO_TEST_CASE(native_scene_field_layouts_do_not_expand_after_creation) {
    auto game = createGame();
    Scene existing(game.get(), 1);
    const auto initializer = compileObjectScript(
        "Scene",
        "scenes.newFields", "this.counter = 42\nreturn this.counter"
    );
    runtime.initializeScripts();
    Scene fresh(game.get(), 2);
    const auto* type = runtime.getTypeByName("Scene");
    RuntimeValue existingValue;
    existingValue.setObjectValue(existing.getSceneObject());
    RuntimeValue freshValue;
    freshValue.setObjectValue(fresh.getSceneObject());
    const InterpreterValue existingReference(type, existingValue);
    const InterpreterValue freshReference(type, freshValue);
    const Interpreter interpreter(*virtualMachine);
    BOOST_CHECK_EXCEPTION(
        (void)interpreter.runObjectMethod(existingReference, initializer, {}),
        NomadException,
        [](const NomadException& error) {

            return NomadString(error.what()).find("field index is out of bounds") != NomadString::npos;
        }
    );
    BOOST_TEST(interpreter.runObjectMethod(freshReference, initializer, {}).getValue().getIntegerValue() == 42);
}

BOOST_AUTO_TEST_CASE(native_scene_requires_a_game) {
    BOOST_CHECK_EXCEPTION(
        static_cast<void>(Scene(nullptr, 1)),
        NomadException,
        [](const NomadException& error) {
            return NomadStringView(error.what()).find("Cannot create Scene: a Game is required") !=
                NomadStringView::npos;
        }
    );
}

BOOST_AUTO_TEST_CASE(native_scene_rejects_invalid_animated_tile_ranges) {
    auto game = createGame();
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    BOOST_TEST(!scene.addAnimatedTile("missing", 4, 1));
    BOOST_TEST(!scene.addAnimatedTile("", 4, 1));
    BOOST_TEST(!scene.addAnimatedTile("missing", 0, 1));
    BOOST_TEST(!scene.addAnimatedTile("missing", 4, 0));
}

BOOST_AUTO_TEST_CASE(native_scene_id_is_read_only_source_state_and_preserves_boundary_values) {
    auto game = createGame();
    runtime.initializeScripts();
    for (const auto id : {
        std::numeric_limits<NomadId>::min(),
        std::numeric_limits<NomadId>::max()
    }) {
        Scene scene(game.get(), id);
        const generated::game::Scene handle(*virtualMachine, scene.getSceneObject());
        BOOST_TEST(handle.getId(*virtualMachine) == static_cast<NomadInteger>(id));
        BOOST_TEST(scene.getId() == id);
    }

    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{{
        "writeSceneId", {"write-scene-id.nomad",
            "fun changeSceneId target:Scene\ntarget.id = 99\nend\n"
        }
    }}, {}});
    BOOST_TEST(!compiler->compileFunctions(&context));
    const auto error = context.getFirstError();
    BOOST_REQUIRE(error.has_value());
    BOOST_TEST(error->message.find("Cannot assign to present field") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(entity_id_is_read_only_source_state_and_preserves_native_identity) {
    auto game = createGame();
    compile(
        "readEntityIdentity",
        "fun readEntityId target:Entity\nreturn target.id\nend\n"
        "fun readLegacyEntityId\nreturn this\nend\n"
    );
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    scene.addEntity(std::make_unique<Entity>(
        scene,
        game->getEntityVariables(),
        17,
        0.0f,
        0.0f,
        0
    ));
    scene.addEntity(std::make_unique<Entity>(
        scene,
        game->getEntityVariables(),
        23,
        0.0f,
        0.0f,
        0
    ));
    auto* first = scene.getEntityById(17);
    auto* second = scene.getEntityById(23);
    BOOST_REQUIRE(first != nullptr);
    BOOST_REQUIRE(second != nullptr);
    const generated::game::Entity firstHandle(*virtualMachine, first->getEntityObject());
    const generated::game::Entity secondHandle(*virtualMachine, second->getEntityObject());
    const auto reference = firstHandle.toValue(*virtualMachine);
    const Interpreter interpreter(*virtualMachine);
    game->getCurrentContext()->reset(&scene, second);
    BOOST_TEST(interpreter.runFunction(
        runtime.getScriptFunctionId("readEntityId"),
        {&reference, 1}
    ).getValue().getIntegerValue() == 17);
    BOOST_TEST(first->getId() == 17);
    BOOST_TEST(firstHandle.getId(*virtualMachine) == 17);
    BOOST_TEST(secondHandle.getId(*virtualMachine) == 23);
    BOOST_TEST(game->getCurrentContext()->getThisEntity() == second);
    BOOST_TEST(interpreter.runFunction(
        runtime.getScriptFunctionId("readLegacyEntityId"),
        {}
    ).getValue().getIntegerValue() == 23);
    InterpreterContext inspection(interpreter);
    inspection.setVariable("target", runtime.getTypeByName("Entity"), reference.getValue());
    BOOST_REQUIRE(interpreter.execute("target.id", inspection));
    BOOST_TEST(inspection.getResult()->getValue().getIntegerValue() == 17);

    for (const auto id : {
        std::numeric_limits<NomadId>::min(),
        std::numeric_limits<NomadId>::max()
    }) {
        Entity boundary(scene, game->getEntityVariables(), id, 0.0f, 0.0f, 0);
        const generated::game::Entity handle(*virtualMachine, boundary.getEntityObject());
        BOOST_TEST(handle.getId(*virtualMachine) == static_cast<NomadInteger>(id));
        BOOST_TEST(boundary.getId() == id);
    }

    const auto idSnapshot = firstHandle.getId(*virtualMachine);
    scene.removeEntity(first);
    BOOST_TEST(scene.getEntityById(17) == nullptr);
    BOOST_TEST(scene.getEntityById(23) == second);
    BOOST_TEST(idSnapshot == 17);
    BOOST_CHECK_EXCEPTION(
        (void)firstHandle.getId(*virtualMachine),
        NomadException,
        [](const NomadException& error) {
            return NomadStringView(error.what()).find("Type wrapper: object receiver has no field storage") !=
                NomadStringView::npos;
        }
    );

    auto compiler = runtime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, {{{
        "writeEntityId", {"write-entity-id.nomad",
            "fun changeEntityId target:Entity\ntarget.id = 99\nend\n"
        }
    }}, {}});
    BOOST_TEST(!compiler->compileFunctions(&context));
    const auto error = context.getFirstError();
    BOOST_REQUIRE(error.has_value());
    BOOST_TEST(error->message.find("Cannot assign to present field") != NomadString::npos);
}

BOOST_AUTO_TEST_CASE(entity_presentation_fields_share_nomad_and_native_storage) {
    auto game = createGame();
    compile(
        "presentation",
        "fun setPresentation entity:Entity\n"
        "entity.visible = false\nentity.opacity = -0.25\nentity.z = 7.5\nend"
    );
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    Entity first(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    Entity second(scene, game->getEntityVariables(), 2, 0.0f, 0.0f, 0);
    BOOST_TEST(first.isVisible());
    BOOST_TEST(first.getOpacity() == 1.0f);
    BOOST_TEST(first.getZ() == 0.0f);
    game->getCurrentContext()->reset(&scene, &second);
    RuntimeValue receiver;
    receiver.setObjectValue(first.getEntityObject());
    virtualMachine->executeFunction(runtime.getScriptFunctionId("setPresentation"), {receiver});
    BOOST_TEST(first.isHidden());
    BOOST_TEST(first.getOpacity() == -0.25f);
    BOOST_TEST(first.getZ() == 7.5f);
    BOOST_TEST(second.isVisible());
    BOOST_TEST(second.getOpacity() == 1.0f);
    BOOST_TEST(game->getCurrentContext()->getThisEntity() == &second);
    const generated::game::Entity alias(*virtualMachine, first.getEntityObject());
    first.show();
    first.setOpacity(0.5f);
    first.setZ(-2.0f);
    BOOST_TEST(alias.getVisible(*virtualMachine));
    BOOST_TEST(alias.getOpacity(*virtualMachine) == 0.5f);
    BOOST_TEST(alias.getZ(*virtualMachine) == -2.0f);
    const auto setOpacity = compile(
        "setArrayOpacity",
        "params other:Entity[]\nfor entity in other\nentity.opacity = 0.75\nend"
    );
    executeEntityArrayFunction(*virtualMachine, setOpacity, {&first, &second});
    BOOST_TEST(first.getOpacity() == 0.75f);
    BOOST_TEST(second.getOpacity() == 0.75f);
}

BOOST_AUTO_TEST_CASE(entity_queries_return_snapshots_on_the_caller_without_changing_game_context) {
    auto* game = createHubOwnedGame();
    VirtualMachine caller(&runtime);
    Scene* ambientScene = nullptr;
    Entity* ambientEntity = nullptr;
    std::vector<NomadObject*> visited;
    const auto* entityType = runtime.getTypeByName("Entity");
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "observeQueryEntity",
        [&](VirtualMachine* active) {
            BOOST_TEST(active == &caller);
            BOOST_TEST(game->getCurrentContext()->getScene() == ambientScene);
            BOOST_TEST(game->getCurrentContext()->getThisEntity() == ambientEntity);
            visited.push_back(active->getParameter(0).getObjectValue());
        },
        {defParameter("entity", entityType, "")},
        runtime.getVoidType(),
        ""
    ).isValid());
    compile("entityQueryDeclarations", R"nomad(
fun emptyQueryScene target:Scene
end
fun includeQueryEntity entity:Entity
    observeQueryEntity entity
    return true
end
fun namedSceneEntities target:Scene name:string
    return target.select fun entity
        observeQueryEntity entity
        return entity.name == name
    end
end
fun pauseNamedEntities target:Scene name:string
    matches = namedSceneEntities target name
    for entity in matches
        entity.pause
    end
    return matches
end
fun nestedSceneQuery target:Scene
    return target.select fun entity
        matches = target.select includeQueryEntity
        return entity.id > 0 && matches.count > 0
    end
end
fun queryWithEmptyPredicate
    return game.select game.SelectPredicate.empty
end
fun queryScene target:Scene
    return target.select includeQueryEntity
end
)nomad");
    runtime.initializeScripts();
    const auto initializer = virtualMachine->createClosure(&runtime, runtime.getScriptFunctionId("emptyQueryScene"));
    const auto firstId = game->createScene("first", initializer);
    const auto secondId = game->createScene("second", initializer);
    auto polls = 0;
    game->setExitHandler({}, [&] {
        return ++polls > 16 ||
            (game->getSceneById(firstId) != nullptr && game->getSceneById(secondId) != nullptr);
    });
    game->run();
    auto* first = game->getSceneById(firstId);
    auto* second = game->getSceneById(secondId);
    BOOST_REQUIRE(first != nullptr);
    BOOST_REQUIRE(second != nullptr);
    const auto addEntity = [game](
        Scene& scene,
        const NomadId id,
        const NomadInteger layer,
        const NomadString& name
    ) {
        auto entity = std::make_unique<Entity>(
            scene,
            game->getEntityVariables(),
            id,
            0.0f,
            0.0f,
            layer
        );
        entity->setName(name);
        auto* object = entity->getEntityObject();
        scene.addEntity(std::move(entity));

        return object;
    };
    auto* firstObject = addEntity(*first, 1, 3, "match");
    auto* secondObject = addEntity(*first, 2, 0, "other");
    auto* thirdObject = addEntity(*first, 3, 4, "match");
    auto* fourthObject = addEntity(*second, 1, 1, "match");
    ambientScene = second;
    ambientEntity = second->getEntityById(1);
    game->getCurrentContext()->reset(ambientScene, ambientEntity);
    const generated::game::game_SelectPredicate predicate(
        caller,
        caller.createClosure(&runtime, runtime.getScriptFunctionId("includeQueryEntity"))
    );
    const generated::game::gameHub bindings(caller);
    generated::game::Scene firstHandle(caller, first->getSceneObject());
    const auto checkMatches = [entityType](
        const Array1dObjectRef& matches,
        const std::vector<NomadObject*>& expected
    ) {
        BOOST_REQUIRE(matches != nullptr);
        BOOST_REQUIRE(matches->getCount() == expected.size());
        for (auto index = NomadIndex{0}; index < expected.size(); ++index) {
            RuntimeValue value;
            const RuntimeValueGuard guard(*entityType, &value);
            matches->getValue(static_cast<NomadInteger>(index), value);
            BOOST_TEST(value.getObjectValue() == expected[index]);
        }
    };
    auto local = firstHandle.invokeSelect(caller, predicate);
    checkMatches(local, {firstObject, secondObject, thirdObject});
    BOOST_TEST(visited == std::vector<NomadObject*>({firstObject, secondObject, thirdObject}),
        boost::test_tools::per_element());
    visited.clear();
    auto global = bindings.invokeSelect(caller, predicate);
    checkMatches(global, {firstObject, secondObject, thirdObject, fourthObject});
    BOOST_TEST(visited == std::vector<NomadObject*>({firstObject, secondObject, thirdObject, fourthObject}),
        boost::test_tools::per_element());
    const Interpreter interpreter(caller);
    const auto firstReference = firstHandle.toValue(caller);
    const std::array arguments{
        firstReference,
        makeBindingStringValue(*runtime.getStringType(), "match")
    };
    const auto namedResult = interpreter.runFunction(runtime.getScriptFunctionId("pauseNamedEntities"), arguments);
    auto named = getBindingArrayValue(namedResult);
    checkMatches(named, {firstObject, thirdObject});
    BOOST_TEST(first->getEntityById(1)->isPaused());
    BOOST_TEST(!first->getEntityById(2)->isPaused());
    BOOST_TEST(first->getEntityById(3)->isPaused());
    BOOST_TEST(!ambientEntity->isPaused());
    RuntimeValue replacement;
    replacement.setObjectValue(fourthObject);
    named->setValue(0, replacement);
    BOOST_TEST(first->getEntityById(1)->getEntityObject() == firstObject);
    checkMatches(local, {firstObject, secondObject, thirdObject});
    const std::array unmatchedArguments{
        firstReference,
        makeBindingStringValue(*runtime.getStringType(), "missing")
    };
    const auto unmatched = interpreter.runFunction(runtime.getScriptFunctionId("namedSceneEntities"), unmatchedArguments);
    checkMatches(getBindingArrayValue(unmatched), {});
    const auto nested = interpreter.runFunction(runtime.getScriptFunctionId("nestedSceneQuery"), {&firstReference, 1});
    checkMatches(getBindingArrayValue(nested), {firstObject, secondObject, thirdObject});
    const auto visitsBeforeEmpty = visited.size();
    {
        Scene empty(game, 99);
        generated::game::Scene emptyHandle(caller, empty.getSceneObject());
        checkMatches(emptyHandle.invokeSelect(caller, predicate), {});
        BOOST_TEST(visited.size() == visitsBeforeEmpty);
        const auto reportsUnbound = [](const NomadException& error) {
            return NomadStringView(error.what()).find("Selection predicate is unbound") != NomadStringView::npos;
        };
        const generated::game::game_SelectPredicate unbound(caller);
        BOOST_CHECK_EXCEPTION((void)bindings.invokeSelect(caller, unbound), NomadException, reportsUnbound);
        BOOST_CHECK_EXCEPTION((void)emptyHandle.invokeSelect(caller, unbound), NomadException, reportsUnbound);
        BOOST_CHECK_EXCEPTION(
            (void)interpreter.runFunction(runtime.getScriptFunctionId("queryWithEmptyPredicate"), {}),
            NomadException,
            reportsUnbound
        );
    }

    ambientScene = nullptr;
    ambientEntity = nullptr;
    game->getCurrentContext()->reset(nullptr, nullptr);
    checkMatches(bindings.invokeSelect(caller, predicate), {firstObject, secondObject, thirdObject, fourthObject});
    checkMatches(getBindingArrayValue(interpreter.runFunction(
        runtime.getScriptFunctionId("queryScene"),
        {&firstReference, 1}
    )), {firstObject, secondObject, thirdObject});
    const auto visitsBeforeUnavailable = visited.size();
    first->removeEntity(first->getEntityById(1));
    checkMatches(local, {firstObject, secondObject, thirdObject});
    const generated::game::Entity removed(caller, firstObject);
    BOOST_CHECK_THROW((void)removed.getId(caller), NomadException);
    for (const auto* name : {"select", "select.all", "select.byName", "select.this"}) {
        BOOST_TEST(runtime.getFunctionId(name).isInvalid());
    }

    BOOST_TEST(runtime.getDynamicVariableId("select.count").isInvalid());
    BOOST_TEST(runtime.getDynamicVariableId("others.count").isInvalid());
    generated::game::GameHubInstance<Game>::getInstance(runtime).shutdown();
    BOOST_CHECK_THROW((void)bindings.invokeSelect(caller, predicate), NomadException);
    BOOST_CHECK_THROW((void)firstHandle.invokeSelect(caller, predicate), NomadException);
    BOOST_TEST(visited.size() == visitsBeforeUnavailable);
    checkMatches(global, {firstObject, secondObject, thirdObject, fourthObject});
}

BOOST_AUTO_TEST_CASE(entity_query_candidates_survive_predicate_mutation_and_failures_release_temporaries) {
    auto game = createGame();
    VirtualMachine caller(&runtime);
    auto mutateCandidates = true;
    auto failPredicate = false;
    auto visits = NomadIndex{0};
    Scene* scene = nullptr;
    Entity* ambientEntity = nullptr;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "visitMutableQueryCandidate",
        [&](VirtualMachine* active) {
            BOOST_TEST(active == &caller);
            BOOST_TEST(game->getCurrentContext()->getScene() == scene);
            BOOST_TEST(game->getCurrentContext()->getThisEntity() == ambientEntity);
            ++visits;
            if (mutateCandidates && visits == 1) {
                scene->removeEntity(scene->getEntityById(2));
                scene->addEntity(std::make_unique<Entity>(
                    *scene,
                    game->getEntityVariables(),
                    4,
                    0.0f,
                    0.0f,
                    0
                ));
            }

            if (failPredicate && visits == 2) {
                active->fault("Expected selection predicate failure");
            }

            active->setBooleanResult(true);
        },
        {defParameter("entity", runtime.getTypeByName("Entity"), "")},
        runtime.getBooleanType(),
        ""
    ).isValid());
    compile("mutableQueryPredicate",
        "fun includeMutableCandidate entity:Entity\nreturn visitMutableQueryCandidate entity\nend\n"
    );
    runtime.initializeScripts();
    Scene target(game.get(), 1);
    scene = &target;
    for (auto id = NomadId{1}; id <= 3; ++id) {
        target.addEntity(std::make_unique<Entity>(
            target,
            game->getEntityVariables(),
            id,
            0.0f,
            0.0f,
            0
        ));
    }

    ambientEntity = target.getEntityById(1);
    auto* removedObject = target.getEntityById(2)->getEntityObject();
    game->getCurrentContext()->reset(&target, ambientEntity);
    const generated::game::game_SelectPredicate predicate(
        caller,
        caller.createClosure(&runtime, runtime.getScriptFunctionId("includeMutableCandidate"))
    );
    generated::game::Scene handle(caller, target.getSceneObject());
    auto matches = handle.invokeSelect(caller, predicate);
    BOOST_TEST(visits == 3U);
    BOOST_REQUIRE(matches->getCount() == 3U);
    RuntimeValue removedValue;
    const RuntimeValueGuard removedOwner(*runtime.getTypeByName("Entity"), &removedValue);
    matches->getValue(1, removedValue);
    BOOST_TEST(removedValue.getObjectValue() == removedObject);
    BOOST_TEST(target.getEntityById(2) == nullptr);
    BOOST_TEST(target.getEntityById(4) != nullptr);
    const generated::game::Entity removed(caller, removedObject);
    BOOST_CHECK_THROW((void)removed.getName(caller), NomadException);
    mutateCandidates = false;
    visits = 0;
    const auto updated = handle.invokeSelect(caller, predicate);
    BOOST_TEST(visits == 3U);
    RuntimeValue addedValue;
    const RuntimeValueGuard addedOwner(*runtime.getTypeByName("Entity"), &addedValue);
    updated->getValue(2, addedValue);
    BOOST_TEST(addedValue.getObjectValue() == target.getEntityById(4)->getEntityObject());
    const auto objectsBeforeFailure = Runtime::getObjectCount();
    visits = 0;
    failPredicate = true;
    BOOST_CHECK_EXCEPTION(
        (void)handle.invokeSelect(caller, predicate),
        NomadException,
        [](const NomadException& error) {
            return NomadStringView(error.what()).find("Expected selection predicate failure") != NomadStringView::npos;
        }
    );
    BOOST_TEST(visits == 2U);
    BOOST_TEST(Runtime::getObjectCount() == objectsBeforeFailure);
    BOOST_TEST(game->getCurrentContext()->getScene() == &target);
    BOOST_TEST(game->getCurrentContext()->getThisEntity() == ambientEntity);
}

BOOST_AUTO_TEST_CASE(entity_name_shares_source_native_and_interpreter_storage) {
    auto game = createGame();
    compile(
        "entityNaming",
        "fun renameEntity entity:Entity\n"
        "entity.name = \"source-name\"\nreturn entity.name\nend\n"
        "fun findGeneratedName target:Scene\n"
        "return target.select fun entity\nreturn entity.name == \"generated-name\"\nend\nend"
    );
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    scene.addEntity(std::make_unique<Entity>(
        scene,
        game->getEntityVariables(),
        1,
        7.0f,
        9.0f,
        0
    ));
    scene.addEntity(std::make_unique<Entity>(
        scene,
        game->getEntityVariables(),
        2,
        11.0f,
        13.0f,
        0
    ));
    auto* first = scene.getEntityById(1);
    auto* second = scene.getEntityById(2);
    BOOST_REQUIRE(first != nullptr && second != nullptr);
    BOOST_TEST(first->getName() == "<entity1>");
    BOOST_TEST(second->getName() == "<entity2>");
    game->getCurrentContext()->reset(&scene, second);
    RuntimeValue receiver;
    receiver.setObjectValue(first->getEntityObject());
    const InterpreterValue reference(runtime.getTypeByName("Entity"), receiver);
    const Interpreter interpreter(*virtualMachine);
    const auto renamed = interpreter.runFunction(
        runtime.getScriptFunctionId("renameEntity"),
        {&reference, 1}
    );
    BOOST_TEST(renamed.getValue().getStringValue() == "source-name");
    BOOST_TEST(first->getName() == "source-name");
    BOOST_TEST(second->getName() == "<entity2>");
    BOOST_TEST(game->getCurrentContext()->getThisEntity() == second);

    generated::game::Entity alias(*virtualMachine, first->getEntityObject());
    const auto nameSnapshot = first->getName();
    first->setName("native-name");
    BOOST_TEST(alias.getName(*virtualMachine) == "native-name");
    BOOST_TEST(nameSnapshot == "source-name");
    alias.setName(*virtualMachine, "generated-name");
    BOOST_TEST(first->getName() == "generated-name");

    InterpreterContext context(interpreter);
    const generated::game::Scene sceneHandle(*virtualMachine, scene.getSceneObject());
    const auto sceneReference = sceneHandle.toValue(*virtualMachine);
    const auto matches = interpreter.runFunction(
        runtime.getScriptFunctionId("findGeneratedName"),
        {&sceneReference, 1}
    );
    context.setVariable("matches", matches.getType(), matches.getStorage());
    BOOST_REQUIRE(interpreter.execute("matches.count", context));
    BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 1);
    BOOST_REQUIRE(interpreter.execute("matches[0].id", context));
    BOOST_TEST(context.getResult()->getValue().getIntegerValue() == first->getId());
    const auto renameArray = compile(
        "renameEntityArray",
        "params other:Entity[]\nfor entity in other\nentity.name = \"broadcast\"\nend"
    );
    executeEntityArrayFunction(*virtualMachine, renameArray, {first, second});
    BOOST_TEST(alias.getName(*virtualMachine) == "broadcast");
    BOOST_TEST(second->getName() == "broadcast");
    RuntimeValue currentEntityValue;
    currentEntityValue.setObjectValue(second->getEntityObject());
    context.setVariable("currentEntity", runtime.getTypeByName("Entity"), currentEntityValue);
    BOOST_REQUIRE(interpreter.execute("currentEntity.name = \"current-name\"", context));
    BOOST_TEST(first->getName() == "broadcast");
    BOOST_TEST(second->getName() == "current-name");
    first->setName("");
    BOOST_TEST(alias.getName(*virtualMachine).empty());
    BOOST_TEST(first->getId() == 1);
    BOOST_TEST(second->getId() == 2);
}

BOOST_AUTO_TEST_CASE(entity_filter_fields_share_source_native_and_interpreter_storage) {
    auto game = createGame();
    compile(
        "filterStorage",
        "fun setFilters entity:Entity\n"
        "entity.mask = 1\nentity.collisionMask = 2\nentity.sensorMask = 4\nend"
    );
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    Entity first(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    Entity second(scene, game->getEntityVariables(), 2, 0.0f, 0.0f, 0);
    BOOST_TEST(first.getMask() == 0);
    BOOST_TEST(first.getCollisionMask() == 0);
    BOOST_TEST(first.getSensorMask() == 0);
    game->getCurrentContext()->reset(&scene, &second);
    RuntimeValue receiver;
    receiver.setObjectValue(first.getEntityObject());
    virtualMachine->executeFunction(runtime.getScriptFunctionId("setFilters"), {receiver});
    BOOST_TEST(first.getMask() == 1);
    BOOST_TEST(first.getCollisionMask() == 2);
    BOOST_TEST(first.getSensorMask() == 4);
    BOOST_TEST(second.getMask() == 0);
    BOOST_TEST(second.getCollisionMask() == 0);
    BOOST_TEST(second.getSensorMask() == 0);
    BOOST_TEST(game->getCurrentContext()->getThisEntity() == &second);

    VirtualMachine caller(&runtime);
    generated::game::Entity alias(caller, first.getEntityObject());
    first.setMask(-1);
    first.setCollisionMask(8);
    first.setSensorMask(16);
    BOOST_TEST(alias.getMask(caller) == -1);
    BOOST_TEST(alias.getCollisionMask(caller) == 8);
    BOOST_TEST(alias.getSensorMask(caller) == 16);
    alias.setCollisionMask(caller, -2);
    BOOST_TEST(first.getCollisionMask() == -2);

    const Interpreter interpreter(*virtualMachine);
    InterpreterContext context(interpreter);
    const auto setArrayFilters = compile(
        "setArrayFilters",
        "params other:Entity[]\n"
        "for entity in other\nentity.mask = 64\nentity.collisionMask = 128\nentity.sensorMask = 256\nend"
    );
    executeEntityArrayFunction(*virtualMachine, setArrayFilters, {&first, &second});
    BOOST_TEST(first.getMask() == 64);
    BOOST_TEST(second.getMask() == 64);
    BOOST_TEST(first.getCollisionMask() == 128);
    BOOST_TEST(second.getCollisionMask() == 128);
    BOOST_TEST(first.getSensorMask() == 256);
    BOOST_TEST(second.getSensorMask() == 256);
    RuntimeValue currentEntityValue;
    currentEntityValue.setObjectValue(second.getEntityObject());
    context.setVariable("currentEntity", runtime.getTypeByName("Entity"), currentEntityValue);
    BOOST_REQUIRE(interpreter.execute("currentEntity.sensorMask = 0", context));
    BOOST_TEST(first.getSensorMask() == 256);
    BOOST_TEST(second.getSensorMask() == 0);
    context.setVariable("target", runtime.getTypeByName("Entity"), receiver);
    BOOST_REQUIRE(interpreter.execute("target.sensorMask", context));
    BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 256);
}

BOOST_AUTO_TEST_CASE(entity_filter_changes_wait_for_body_rebuild_and_preserve_shape_filters) {
    auto game = createGame();
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    Entity entity(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    const auto world = PhysicsWorldRef::adopt(new PhysicsWorld(0.0f, 0.0f));
    entity.setRectangleBody(BodyType::Dynamic, 2.0f, 3.0f);
    entity.setMask(1);
    entity.setCollisionMask(2);
    entity.setSensorMask(4);
    entity.beforeSimulationUpdate(world);
    const auto original = PhysicsBodyRef(entity.getPhysicsBody());
    b2ShapeId shapes[2]{};
    BOOST_REQUIRE(b2Body_GetShapes(original->getBodyId(), shapes, 2) == 2);
    BOOST_TEST(b2Shape_IsSensor(shapes[0]) != b2Shape_IsSensor(shapes[1]));
    for (const auto shape : shapes) {
        const auto filter = b2Shape_GetFilter(shape);
        BOOST_TEST(filter.categoryBits == 1U);
        BOOST_TEST(filter.maskBits == (b2Shape_IsSensor(shape) ? 4U : 2U));
    }

    generated::game::Entity alias(*virtualMachine, entity.getEntityObject());
    alias.setMask(*virtualMachine, 8);
    entity.setCollisionMask(16);
    alias.setSensorMask(*virtualMachine, 0);
    entity.beforeSimulationUpdate(world);
    BOOST_TEST(entity.getPhysicsBody() == original.get());
    BOOST_TEST(original->getValid());
    for (const auto shape : shapes) {
        const auto filter = b2Shape_GetFilter(shape);
        BOOST_TEST(filter.categoryBits == 1U);
        BOOST_TEST(filter.maskBits == (b2Shape_IsSensor(shape) ? 4U : 2U));
    }

    entity.invalidatePhysicsBody();
    entity.beforeSimulationUpdate(world);
    BOOST_TEST(!original->getValid());
    BOOST_TEST(entity.getPhysicsBody() != original.get());
    BOOST_REQUIRE(b2Body_GetShapes(entity.getPhysicsBody()->getBodyId(), shapes, 2) == 1);
    BOOST_TEST(!b2Shape_IsSensor(shapes[0]));
    const auto rebuiltFilter = b2Shape_GetFilter(shapes[0]);
    BOOST_TEST(rebuiltFilter.categoryBits == 8U);
    BOOST_TEST(rebuiltFilter.maskBits == 16U);

    alias.setMask(*virtualMachine, -2);
    alias.setCollisionMask(*virtualMachine, -1);
    entity.invalidatePhysicsBody();
    entity.beforeSimulationUpdate(world);
    BOOST_REQUIRE(b2Body_GetShapes(entity.getPhysicsBody()->getBodyId(), shapes, 2) == 1);
    const auto negativeFilter = b2Shape_GetFilter(shapes[0]);
    BOOST_TEST(negativeFilter.categoryBits == static_cast<std::uint64_t>(-2));
    BOOST_TEST(negativeFilter.maskBits == std::numeric_limits<std::uint64_t>::max());

    alias.setCollisionMask(*virtualMachine, 0);
    entity.invalidatePhysicsBody();
    entity.beforeSimulationUpdate(world);
    BOOST_TEST(entity.getPhysicsBody()->getValid());
    BOOST_TEST(b2Body_GetShapeCount(entity.getPhysicsBody()->getBodyId()) == 0);
}

BOOST_AUTO_TEST_CASE(entity_body_configuration_shares_source_native_and_generated_state) {
    auto game = createGame();
    compile(
        "bodyConfiguration",
        "fun configureSourceBody entity:Entity\n"
        "entity.setRectangleBody body.dynamic 4.0 6.0\nend"
    );
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    Entity first(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    Entity second(scene, game->getEntityVariables(), 2, 0.0f, 0.0f, 0);
    BOOST_CHECK(first.getBodyShape() == BodyShape::None);
    BOOST_CHECK(first.getBodyType() == BodyType::Static);
    game->getCurrentContext()->reset(&scene, &second);
    RuntimeValue receiver;
    receiver.setObjectValue(first.getEntityObject());
    virtualMachine->executeFunction(runtime.getScriptFunctionId("configureSourceBody"), {receiver});
    BOOST_CHECK(first.getBodyShape() == BodyShape::Rectangle);
    BOOST_CHECK(first.getBodyType() == BodyType::Dynamic);
    BOOST_TEST(first.getBodyWidth() == 4.0f);
    BOOST_TEST(first.getBodyHeight() == 6.0f);
    BOOST_CHECK(second.getBodyShape() == BodyShape::None);
    BOOST_CHECK(second.getBodyType() == BodyType::Static);
    BOOST_TEST(game->getCurrentContext()->getThisEntity() == &second);

    VirtualMachine caller(&runtime);
    generated::game::Entity alias(caller, first.getEntityObject());
    BOOST_CHECK(alias.getBodyShape(caller) == generated::game::BodyShape::Rectangle);
    alias.invokeSetCircleBody(caller, generated::game::body::kinematic, 3.0f);
    BOOST_CHECK(first.getBodyShape() == BodyShape::Circle);
    BOOST_CHECK(first.getBodyType() == BodyType::Kinematic);
    BOOST_TEST(first.getBodyRadius() == 3.0f);
    BOOST_TEST(first.getBodyWidth() == 4.0f);
    BOOST_TEST(first.getBodyHeight() == 6.0f);
    first.setRectangleBody(BodyType::Static, -2.0f, 0.0f);
    BOOST_CHECK(alias.getBodyShape(caller) == generated::game::BodyShape::Rectangle);
    BOOST_CHECK(alias.getBodyType(caller) == generated::game::body::static_);
    BOOST_TEST(alias.getBodyWidth(caller) == -2.0f);
    BOOST_TEST(alias.getBodyHeight(caller) == 0.0f);
    BOOST_TEST(alias.getBodyRadius(caller) == 3.0f);
    first.setNoBody();
    BOOST_CHECK(alias.getBodyShape(caller) == generated::game::BodyShape::None);
    BOOST_TEST(alias.getBodyWidth(caller) == -2.0f);
    BOOST_TEST(alias.getBodyRadius(caller) == 3.0f);
    const auto world = PhysicsWorldRef::adopt(new PhysicsWorld(0.0f, 0.0f));
    first.beforeSimulationUpdate(world);
    BOOST_TEST(!alias.getBodyInvalidated(caller));
    alias.invokeSetNoBody(caller);
    BOOST_TEST(!alias.getBodyInvalidated(caller));
    first.setNoBody();
    BOOST_TEST(!alias.getBodyInvalidated(caller));

    const Interpreter interpreter(*virtualMachine);
    InterpreterContext context(interpreter);
    context.setVariable("target", runtime.getTypeByName("Entity"), receiver);
    BOOST_TEST(!interpreter.execute("target.bodyWidth = 1.0", context));
    BOOST_TEST(context.hasError());
}

BOOST_AUTO_TEST_CASE(entity_source_body_methods_preserve_rebuild_and_validation_timing) {
    auto game = createGame();
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    Entity entity(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    const auto world = PhysicsWorldRef::adopt(new PhysicsWorld(0.0f, 0.0f));
    generated::game::Entity alias(*virtualMachine, entity.getEntityObject());
    entity.setMask(1);
    entity.setCollisionMask(-1);
    alias.invokeSetRectangleBody(*virtualMachine, generated::game::body::dynamic, 2.0f, 3.0f);
    BOOST_TEST(entity.getPhysicsBody() == nullptr);
    entity.beforeSimulationUpdate(world);
    const auto original = PhysicsBodyRef(entity.getPhysicsBody());
    alias.invokeSetRectangleBody(*virtualMachine, generated::game::body::dynamic, 2.0f, 3.0f);
    BOOST_TEST(original->getValid());
    BOOST_TEST(entity.getPhysicsBody() == original.get());
    entity.beforeSimulationUpdate(world);
    BOOST_TEST(!original->getValid());
    const auto replacement = PhysicsBodyRef(entity.getPhysicsBody());
    BOOST_TEST(replacement->getValid());
    BOOST_TEST(!alias.getBodyInvalidated(*virtualMachine));

    alias.invokeSetCircleBody(*virtualMachine, generated::game::body::static_, -1.0f);
    BOOST_TEST(entity.getBodyRadius() == -1.0f);
    BOOST_TEST(replacement->getValid());
    BOOST_CHECK_EXCEPTION(
        entity.beforeSimulationUpdate(world),
        NomadException,
        [](const NomadException& error) {
            return NomadString{error.what()} ==
                "PhysicsBody circle requires a finite center and nonnegative finite radius";
        }
    );
    BOOST_TEST(!replacement->getValid());
    BOOST_TEST(entity.getPhysicsBody() == nullptr);
    BOOST_TEST(alias.getBodyInvalidated(*virtualMachine));
    alias.invokeSetCircleBody(*virtualMachine, generated::game::body::static_, 0.0f);
    entity.beforeSimulationUpdate(world);
    const auto circle = PhysicsBodyRef(entity.getPhysicsBody());
    BOOST_TEST(circle->getValid());
    BOOST_TEST(b2Body_GetShapeCount(circle->getBodyId()) == 1);
    BOOST_TEST(b2Body_GetType(circle->getBodyId()) == b2_staticBody);
    BOOST_TEST(!alias.getBodyInvalidated(*virtualMachine));
    alias.invokeSetNoBody(*virtualMachine);
    BOOST_TEST(circle->getValid());
    entity.beforeSimulationUpdate(world);
    BOOST_TEST(!circle->getValid());
    BOOST_TEST(entity.getPhysicsBody() == nullptr);
    BOOST_TEST(!alias.getBodyInvalidated(*virtualMachine));
}

BOOST_AUTO_TEST_CASE(entity_animation_controls_share_source_and_native_storage) {
    auto game = createGame();
    compile(
        "animationControls",
        "fun setPlaybackControls entity:Entity\n"
        "entity.animationDuration = 3\n"
        "entity.animationRepeat = false\n"
        "entity.animationReverse = true\nend"
    );
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    Entity first(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    Entity second(scene, game->getEntityVariables(), 2, 0.0f, 0.0f, 0);
    BOOST_TEST(first.getAnimationDuration() == 1);
    BOOST_TEST(first.getAnimationRepeat());
    BOOST_TEST(!first.getAnimationReverse());
    game->getCurrentContext()->reset(&scene, &second);
    RuntimeValue receiver;
    receiver.setObjectValue(first.getEntityObject());
    virtualMachine->executeFunction(runtime.getScriptFunctionId("setPlaybackControls"), {receiver});
    BOOST_TEST(first.getAnimationDuration() == 3);
    BOOST_TEST(!first.getAnimationRepeat());
    BOOST_TEST(first.getAnimationReverse());
    BOOST_TEST(second.getAnimationDuration() == 1);
    BOOST_TEST(second.getAnimationRepeat());
    BOOST_TEST(!second.getAnimationReverse());
    BOOST_TEST(game->getCurrentContext()->getThisEntity() == &second);

    VirtualMachine caller(&runtime);
    generated::game::Entity alias(caller, first.getEntityObject());
    first.setAnimationDuration(-2);
    first.setAnimationRepeat(true);
    first.setAnimationReverse(false);
    BOOST_TEST(alias.getAnimationDuration(caller) == -2);
    BOOST_TEST(alias.getAnimationRepeat(caller));
    BOOST_TEST(!alias.getAnimationReverse(caller));
    alias.setAnimationDuration(caller, 0);
    BOOST_TEST(first.getAnimationDuration() == 0);
    first.playAnimation("idle", 7, false, true);
    BOOST_TEST(alias.getAnimationDuration(caller) == 7);
    BOOST_TEST(!alias.getAnimationRepeat(caller));
    BOOST_TEST(alias.getAnimationReverse(caller));
    BOOST_TEST(first.getAnimation() == nullptr);

    const auto setArrayPlayback = compile(
        "setArrayPlayback",
        "params other:Entity[]\n"
        "for entity in other\n"
        "entity.animationDuration = 5\nentity.animationRepeat = true\nentity.animationReverse = false\nend"
    );
    executeEntityArrayFunction(*virtualMachine, setArrayPlayback, {&first, &second});
    BOOST_TEST(first.getAnimationDuration() == 5);
    BOOST_TEST(second.getAnimationDuration() == 5);
    BOOST_TEST(first.getAnimationRepeat());
    BOOST_TEST(second.getAnimationRepeat());
    BOOST_TEST(!first.getAnimationReverse());
    BOOST_TEST(!second.getAnimationReverse());
}

BOOST_AUTO_TEST_CASE(entity_animation_identity_shares_source_and_native_storage) {
    auto game = createGame();
    compile(
        "animationIdentity",
        "fun setAnimationIdentity entity:Entity\n"
        "entity.animationName = \"typed\"\n"
        "entity.animationVariant = \"walk\"\n"
        "entity.animationDirection = \"east\"\nend"
    );
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    Entity first(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    Entity second(scene, game->getEntityVariables(), 2, 0.0f, 0.0f, 0);
    VirtualMachine caller(&runtime);
    generated::game::Entity alias(caller, first.getEntityObject());
    BOOST_TEST(first.getAnimationName().empty());
    BOOST_TEST(first.getAnimationVariant() == "idle");
    BOOST_TEST(first.getAnimationDirection() == "south");
    BOOST_TEST(!alias.getAnimationDirty(caller));
    game->getCurrentContext()->reset(&scene, &second);
    RuntimeValue receiver;
    receiver.setObjectValue(first.getEntityObject());
    virtualMachine->executeFunction(runtime.getScriptFunctionId("setAnimationIdentity"), {receiver});
    BOOST_TEST(first.getAnimationName() == "typed");
    BOOST_TEST(first.getAnimationVariant() == "walk");
    BOOST_TEST(first.getAnimationDirection() == "east");
    BOOST_TEST(alias.getAnimationDirty(caller));
    BOOST_TEST(second.getAnimationName().empty());
    BOOST_TEST(second.getAnimationVariant() == "idle");
    BOOST_TEST(second.getAnimationDirection() == "south");
    BOOST_TEST(game->getCurrentContext()->getThisEntity() == &second);

    alias.setAnimationDirty(caller, false);
    first.setAnimationName("typed");
    first.setAnimationVariant("walk");
    first.setAnimationDirection("east");
    BOOST_TEST(!alias.getAnimationDirty(caller));
    const auto& savedName = first.getAnimationName();
    const auto& savedVariant = first.getAnimationVariant();
    const auto& savedDirection = first.getAnimationDirection();
    first.setAnimationName("native");
    first.setAnimationVariant("run");
    first.setAnimationDirection("west");
    BOOST_TEST(savedName == "typed");
    BOOST_TEST(savedVariant == "walk");
    BOOST_TEST(savedDirection == "east");
    BOOST_TEST(alias.getAnimationName(caller) == "native");
    BOOST_TEST(alias.getAnimationVariant(caller) == "run");
    BOOST_TEST(alias.getAnimationDirection(caller) == "west");

    alias.setAnimationDirty(caller, false);
    alias.setAnimationName(caller, "generated");
    BOOST_TEST(first.getAnimationName() == "generated");
    BOOST_TEST(alias.getAnimationDirty(caller));
    alias.setAnimationDirty(caller, false);
    alias.setAnimationVariant(caller, "jump");
    BOOST_TEST(first.getAnimationVariant() == "jump");
    BOOST_TEST(alias.getAnimationDirty(caller));
    alias.setAnimationDirty(caller, false);
    alias.setAnimationDirection(caller, "north");
    BOOST_TEST(first.getAnimationDirection() == "north");
    BOOST_TEST(alias.getAnimationDirty(caller));
    const NomadString embeddedName{"sprite\0name", 11};
    first.setAnimationName(embeddedName);
    BOOST_TEST(alias.getAnimationName(caller) == embeddedName);
    BOOST_TEST(first.getAnimationName() == embeddedName);

    const auto setArrayAnimation = compile(
        "setArrayAnimation",
        "params other:Entity[]\n"
        "for entity in other\n"
        "entity.animationName = \"legacy\"\nentity.animationVariant = \"dash\"\nentity.animationDirection = \"up\"\nend"
    );
    executeEntityArrayFunction(*virtualMachine, setArrayAnimation, {&first, &second});
    for (const auto* entity : {&first, &second}) {
        BOOST_TEST(entity->getAnimationName() == "legacy");
        BOOST_TEST(entity->getAnimationVariant() == "dash");
        BOOST_TEST(entity->getAnimationDirection() == "up");
    }

    BOOST_TEST(game->getCurrentContext()->getThisEntity() == &second);
}

BOOST_AUTO_TEST_CASE(entity_animation_identity_defers_lookup_and_preserves_playback_requests) {
    auto game = createGame();
    compileGameResources(runtime);
    runtime.initializeScripts();
    const auto frameTexture = game->getResources()->getTextures()->createTexture("frames", 2, 2);
    Sprite firstFrame(*game, "identity0", frameTexture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    Sprite secondFrame(*game, "identity1", frameTexture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    Sprite thirdFrame(*game, "identity2", frameTexture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    auto* animations = game->getResources()->getAnimations();
    for (const auto& key : {
        std::vector<NomadString>{"hero", "idle", "south"},
        std::vector<NomadString>{"hero", "idle", "north"},
        std::vector<NomadString>{"hero", "walk", "north"},
        std::vector<NomadString>{"alternate", "idle", "south"}
    }) {
        (void)animations->registerAnimation(key[0], key[1], key[2], {&firstFrame, &secondFrame, &thirdFrame});
    }

    const auto* idleSouth = animations->getAnimation("hero", "idle", "south");
    const auto* idleNorth = animations->getAnimation("hero", "idle", "north");
    const auto* walkNorth = animations->getAnimation("hero", "walk", "north");
    const auto* alternate = animations->getAnimation("alternate", "idle", "south");
    Scene scene(game.get(), 1);
    Entity entity(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    generated::game::Entity alias(*virtualMachine, entity.getEntityObject());
    entity.setName("hero");
    entity.setAnimationDuration(4);
    entity.update(&scene);
    BOOST_TEST(entity.getAnimation() == nullptr);
    alias.setAnimationName(*virtualMachine, "hero");
    BOOST_TEST(entity.getAnimation() == nullptr);
    BOOST_TEST(alias.getAnimationDirty(*virtualMachine));
    entity.update(&scene);
    BOOST_TEST(entity.getAnimation() == idleSouth);
    checkSprite(entity, secondFrame);
    BOOST_TEST(!alias.getAnimationDirty(*virtualMachine));
    alias.setAnimationName(*virtualMachine, "hero");
    alias.setAnimationVariant(*virtualMachine, "idle");
    alias.setAnimationDirection(*virtualMachine, "south");
    BOOST_TEST(!alias.getAnimationDirty(*virtualMachine));
    entity.update(&scene);
    checkSprite(entity, secondFrame);

    alias.setAnimationDirection(*virtualMachine, "north");
    BOOST_TEST(entity.getAnimation() == idleSouth);
    entity.update(&scene);
    BOOST_TEST(entity.getAnimation() == idleNorth);
    entity.setAnimationVariant("walk");
    BOOST_TEST(entity.getAnimation() == idleNorth);
    entity.update(&scene);
    BOOST_TEST(entity.getAnimation() == walkNorth);
    entity.setSprite(&firstFrame);
    alias.setAnimationVariant(*virtualMachine, "walk");
    entity.update(&scene);
    BOOST_TEST(entity.getAnimation() == nullptr);
    checkSprite(entity, firstFrame);

    entity.playAnimation("walk", 4, true, false);
    BOOST_TEST(alias.getAnimationDirty(*virtualMachine));
    entity.update(&scene);
    BOOST_TEST(entity.getAnimation() == walkNorth);
    entity.setSprite(&firstFrame);
    entity.playAnimation("walk", 4, true, false, ClosureRef{});
    BOOST_TEST(alias.getAnimationDirty(*virtualMachine));
    entity.update(&scene);
    BOOST_TEST(entity.getAnimation() == walkNorth);

    alias.setAnimationName(*virtualMachine, "");
    alias.setAnimationVariant(*virtualMachine, "idle");
    alias.setAnimationDirection(*virtualMachine, "south");
    entity.update(&scene);
    BOOST_TEST(entity.getAnimation() == idleSouth);
    entity.setName("alternate");
    BOOST_TEST(!alias.getAnimationDirty(*virtualMachine));
    entity.update(&scene);
    BOOST_TEST(entity.getAnimation() == idleSouth);
    entity.playAnimation("idle", 4, true, false);
    entity.update(&scene);
    BOOST_TEST(entity.getAnimation() == alternate);

    alias.setAnimationVariant(*virtualMachine, "missing");
    BOOST_TEST(entity.getAnimation() == alternate);
    entity.update(&scene);
    BOOST_TEST(entity.getAnimation() == nullptr);
    BOOST_TEST(entity.getSprite() == nullptr);
    BOOST_TEST(!alias.getAnimationDirty(*virtualMachine));
    alias.setAnimationVariant(*virtualMachine, "missing");
    entity.update(&scene);
    BOOST_TEST(!alias.getAnimationDirty(*virtualMachine));
    BOOST_TEST(entity.getAnimation() == nullptr);
}

BOOST_AUTO_TEST_CASE(entity_source_animation_controls_preserve_countdown_and_callback_reload) {
    auto game = createGame();
    compileGameResources(runtime);
    auto completions = 0;
    Entity* animatedEntity = nullptr;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "recordAnimationCompletion",
        [&](VirtualMachine*) {
            ++completions;
            BOOST_TEST(game->getCurrentContext()->getThisEntity() == animatedEntity);
        },
        {},
        runtime.getVoidType(),
        ""
    ).isValid());
    compile(
        "animationTiming",
        "fun beginAnimation target:Entity\n"
        "target.playAnimation \"idle\" 2 true false\n"
        "target.playAnimationThen \"idle\" 2 true false fun\n"
        "assert this.id == target.id\n"
        "this.animationDuration = 3\nrecordAnimationCompletion\nend\nend"
    );
    runtime.initializeScripts();
    const auto frameTexture = game->getResources()->getTextures()->createTexture("frames", 2, 2);
    Sprite firstFrame(*game, "clock0", frameTexture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    Sprite secondFrame(*game, "clock1", frameTexture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    Sprite thirdFrame(*game, "clock2", frameTexture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    auto* animations = game->getResources()->getAnimations();
    (void)animations->registerAnimation("clock", "idle", "south", {&firstFrame, &secondFrame, &thirdFrame});
    const auto* animation = animations->getAnimation("clock", "idle", "south");
    BOOST_REQUIRE(animation != nullptr);
    Scene scene(game.get(), 1);
    Entity entity(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    animatedEntity = &entity;
    entity.setAnimationName("clock");
    game->getCurrentContext()->reset(&scene, &entity);
    RuntimeValue receiver;
    receiver.setObjectValue(entity.getEntityObject());
    virtualMachine->executeFunction(runtime.getScriptFunctionId("beginAnimation"), {receiver});
    generated::game::Entity alias(*virtualMachine, entity.getEntityObject());
    BOOST_TEST(alias.getAnimationDuration(*virtualMachine) == 2);
    BOOST_TEST(completions == 0);
    entity.update(&scene);
    BOOST_TEST(entity.getAnimation() == animation);
    checkSprite(entity, secondFrame);
    alias.setAnimationDuration(*virtualMachine, 4);
    entity.update(&scene);
    checkSprite(entity, secondFrame);
    entity.update(&scene);
    checkSprite(entity, thirdFrame);
    alias.setAnimationDuration(*virtualMachine, 0);
    for (auto index = 0; index < 3; ++index) {
        entity.update(&scene);
        checkSprite(entity, thirdFrame);
        BOOST_TEST(completions == 0);
    }

    entity.update(&scene);
    checkSprite(entity, firstFrame);
    BOOST_TEST(entity.getAnimation() == animation);
    BOOST_TEST(completions == 1);
    BOOST_TEST(alias.getAnimationDuration(*virtualMachine) == 3);
    for (auto index = 0; index < 2; ++index) {
        entity.update(&scene);
        checkSprite(entity, firstFrame);
    }

    entity.update(&scene);
    checkSprite(entity, secondFrame);
    alias.setAnimationReverse(*virtualMachine, true);
    alias.setAnimationRepeat(*virtualMachine, false);
    for (auto index = 0; index < 2; ++index) {
        entity.update(&scene);
        checkSprite(entity, secondFrame);
    }

    entity.update(&scene);
    BOOST_TEST(entity.getAnimation() == nullptr);
    checkSprite(entity, firstFrame);
    BOOST_TEST(completions == 2);
    entity.update(&scene);
    BOOST_TEST(completions == 2);
    entity.playAnimation("idle", 0, true, false);
    entity.update(&scene);
    checkSprite(entity, secondFrame);
    entity.update(&scene);
    checkSprite(entity, thirdFrame);
    entity.setAnimationDuration(-1);
    entity.update(&scene);
    checkSprite(entity, firstFrame);
    entity.update(&scene);
    checkSprite(entity, secondFrame);
    BOOST_TEST(completions == 2);
}

BOOST_AUTO_TEST_CASE(entity_empty_animation_frames_suspend_and_resume_without_resetting_playback_state) {
    auto game = createGame();
    compileGameResources(runtime);
    auto completions = 0;
    std::vector<NomadInteger> completedEntities;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "recordEmptyAnimationCompletion",
        [&](VirtualMachine* active) {
            ++completions;
            completedEntities.push_back(active->getIntegerParameter(0));
            const auto* entity = game->getCurrentContext()->getThisEntity();
            BOOST_REQUIRE(entity != nullptr);
            BOOST_TEST(active->getIntegerParameter(0) == entity->getId());
        },
        {defParameter("entityId", runtime.getIntegerType(), "")},
        runtime.getVoidType(),
        ""
    ).isValid());
    const auto completionFactory = compile("emptyAnimationFrames", R"nomad(
fun retainEmptyAnimationEnd operation:Entity.OnAnimationEnd
    return operation
end
fun removeAnimationFrames value:Animation
    frames = value.frames
    value.frames = new Sprite[0]
    assert value.frameCount == 0
    return frames
end
return retainEmptyAnimationEnd fun
    recordEmptyAnimationCompletion this.id
end
)nomad");
    runtime.initializeScripts();
    const auto completionValue = Interpreter(*virtualMachine).runFunction(completionFactory, {});
    const ClosureRef completion(completionValue.getValue().asObject<Closure>());
    const auto texture = game->getResources()->getTextures()->createTexture("frames", 2, 2);
    Sprite first(*game, "first", texture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    Sprite second(*game, "second", texture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    Sprite third(*game, "third", texture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    Animation animation(*game, "clip", "idle", "south", {&first, &second, &third});
    auto descriptor = animation.getDescriptor();
    Scene scene(game.get(), 1);
    Entity entity(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    entity.setAnimationDuration(4);
    entity.setOnAnimationEnd(completion);
    entity.setAnimation(&animation);
    entity.update(&scene);
    checkSprite(entity, second);
    const generated::game::Entity state(*virtualMachine, entity.getEntityObject());
    BOOST_TEST(state.getAnimationFrameIndex(*virtualMachine) == 1);
    BOOST_TEST(state.getAnimationCountdown(*virtualMachine) == 4);
    const Interpreter interpreter(*virtualMachine);
    const auto value = descriptor.toValue(*virtualMachine);
    const auto frames = getBindingArrayValue(interpreter.runFunction(
        runtime.getScriptFunctionId("removeAnimationFrames"),
        {&value, 1}
    ));
    for (auto index = 0; index < 3; ++index) {
        entity.update(&scene);
        BOOST_TEST(entity.getSprite() == nullptr);
        BOOST_TEST(entity.getAnimation() == &animation);
        BOOST_TEST(state.getAnimationFrameIndex(*virtualMachine) == 1);
        BOOST_TEST(state.getAnimationCountdown(*virtualMachine) == 4);
        BOOST_TEST(completions == 0);
    }

    descriptor.setFrames(*virtualMachine, frames);
    entity.update(&scene);
    checkSprite(entity, second);
    BOOST_TEST(state.getAnimationFrameIndex(*virtualMachine) == 1);
    BOOST_TEST(state.getAnimationCountdown(*virtualMachine) == 3);
    for (auto index = 0; index < 3; ++index) {
        entity.update(&scene);
    }

    checkSprite(entity, third);
    BOOST_TEST(completions == 0);
    for (auto index = 0; index < 4; ++index) {
        entity.update(&scene);
    }

    checkSprite(entity, first);
    BOOST_TEST(completions == 1);
    Animation empty(*game, "empty", "idle", "south", {});
    BOOST_TEST(!empty.getLastFrame().has_value());
    Entity reverse(scene, game->getEntityVariables(), 2, 0.0f, 0.0f, 0);
    reverse.setAnimationReverse(true);
    reverse.setAnimationRepeat(false);
    reverse.setOnAnimationEnd(completion);
    reverse.setAnimation(&empty);
    const generated::game::Entity reverseState(*virtualMachine, reverse.getEntityObject());
    for (auto index = 0; index < 3; ++index) {
        reverse.update(&scene);
        BOOST_TEST(reverse.getSprite() == nullptr);
        BOOST_TEST(reverse.getAnimation() == &empty);
        BOOST_TEST(reverseState.getAnimationFrameIndex(*virtualMachine) == 0);
        BOOST_TEST(reverseState.getAnimationCountdown(*virtualMachine) == 0);
        BOOST_TEST(completions == 1);
    }

    auto emptyDescriptor = empty.getDescriptor();
    emptyDescriptor.setFrames(*virtualMachine, frames);
    reverse.update(&scene);
    BOOST_TEST(reverse.getAnimation() == nullptr);
    checkSprite(reverse, first);
    BOOST_TEST(completions == 2);
    BOOST_TEST(completedEntities == std::vector<NomadInteger>({1, 2}), boost::test_tools::per_element());
}

BOOST_AUTO_TEST_CASE(entity_selected_sprite_retains_shared_metadata_without_its_input_adapter) {
    auto game = createGame();
    compileGameResources(runtime);
    runtime.initializeScripts();
    const auto texture = game->getResources()->getTextures()->createTexture("frames", 2, 2);
    Scene scene(game.get(), 1);
    Entity entity(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    const auto objectsBefore = Runtime::getObjectCount();
    {
        Sprite original(*game, "selected", texture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
        entity.setSprite(&original);
        auto alias = original.getDescriptor();
        alias.setName(*virtualMachine, "shared");
        checkSprite(entity, original);
    }

    BOOST_REQUIRE(entity.getSprite() != nullptr);
    BOOST_TEST(entity.getSpriteName() == "shared");
    BOOST_TEST(entity.getSprite()->getTexture() == texture.get());
    entity.setSprite(entity.getSprite());
    BOOST_TEST(entity.getSpriteName() == "shared");
    entity.setSprite(nullptr);
    BOOST_TEST(entity.getSprite() == nullptr);
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(entity_completion_can_empty_source_frames_before_countdown_reload) {
    auto game = createGame();
    compileGameResources(runtime);
    auto completions = 0;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "recordEmptyAnimationCompletion",
        [&](VirtualMachine*) { ++completions; },
        {},
        runtime.getVoidType(),
        ""
    ).isValid());
    compile("emptyFramesAtCompletion", R"nomad(
fun beginEmptyingAnimation target:Entity clip:Animation
    target.playAnimationThen "idle" 3 true false fun
        clip.frames = new Sprite[0]
        recordEmptyAnimationCompletion
    end
end
)nomad");
    runtime.initializeScripts();
    const auto texture = game->getResources()->getTextures()->createTexture("frames", 2, 2);
    Sprite first(*game, "first", texture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    Sprite second(*game, "second", texture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    auto* animations = game->getResources()->getAnimations();
    (void)animations->registerAnimation("clip", "idle", "south", {&first, &second});
    const auto* animation = animations->getAnimation("clip", "idle", "south");
    BOOST_REQUIRE(animation != nullptr);
    auto descriptor = animation->getDescriptor();
    const auto frames = descriptor.getFrames(*virtualMachine);
    Scene scene(game.get(), 1);
    Entity entity(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    entity.setAnimationName("clip");
    const generated::game::Entity state(*virtualMachine, entity.getEntityObject());
    const std::array arguments{state.toValue(*virtualMachine), descriptor.toValue(*virtualMachine)};
    const Interpreter interpreter(*virtualMachine);
    (void)interpreter.runFunction(runtime.getScriptFunctionId("beginEmptyingAnimation"), arguments);
    for (auto index = 0; index < 4; ++index) {
        entity.update(&scene);
    }

    BOOST_TEST(completions == 1);
    BOOST_TEST(animation->getFrameCount() == 0U);
    BOOST_TEST(entity.getSprite() == nullptr);
    BOOST_TEST(entity.getAnimation() == animation);
    BOOST_TEST(state.getAnimationFrameIndex(*virtualMachine) == 0);
    BOOST_TEST(state.getAnimationCountdown(*virtualMachine) == 0);
    for (auto index = 0; index < 3; ++index) {
        entity.update(&scene);
        BOOST_TEST(state.getAnimationCountdown(*virtualMachine) == 0);
        BOOST_TEST(completions == 1);
    }

    descriptor.setFrames(*virtualMachine, frames);
    entity.update(&scene);
    checkSprite(entity, second);
    BOOST_TEST(state.getAnimationFrameIndex(*virtualMachine) == 1);
    BOOST_TEST(state.getAnimationCountdown(*virtualMachine) == 3);
    BOOST_TEST(completions == 1);
}

BOOST_AUTO_TEST_CASE(entity_animation_requests_share_source_callbacks_and_validate_native_adapters) {
    auto game = createGame();
    BOOST_TEST(runtime.getFunctionId("other.playAnimation").isInvalid());
    BOOST_TEST(runtime.getFunctionId("other.playAnimationAndThen").isInvalid());
    compile(
        "animationRequests",
        "fun retainAnimationEnd operation:Entity.OnAnimationEnd\nreturn operation\nend\n"
        "fun requestAnimation targets:Entity[]\n"
        "completion = retainAnimationEnd fun\nthis.opacity = 0.25\nend\n"
        "for target in targets\n"
        "target.playAnimationThen \"walk\" -2 false true completion\nend\nend\n"
        "fun namedAnimationCompletion\nreturn retainAnimationEnd fun\nend\nend\n"
        "fun invalidAnimationResult\nreturn 7\nend\n"
        "fun invalidAnimationParameter value:int\nreturn\nend\n"
        "fun receiverlessAnimationCompletion\nend\n"
        "fun explicitAnimationEntity target:Entity\nend"
    );
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    Entity entity(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    Entity other(scene, game->getEntityVariables(), 2, 0.0f, 0.0f, 0);
    Entity companion(scene, game->getEntityVariables(), 3, 0.0f, 0.0f, 0);
    game->getCurrentContext()->reset(&scene, &other);
    {
        VirtualMachine caller(&runtime);
        const auto targets = Array1dObjectRef::adopt(new Array1dObject(runtime.getTypeByName("Entity"), 2));
        RuntimeValue target;
        target.setObjectValue(entity.getEntityObject());
        targets->setValue(0, target);
        target.setObjectValue(companion.getEntityObject());
        targets->setValue(1, target);
        RuntimeValue values;
        values.setObjectValue(targets.get());
        caller.executeFunction(runtime.getScriptFunctionId("requestAnimation"), {values});
        const auto emptyTargets = Array1dObjectRef::adopt(new Array1dObject(runtime.getTypeByName("Entity"), 0));
        values.setObjectValue(emptyTargets.get());
        caller.executeFunction(runtime.getScriptFunctionId("requestAnimation"), {values});
    }

    generated::game::Entity alias(*virtualMachine, entity.getEntityObject());
    const auto sourceCompletion = alias.getOnAnimationEnd(*virtualMachine);
    BOOST_REQUIRE(sourceCompletion.getClosure() != nullptr);
    BOOST_TEST(!sourceCompletion.getClosure()->isEmpty());
    BOOST_TEST(entity.getAnimationVariant() == "walk");
    BOOST_TEST(entity.getAnimationDuration() == -2);
    BOOST_TEST(!entity.getAnimationRepeat());
    BOOST_TEST(entity.getAnimationReverse());
    BOOST_TEST(entity.getOpacity() == 1.0f);
    BOOST_TEST(other.getAnimationVariant() == "idle");
    BOOST_TEST(game->getCurrentContext()->getThisEntity() == &other);
    const generated::game::Entity companionAlias(*virtualMachine, companion.getEntityObject());
    BOOST_TEST(companionAlias.getOnAnimationEnd(*virtualMachine).getClosure().get() ==
        sourceCompletion.getClosure().get());
    sourceCompletion.invoke(*virtualMachine, alias);
    sourceCompletion.invoke(*virtualMachine, companionAlias);
    BOOST_TEST(entity.getOpacity() == 0.25f);
    BOOST_TEST(companion.getOpacity() == 0.25f);
    BOOST_TEST(other.getOpacity() == 1.0f);
    const auto namedValue = Interpreter(*virtualMachine).runFunction(
        runtime.getScriptFunctionId("namedAnimationCompletion"),
        {}
    );
    const ClosureRef named(namedValue.getValue().asObject<Closure>());
    entity.playAnimation("idle", 5, true, false, named);
    const auto completion = alias.getOnAnimationEnd(*virtualMachine);
    BOOST_REQUIRE(completion.getClosure() != nullptr);
    BOOST_TEST(completion.getClosure().get() == named.get());
    alias.setAnimationDirty(*virtualMachine, false);
    const std::array invalidCallbacks{
        virtualMachine->createClosure(&runtime, runtime.getScriptFunctionId("invalidAnimationResult")),
        virtualMachine->createClosure(&runtime, runtime.getScriptFunctionId("invalidAnimationParameter")),
        virtualMachine->createClosure(&runtime, runtime.getScriptFunctionId("receiverlessAnimationCompletion")),
        virtualMachine->createClosure(&runtime, runtime.getScriptFunctionId("explicitAnimationEntity"))
    };
    const auto objectsBeforeRejection = Runtime::getObjectCount();
    for (const auto& invalid : invalidCallbacks) {
        BOOST_CHECK_THROW(entity.playAnimation("rejected", 8, false, true, invalid), NomadException);
        BOOST_CHECK_THROW(entity.setOnAnimationEnd(invalid), NomadException);
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBeforeRejection);
    BOOST_TEST(alias.getOnAnimationEnd(*virtualMachine).getClosure().get() == completion.getClosure().get());
    BOOST_TEST(entity.getAnimationVariant() == "idle");
    BOOST_TEST(entity.getAnimationDuration() == 5);
    BOOST_TEST(entity.getAnimationRepeat());
    BOOST_TEST(!entity.getAnimationReverse());
    BOOST_TEST(!alias.getAnimationDirty(*virtualMachine));
    entity.setOnAnimationEnd({});
    const auto cleared = alias.getOnAnimationEnd(*virtualMachine);
    BOOST_CHECK(cleared.getClosure() == nullptr || cleared.getClosure()->isEmpty());
    BOOST_TEST(!alias.getAnimationDirty(*virtualMachine));
    entity.setOnAnimationEnd(sourceCompletion.getClosure());
    BOOST_TEST(alias.getOnAnimationEnd(*virtualMachine).getClosure().get() == sourceCompletion.getClosure().get());
    BOOST_TEST(!alias.getAnimationDirty(*virtualMachine));
    entity.playAnimation("idle", 5, true, false, ClosureRef{});
    const auto withoutCompletion = alias.getOnAnimationEnd(*virtualMachine);
    BOOST_CHECK(withoutCompletion.getClosure() == nullptr || withoutCompletion.getClosure()->isEmpty());
    BOOST_TEST(alias.getAnimationDirty(*virtualMachine));
}

BOOST_AUTO_TEST_CASE(entity_animation_messages_reject_receivers_removed_before_countdown_reload) {
    auto game = createGame();
    compileGameResources(runtime);
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "removeAnimatedEntity",
        [&](VirtualMachine*) {
            auto* context = game->getCurrentContext();
            context->getScene()->removeEntity(context->getThisEntity());
        },
        {},
        runtime.getVoidType(),
        ""
    ).isValid());
    compile(
        "removedAnimationReceiver",
        "fun installAnimationRemoval target:Entity\n"
        "target.playAnimationThen \"idle\" 1 true false fun\nremoveAnimatedEntity\nend\nend\n"
    );
    runtime.initializeScripts();
    const auto texture = game->getResources()->getTextures()->createTexture("frames", 2, 2);
    Sprite frame(*game, "removed0", texture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    (void)game->getResources()->getAnimations()->registerAnimation(
        "removed",
        "idle",
        "south",
        {&frame}
    );
    Scene scene(game.get(), 1);
    auto entity = std::make_unique<Entity>(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    entity->setAnimationName("removed");
    const auto reference = generated::game::Entity(
        *virtualMachine,
        entity->getEntityObject()
    ).toValue(*virtualMachine);
    scene.addEntity(std::move(entity));
    (void)Interpreter(*virtualMachine).runFunction(
        runtime.getScriptFunctionId("installAnimationRemoval"),
        {&reference, 1}
    );
    const auto frameNumber = scene.getFrameNumber();
    BOOST_CHECK_EXCEPTION(
        scene.update(game.get()),
        NomadException,
        [](const NomadException& error) {
            return NomadStringView(error.what()).find("Entity is no longer available") != NomadStringView::npos;
        }
    );
    BOOST_TEST(scene.getEntityById(1) == nullptr);
    BOOST_TEST(scene.getFrameNumber() == frameNumber);
    game->getCurrentContext()->reset(nullptr, nullptr);
}

BOOST_AUTO_TEST_CASE(entity_animation_callbacks_release_on_replacement_clear_and_detach) {
    auto game = createGame();
    const auto factoryId = compile(
        "makeRetainedAnimationCompletion",
        "params target:Entity\n"
        "fun retain operation:Entity.OnAnimationEnd\nreturn operation\nend\n"
        "return retain fun\ntarget.opacity = 0.25\nend"
    );
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    const Interpreter interpreter(*virtualMachine);
    const auto objectsBefore = Runtime::getObjectCount();
    ClosureRef callback;
    EntityObjectRef retainedEntity;
    {
        Entity entity(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
        {
            RuntimeValue receiver;
            receiver.setObjectValue(entity.getEntityObject());
            const InterpreterValue argument(runtime.getTypeByName("Entity"), receiver);
            const auto value = interpreter.runFunction(factoryId, {&argument, 1});
            callback = ClosureRef(value.getValue().asObject<Closure>());
        }

        const auto references = callback->getReferenceCount();
        entity.setOnAnimationEnd(callback);
        BOOST_TEST(callback->getReferenceCount() == references + 1);
        entity.playAnimation("idle", 1, true, false);
        BOOST_TEST(callback->getReferenceCount() == references);
        entity.playAnimation("idle", 1, true, false, callback);
        BOOST_TEST(callback->getReferenceCount() == references + 1);
        entity.setOnAnimationEnd({});
        BOOST_TEST(callback->getReferenceCount() == references);
        entity.setOnAnimationEnd(callback);
        BOOST_TEST(callback->getReferenceCount() == references + 1);
        retainedEntity = EntityObjectRef(entity.getEntityObject());
    }

    BOOST_TEST(callback->getReferenceCount() == 1U);
    BOOST_TEST(retainedEntity->asScriptObject() == nullptr);
    callback.reset();
    retainedEntity.reset();
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(entity_animation_rearming_preserves_captures_native_context_and_next_completion) {
    auto game = createGame();
    compileGameResources(runtime);
    std::vector<NomadInteger> stages;
    Entity* animatedEntity = nullptr;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "recordAnimationStage",
        [&](VirtualMachine* active) {
            stages.push_back(active->getIntegerParameter(0));
            BOOST_TEST(active == virtualMachine.get());
            BOOST_TEST(game->getCurrentContext()->getThisEntity() == animatedEntity);
        },
        {defParameter("stage", runtime.getIntegerType(), "")},
        runtime.getVoidType(),
        ""
    ).isValid());
    compile(
        "retainAnimationCompletion",
        "params operation:Entity.OnAnimationEnd\nreturn operation"
    );
    compileObjectScript(
        "Entity",
        "entities.animationOwner",
        "fun createAnimationCompletion target:Entity\n"
        "owner = this\n"
        "return retainAnimationCompletion fun\n"
        "this.opacity = 0.25\nowner.opacity = 0.5\nrecordAnimationStage 1\n"
        "target.playAnimationThen \"idle\" 1 true false fun\nrecordAnimationStage 2\nend\n"
        "assert this.opacity == 0.25\nassert owner.opacity == 0.5\nend\nend"
    );
    runtime.initializeScripts();
    const auto frameTexture = game->getResources()->getTextures()->createTexture("frames", 2, 2);
    Sprite first(*game, "rearm0", frameTexture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    Sprite second(*game, "rearm1", frameTexture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    auto* animations = game->getResources()->getAnimations();
    (void)animations->registerAnimation("callback", "idle", "south", {&first, &second});
    Scene scene(game.get(), 1);
    Entity owner(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    Entity target(scene, game->getEntityVariables(), 2, 0.0f, 0.0f, 0);
    animatedEntity = &target;
    target.setName("callback");
    const auto* type = runtime.getTypeByName("Entity");
    const auto factory = runtime.resolveMethod(type, "createAnimationCompletion", {type});
    BOOST_REQUIRE(factory.isResolved());
    {
        VirtualMachine caller(&runtime);
        const Interpreter interpreter(caller);
        RuntimeValue ownerValue;
        ownerValue.setObjectValue(owner.getEntityObject());
        RuntimeValue targetValue;
        targetValue.setObjectValue(target.getEntityObject());
        const InterpreterValue receiver(type, ownerValue);
        const InterpreterValue argument(type, targetValue);
        const auto value = interpreter.runObjectMethod(receiver, factory.id, {&argument, 1});
        target.playAnimation("idle", 1, true, false, ClosureRef(value.getValue().asObject<Closure>()));
    }

    game->getCurrentContext()->reset(&scene, &owner);
    target.update(&scene);
    target.update(&scene);
    BOOST_TEST(stages == std::vector<NomadInteger>({1}), boost::test_tools::per_element());
    BOOST_TEST(owner.getOpacity() == 0.5f);
    BOOST_TEST(target.getOpacity() == 0.25f);
    target.update(&scene);
    target.update(&scene);
    BOOST_TEST(stages == std::vector<NomadInteger>({1, 2}), boost::test_tools::per_element());
    target.playAnimation("idle", 1, true, false);
    target.update(&scene);
    target.update(&scene);
    BOOST_TEST(stages == std::vector<NomadInteger>({1, 2}), boost::test_tools::per_element());
}

BOOST_AUTO_TEST_CASE(entity_animation_clip_changes_preserve_frame_index_and_reverse_boundary) {
    auto game = createGame();
    compileGameResources(runtime);
    auto completions = 0;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "recordAnimationBoundary",
        [&](VirtualMachine*) { ++completions; },
        {},
        runtime.getVoidType(),
        ""
    ).isValid());
    const auto completionFactory = compile(
        "animationBoundary",
        "fun retainAnimationBoundary operation:Entity.OnAnimationEnd\nreturn operation\nend\n"
        "return retainAnimationBoundary fun\nrecordAnimationBoundary\nend"
    );
    runtime.initializeScripts();
    const auto completionValue = Interpreter(*virtualMachine).runFunction(completionFactory, {});
    const ClosureRef completion(completionValue.getValue().asObject<Closure>());
    const auto frameTexture = game->getResources()->getTextures()->createTexture("frames", 2, 2);
    Sprite first(*game, "boundary0", frameTexture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    Sprite second(*game, "boundary1", frameTexture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    Sprite third(*game, "boundary2", frameTexture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    Sprite fourth(*game, "boundary3", frameTexture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    Animation original(*game, "original", "idle", "south", {&first, &second, &third});
    Animation replacement(*game, "replacement", "idle", "south", {&first, &second, &third, &fourth});
    Scene scene(game.get(), 1);
    Entity entity(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    entity.setAnimationDuration(3);
    entity.setOnAnimationEnd(completion);
    entity.setAnimation(&original);
    checkSprite(entity, first);
    entity.update(&scene);
    checkSprite(entity, second);
    entity.update(&scene);
    entity.setAnimation(&original);
    entity.update(&scene);
    checkSprite(entity, second);
    entity.update(&scene);
    checkSprite(entity, third);
    entity.setAnimation(&replacement);
    checkSprite(entity, first);
    entity.update(&scene);
    checkSprite(entity, fourth);
    BOOST_TEST(completions == 0);

    entity.setAnimationDuration(1);
    entity.setAnimationReverse(true);
    entity.setAnimation(&original);
    checkSprite(entity, third);
    entity.update(&scene);
    checkSprite(entity, third);
    entity.update(&scene);
    checkSprite(entity, second);
    entity.update(&scene);
    checkSprite(entity, third);
    BOOST_TEST(completions == 1);
    entity.setAnimationRepeat(false);
    entity.update(&scene);
    checkSprite(entity, second);
    entity.update(&scene);
    checkSprite(entity, first);
    BOOST_TEST(entity.getAnimation() == nullptr);
    BOOST_TEST(completions == 2);
    entity.update(&scene);
    BOOST_TEST(completions == 2);
}

BOOST_AUTO_TEST_CASE(entity_animation_completion_stops_or_replaces_before_countdown_reload) {
    auto game = createGame();
    compileGameResources(runtime);
    const auto frameTexture = game->getResources()->getTextures()->createTexture("frames", 2, 2);
    Sprite first(*game, "completion0", frameTexture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    Sprite second(*game, "completion1", frameTexture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    Sprite third(*game, "completion2", frameTexture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    Sprite replacementFirst(*game, "replacement0", frameTexture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    Sprite replacementSecond(*game, "replacement1", frameTexture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    Sprite stopped(*game, "stopped", frameTexture, Rectangle{0, 0, 2, 2}, Rectangle{0, 0, 2, 2});
    Animation original(*game, "original", "idle", "south", {&first, &second, &third});
    Animation replacement(*game, "replacement", "idle", "south", {&replacementFirst, &replacementSecond});
    Entity* animatedEntity = nullptr;
    auto completions = 0;
    auto replaceOnCompletion = false;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "changeAnimationAtCompletion",
        [&](VirtualMachine*) {
            ++completions;
            BOOST_TEST(game->getCurrentContext()->getThisEntity() == animatedEntity);
            BOOST_TEST(animatedEntity->getAnimation() == &original);
            checkSprite(*animatedEntity, third);
            if (replaceOnCompletion) {
                animatedEntity->setAnimationDuration(3);
                animatedEntity->setAnimation(&replacement);
            } else {
                animatedEntity->setSprite(&stopped);
            }
        },
        {},
        runtime.getVoidType(),
        ""
    ).isValid());
    const auto completionFactory = compile(
        "changeAnimationCompletion",
        "fun retainAnimationChange operation:Entity.OnAnimationEnd\nreturn operation\nend\n"
        "return retainAnimationChange fun\nchangeAnimationAtCompletion\nend"
    );
    runtime.initializeScripts();
    const auto completionValue = Interpreter(*virtualMachine).runFunction(completionFactory, {});
    const ClosureRef completion(completionValue.getValue().asObject<Closure>());
    Scene scene(game.get(), 1);
    Entity entity(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    animatedEntity = &entity;
    entity.setAnimationDuration(1);
    entity.setOnAnimationEnd(completion);
    entity.setAnimation(&original);
    for (auto index = 0; index < 3; ++index) {
        entity.update(&scene);
    }

    BOOST_TEST(completions == 1);
    BOOST_TEST(entity.getAnimation() == nullptr);
    checkSprite(entity, stopped);
    entity.update(&scene);
    BOOST_TEST(completions == 1);
    checkSprite(entity, stopped);
    replaceOnCompletion = true;
    entity.setAnimation(&original);
    for (auto index = 0; index < 3; ++index) {
        entity.update(&scene);
    }

    BOOST_TEST(completions == 2);
    BOOST_TEST(entity.getAnimation() == &replacement);
    checkSprite(entity, replacementFirst);
    for (auto index = 0; index < 2; ++index) {
        entity.update(&scene);
        checkSprite(entity, replacementFirst);
        BOOST_TEST(completions == 2);
    }

    entity.update(&scene);
    checkSprite(entity, replacementSecond);
    BOOST_TEST(completions == 2);
}

BOOST_AUTO_TEST_CASE(plain_entity_animation_advancement_runs_in_nomad_without_native_resources) {
    auto game = createGame();
    compileObjectScript(
        "Entity",
        "entities.animationState",
        R"nomad(
fun verifyAnimationFrameState
    first = new Entity 1 0.0 0.0
    second = new Entity 2 0.0 0.0
    assert first.animationFrameIndex == 0
    assert first.animationCountdown == 0
    first.animationCountdown = 2
    assert !(first.advanceAnimationCountdown)
    assert first.animationCountdown == 1
    assert (first.advanceAnimationCountdown)
    assert first.animationCountdown == 0
    assert (first.advanceAnimationCountdown)
    assert first.animationCountdown == -1

    assert !(first.advanceAnimationFrame 3)
    assert first.animationFrameIndex == 1
    assert !(first.advanceAnimationFrame 3)
    assert first.animationFrameIndex == 2
    assert (first.advanceAnimationFrame 3)
    assert first.animationFrameIndex == 0

    first.animationReverse = true
    first.animationFrameIndex = 2
    assert !(first.advanceAnimationFrame 3)
    assert first.animationFrameIndex == 1
    assert (first.advanceAnimationFrame 3)
    assert first.animationFrameIndex == 2
    first.animationFrameIndex = 0
    assert (first.advanceAnimationFrame 1)
    assert first.animationFrameIndex == 0

    first.animationRepeat = false
    assert (first.advanceAnimationFrame 1)
    assert first.animationFrameIndex == -1
    first.animationFrameIndex = 1
    assert (first.advanceAnimationFrame 3)
    assert first.animationFrameIndex == 0
    first.animationReverse = false
    first.animationFrameIndex = 2
    assert (first.advanceAnimationFrame 3)
    assert first.animationFrameIndex == 3

    first.animationDuration = 0
    first.reloadAnimationCountdown
    assert first.animationCountdown == 0
    assert (first.advanceAnimationCountdown)
    first.animationDuration = -2
    first.reloadAnimationCountdown
    assert first.animationCountdown == -2
    assert (first.advanceAnimationCountdown)
    assert first.animationCountdown == -3
    first.animationDuration = 4
    first.reloadAnimationCountdown
    assert first.animationCountdown == 4
    assert !(first.advanceAnimationCountdown)
    assert first.animationCountdown == 3
    assert second.animationFrameIndex == 0
    assert second.animationCountdown == 0

    first.animationDirty = false
    first.playAnimation "walk" -2 false true
    assert first.animationVariant == "walk"
    assert first.animationDuration == -2
    assert !first.animationRepeat
    assert first.animationReverse
    assert first.animationDirty
    assert first.animationFrameIndex == 3
    assert first.animationCountdown == 3
    assert (Entity.OnAnimationEnd.isEmpty first.onAnimationEnd)
    first.animationDirty = false
    first.playAnimation "walk" -2 false true
    assert first.animationDirty
    first.playAnimationThen "idle" 3 true false fun
        this.opacity = 0.5
        second.opacity = 0.25
    end

    assert second.opacity == 1.0
    assert !(Entity.OnAnimationEnd.isEmpty first.onAnimationEnd)
    first.onAnimationEnd.invoke first
    assert first.opacity == 0.5
    assert second.opacity == 0.25
    first.playAnimation "idle" 3 true false
    assert (Entity.OnAnimationEnd.isEmpty first.onAnimationEnd)
end
)nomad"
    );
    runtime.initializeScripts();
    const auto verification = runtime.resolveMethod(
        runtime.getTypeByName("Entity"),
        "verifyAnimationFrameState",
        {}
    );
    BOOST_REQUIRE(verification.isResolved());
    const Interpreter interpreter(*virtualMachine);
    BOOST_CHECK_NO_THROW((void)interpreter.runFunction(verification.id, {}));
}

BOOST_AUTO_TEST_CASE(entity_storage_runs_source_defaults_and_private_constructor_with_failure_cleanup) {
    const auto sourceRuntimeOwner = Runtime::create();
    auto& sourceRuntime = *sourceRuntimeOwner;
    compileSystemFunctions(sourceRuntime);
    VirtualMachine machine(&sourceRuntime);
    auto game = Game::createForRuntime(&sourceRuntime, options, true);
    game->setVirtualMachine(machine);
    compileGameGeometry(sourceRuntime);
    auto constructions = 0;
    auto failConstruction = false;
    sourceRuntime.registerNativeFunction(
        "recordEntityConstruction",
        [&constructions, &failConstruction, &machine](VirtualMachine* active) {
            ++constructions;
            BOOST_TEST(active == &machine);
            BOOST_TEST(active->getFloatParameter(0) == 0.4f);
            if (failConstruction) {
                throw NomadException("Expected Entity constructor failure");
            }
        },
        {defParameter("opacity", sourceRuntime.getFloatType(), "")},
        sourceRuntime.getVoidType(),
        ""
    );
    auto sources = loadGameEntitySources();
    auto sceneSources = loadGameResourceSources();
    for (const auto* scriptName : {"$game.color", "$game.scene"}) {
        const auto sceneSource = std::ranges::find(sceneSources.sources, scriptName, &ScriptSource::scriptName);
        BOOST_REQUIRE(sceneSource != sceneSources.sources.end());
        sources.sources.push_back(std::move(*sceneSource));
    }

    const auto entitySource = std::ranges::find(sources.sources, "$game.entity", &ScriptSource::scriptName);
    BOOST_REQUIRE(entitySource != sources.sources.end());
    auto& source = entitySource->source.text;
    const auto opacity = source.find("opacity = 1.0");
    BOOST_REQUIRE(opacity != NomadString::npos);
    source.replace(opacity, NomadStringView{"opacity = 1.0"}.size(), "opacity = 0.4");
    const auto paused = source.find("paused = false");
    BOOST_REQUIRE(paused != NomadString::npos);
    source.replace(paused, NomadStringView{"paused = false"}.size(), "paused = true");
    const auto speed = source.find("speed = 0.0");
    BOOST_REQUIRE(speed != NomadString::npos);
    source.replace(speed, NomadStringView{"speed = 0.0"}.size(), "speed = -2.5");
    const auto defaultName = source.find("$\"<entity{id}>\"");
    BOOST_REQUIRE(defaultName != NomadString::npos);
    source.replace(defaultName, NomadStringView{"$\"<entity{id}>\""}.size(), "$\"source-{id}\"");
    const auto constructor = source.find("private init");
    BOOST_REQUIRE(constructor != NomadString::npos);
    const auto headerEnd = source.find('\n', constructor);
    BOOST_REQUIRE(headerEnd != NomadString::npos);
    source.insert(
        headerEnd + 1,
        "        assert this.id == system.INVALID_ID\n"
        "        recordEntityConstruction this.opacity\n"
    );
    const auto fields = source.find("    opacity");
    BOOST_REQUIRE(fields != NomadString::npos);
    source.insert(fields, "    private payload = new EntityPayload\n");
    source.insert(0, "class EntityPayload\nend\n");
    auto compiler = sourceRuntime.createCompiler();
    CompilerContext context(compiler.get());
    compiler->registerSources(&context, sources);
    const auto compiled = compiler->compileFunctions(&context);
    const auto error = context.getFirstError();
    BOOST_REQUIRE_MESSAGE(compiled, (error.has_value() ? error->message : "Entity source did not compile"));
    bindGameEntityMembers(sourceRuntime);
    bindGameSceneMembers(sourceRuntime);
    sourceRuntime.initializeScripts();
    Scene scene(game.get(), 1);
    const auto objectsBefore = Runtime::getObjectCount();
    {
        Entity first(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
        Entity second(scene, game->getEntityVariables(), 2, 0.0f, 0.0f, 0);
        BOOST_TEST(constructions == 2);
        BOOST_TEST(first.getId() == 1);
        BOOST_TEST(second.getId() == 2);
        BOOST_TEST(first.getName() == "source-1");
        BOOST_TEST(second.getName() == "source-2");
        BOOST_TEST(first.getOpacity() == 0.4f);
        BOOST_TEST(second.getOpacity() == 0.4f);
        BOOST_TEST(first.isPaused());
        BOOST_TEST(second.isPaused());
        BOOST_TEST(first.getSpeed() == -2.5f);
        BOOST_TEST(second.getSpeed() == -2.5f);
        first.setOpacity(0.8f);
        first.unpause();
        first.setSpeed(5.5f);
        BOOST_TEST(second.getOpacity() == 0.4f);
        BOOST_TEST(second.isPaused());
        BOOST_TEST(second.getSpeed() == -2.5f);
        BOOST_TEST(constructions == 2);
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    failConstruction = true;
    BOOST_CHECK_EXCEPTION(
        static_cast<void>(Entity(scene, game->getEntityVariables(), 3, 0.0f, 0.0f, 0)),
        NomadException,
        [](const NomadException& exception) {
            return NomadStringView{exception.what()} == "Expected Entity constructor failure";
        }
    );
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(plain_entity_storage_uses_nomad_geometry_without_a_scene_receiver) {
    auto game = createGame();
    const auto arrivalId = compile(
        "plainArrival",
        "fun retainPlainArrival operation:Entity.OnArrival\nreturn operation\nend\n"
        "return retainPlainArrival fun\nmarkEntryExecuted\nend"
    );
    compileObjectScript(
        "Entity",
        "entities.internalConstruction",
        "fun createState\nreturn new Entity 73 7.0 9.0\nend"
    );
    runtime.initializeScripts();
    const auto* type = runtime.getTypeByName("Entity")->asClassType();
    const auto constructor = runtime.resolveMethod(type, "createState", {});
    BOOST_REQUIRE(constructor.isResolved());
    const Interpreter interpreter(*virtualMachine);
    const auto value = interpreter.runFunction(constructor.id, {});
    BOOST_REQUIRE(value.getValue().getObjectValue()->asScriptObject() != nullptr);
    const auto receiver = interpreter.createObjectReceiver(*type, value.getValue().getObjectValue());
    BOOST_TEST(receiver->getMemberValue("id").getValue().getIntegerValue() == 73);
    BOOST_TEST(receiver->getMemberValue("name").getValue().getStringValue() == "<entity73>");
    BOOST_TEST(receiver->getMemberValue("opacity").getValue().getFloatValue() == 1.0f);
    const auto* property = type->getProperty("x");
    BOOST_REQUIRE(property != nullptr);
    BOOST_TEST(interpreter.runObjectMethod(value, property->getGetterCallableId(), {})
        .getValue().getFloatValue() == 7.0f);
    const InterpreterValue replacement(runtime.getFloatType(), RuntimeValue{NomadFloat{2.0f}});
    (void)interpreter.runObjectMethod(value, property->getSetterCallableId(), {&replacement, 1});
    BOOST_TEST(receiver->getMemberValue("rectangle.x").getValue().getFloatValue() == 2.0f);
    BOOST_TEST(receiver->getMemberValue("destination.x").getValue().getFloatValue() == 2.0f);
    BOOST_TEST(receiver->getMemberValue("y").getValue().getFloatValue() == 9.0f);
    BOOST_TEST(receiver->getMemberValue("previousPosition.x").getValue().getFloatValue() == 7.0f);
    generated::game::Entity object(*virtualMachine, value.getValue().getObjectValue());
    object.setAnimationDuration(*virtualMachine, -1);
    object.setAnimationRepeat(*virtualMachine, false);
    object.setAnimationReverse(*virtualMachine, true);
    BOOST_TEST(receiver->getMemberValue("animationDuration").getValue().getIntegerValue() == -1);
    BOOST_TEST(!receiver->getMemberValue("animationRepeat").getValue().getBooleanValue());
    BOOST_TEST(receiver->getMemberValue("animationReverse").getValue().getBooleanValue());
    BOOST_TEST(object.getAnimationName(*virtualMachine).empty());
    BOOST_TEST(object.getAnimationVariant(*virtualMachine) == "idle");
    BOOST_TEST(object.getAnimationDirection(*virtualMachine) == "south");
    BOOST_TEST(!object.getAnimationDirty(*virtualMachine));
    object.setAnimationName(*virtualMachine, "plain");
    object.setAnimationVariant(*virtualMachine, "walk");
    object.setAnimationDirection(*virtualMachine, "north");
    BOOST_TEST(receiver->getMemberValue("animationName").getValue().getStringValue() == "plain");
    BOOST_TEST(receiver->getMemberValue("animationVariant").getValue().getStringValue() == "walk");
    BOOST_TEST(receiver->getMemberValue("animationDirection").getValue().getStringValue() == "north");
    BOOST_TEST(object.getAnimationDirty(*virtualMachine));
    object.setAnimationDirty(*virtualMachine, false);
    object.setAnimationName(*virtualMachine, "plain");
    object.setAnimationVariant(*virtualMachine, "walk");
    object.setAnimationDirection(*virtualMachine, "north");
    BOOST_TEST(!object.getAnimationDirty(*virtualMachine));
    BOOST_TEST(object.getMask(*virtualMachine) == 0);
    BOOST_TEST(object.getCollisionMask(*virtualMachine) == 0);
    BOOST_TEST(object.getSensorMask(*virtualMachine) == 0);
    object.setMask(*virtualMachine, -1);
    object.setCollisionMask(*virtualMachine, 8);
    object.setSensorMask(*virtualMachine, 16);
    BOOST_TEST(receiver->getMemberValue("mask").getValue().getIntegerValue() == -1);
    BOOST_TEST(receiver->getMemberValue("collisionMask").getValue().getIntegerValue() == 8);
    BOOST_TEST(receiver->getMemberValue("sensorMask").getValue().getIntegerValue() == 16);
    object.invokeSetRectangleBody(*virtualMachine, generated::game::body::dynamic, -4.0f, 0.0f);
    BOOST_CHECK(object.getBodyShape(*virtualMachine) == generated::game::BodyShape::Rectangle);
    BOOST_CHECK(object.getBodyType(*virtualMachine) == generated::game::body::dynamic);
    BOOST_TEST(object.getBodyWidth(*virtualMachine) == -4.0f);
    BOOST_TEST(object.getBodyHeight(*virtualMachine) == 0.0f);
    object.invokeSetCircleBody(*virtualMachine, generated::game::body::kinematic, 2.0f);
    BOOST_CHECK(object.getBodyShape(*virtualMachine) == generated::game::BodyShape::Circle);
    BOOST_TEST(object.getBodyRadius(*virtualMachine) == 2.0f);
    BOOST_TEST(object.getBodyWidth(*virtualMachine) == -4.0f);
    object.invokeSetNoBody(*virtualMachine);
    BOOST_CHECK(object.getBodyShape(*virtualMachine) == generated::game::BodyShape::None);
    object.invokePause(*virtualMachine);
    object.setSpeed(*virtualMachine, -3.0f);
    BOOST_TEST(receiver->getMemberValue("paused").getValue().getBooleanValue());
    BOOST_TEST(receiver->getMemberValue("speed").getValue().getFloatValue() == -3.0f);
    object.invokeUnpause(*virtualMachine);
    BOOST_TEST(!receiver->getMemberValue("paused").getValue().getBooleanValue());
    object.invokeSetVelocity(*virtualMachine, 3.0f, -4.0f);
    auto velocity = object.getVelocity(*virtualMachine);
    velocity.setX(5.0f);
    object.invokeSetVelocity(*virtualMachine, velocity);
    BOOST_TEST(object.getVelocity(*virtualMachine).getX() == 5.0f);
    object.setMovingToDestination(*virtualMachine, true);
    object.invokeMove(*virtualMachine, velocity);
    BOOST_TEST(!object.getMovingToDestination(*virtualMachine));
    object.invokeStopMoving(*virtualMachine);
    BOOST_TEST(object.getVelocity(*virtualMachine).getX() == 0.0f);
    BOOST_TEST(object.getVelocity(*virtualMachine).getY() == 0.0f);
    VirtualMachine caller(&runtime);
    object.setPositionInvalidated(caller, false);
    object.setVelocityInvalidated(caller, false);
    const auto callbackValue = interpreter.runFunction(arrivalId, {});
    const ClosureRef callback(callbackValue.getValue().asObject<Closure>());
    const generated::game::Entity_OnArrival arrival(caller, callback);
    object.invokeMoveToThen(caller, 5.0f, 13.0f, 150.0f, arrival);
    BOOST_TEST(object.getVelocityInvalidated(caller));
    BOOST_TEST(!object.getPositionInvalidated(caller));
    const auto completed = object.invokeAdvanceMovement(caller, 30.0f);
    BOOST_TEST(completed.getClosure().get() == callback.get());
    BOOST_TEST(object.getOnArriveAtDestination(caller).getClosure().get() == callback.get());
    BOOST_TEST(!object.getMovingToDestination(caller));
    BOOST_TEST(!entryExecuted);
    BOOST_TEST(object.getX(caller) == 5.0f);
    BOOST_TEST(object.getY(caller) == 13.0f);
    BOOST_TEST(object.getDestination(caller).getX() == 5.0f);
    BOOST_TEST(object.getDestination(caller).getY() == 13.0f);
    BOOST_TEST(!object.getPositionInvalidated(caller));
    const auto inactive = object.invokeAdvanceMovement(caller, 30.0f);
    BOOST_REQUIRE(inactive.getClosure() != nullptr);
    BOOST_TEST(inactive.getClosure()->isEmpty());
    const auto repeatedInactive = object.invokeAdvanceMovement(caller, 30.0f);
    BOOST_TEST(inactive.getClosure().get() == repeatedInactive.getClosure().get());
}

BOOST_AUTO_TEST_CASE(entity_pause_and_speed_share_source_native_and_interpreter_storage) {
    auto game = createGame();
    compile(
        "entityControls",
        "fun pauseTarget entity:Entity\nentity.pause\nentity.speed = -2.5\nend"
    );
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    Entity first(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    Entity second(scene, game->getEntityVariables(), 2, 0.0f, 0.0f, 0);
    BOOST_TEST(!first.isPaused());
    BOOST_TEST(first.getSpeed() == 0.0f);
    game->getCurrentContext()->reset(&scene, &second);
    RuntimeValue receiver;
    receiver.setObjectValue(first.getEntityObject());
    VirtualMachine caller(&runtime);
    caller.executeFunction(runtime.getScriptFunctionId("pauseTarget"), {receiver});
    BOOST_TEST(first.isPaused());
    BOOST_TEST(first.getSpeed() == -2.5f);
    BOOST_TEST(!second.isPaused());
    BOOST_TEST(second.getSpeed() == 0.0f);
    generated::game::Entity alias(caller, first.getEntityObject());
    BOOST_TEST(alias.getPaused(caller));
    BOOST_TEST(alias.getSpeed(caller) == -2.5f);
    first.unpause();
    first.setSpeed(5.5f);
    BOOST_TEST(!alias.getPaused(caller));
    BOOST_TEST(alias.getSpeed(caller) == 5.5f);
    alias.setPaused(caller, true);
    alias.setSpeed(caller, 0.0f);
    BOOST_TEST(first.isPaused());
    BOOST_TEST(first.getSpeed() == 0.0f);
    alias.invokeUnpause(caller);
    BOOST_TEST(!first.isPaused());
    const Interpreter interpreter(caller);
    InterpreterContext context(interpreter);
    RuntimeValue currentEntityValue;
    currentEntityValue.setObjectValue(second.getEntityObject());
    context.setVariable("currentEntity", runtime.getTypeByName("Entity"), currentEntityValue);
    BOOST_REQUIRE(interpreter.execute("currentEntity.paused = true", context));
    BOOST_TEST(second.isPaused());
    BOOST_TEST(!first.isPaused());
    const auto pauseArray = compile(
        "pauseArray",
        "params other:Entity[]\nfor entity in other\nentity.paused = true\nend"
    );
    executeEntityArrayFunction(*virtualMachine, pauseArray, {&first, &second});
    BOOST_TEST(alias.getPaused(caller));
    BOOST_TEST(second.isPaused());
    const auto unpauseArray = compile(
        "unpauseArray",
        "params other:Entity[]\nfor entity in other\nentity.paused = false\nend"
    );
    executeEntityArrayFunction(*virtualMachine, unpauseArray, {&first, &second});
    BOOST_TEST(!first.isPaused());
    BOOST_TEST(!second.isPaused());
    BOOST_TEST(game->getCurrentContext()->getThisEntity() == &second);
}

BOOST_AUTO_TEST_CASE(entity_source_pause_controls_preserve_physics_velocity_invalidation) {
    auto game = createGame();
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    const auto world = PhysicsWorldRef::adopt(new PhysicsWorld(0.0f, 0.0f));
    Entity entity(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    entity.setRectangleBody(BodyType::Dynamic, 2.0f, 2.0f);
    entity.setVelocity(4.0f, -2.0f);
    entity.beforeSimulationUpdate(world);
    const PhysicsBodyRef body(entity.getPhysicsBody());
    VirtualMachine caller(&runtime);
    generated::game::Entity alias(caller, entity.getEntityObject());
    const Interpreter interpreter(caller);
    InterpreterContext context(interpreter);
    RuntimeValue receiver;
    receiver.setObjectValue(entity.getEntityObject());
    context.setVariable("target", runtime.getTypeByName("Entity"), receiver);
    BOOST_REQUIRE(interpreter.execute("target.paused = true", context));
    entity.beforeSimulationUpdate(world);
    world->step(0.5f);
    entity.afterSimulationUpdate();
    BOOST_TEST(entity.getX() == 2.0f, boost::test_tools::tolerance(0.001f));
    BOOST_TEST(entity.getY() == -1.0f, boost::test_tools::tolerance(0.001f));
    alias.invokePause(caller);
    entity.beforeSimulationUpdate(world);
    world->step(0.5f);
    entity.afterSimulationUpdate();
    BOOST_TEST(entity.getX() == 2.0f, boost::test_tools::tolerance(0.001f));
    BOOST_TEST(entity.getY() == -1.0f, boost::test_tools::tolerance(0.001f));
    BOOST_TEST(entity.getVelocity().getX() == 4.0f);
    BOOST_TEST(entity.getVelocity().getY() == -2.0f);
    entity.setPause(false);
    entity.beforeSimulationUpdate(world);
    world->step(0.5f);
    entity.afterSimulationUpdate();
    BOOST_TEST(entity.getX() == 2.0f, boost::test_tools::tolerance(0.001f));
    BOOST_TEST(entity.getY() == -1.0f, boost::test_tools::tolerance(0.001f));
    BOOST_REQUIRE(interpreter.execute("target.unpause", context));
    entity.beforeSimulationUpdate(world);
    world->step(0.5f);
    entity.afterSimulationUpdate();
    BOOST_TEST(entity.getX() == 4.0f, boost::test_tools::tolerance(0.001f));
    BOOST_TEST(entity.getY() == -2.0f, boost::test_tools::tolerance(0.001f));
    entity.pause();
    entity.beforeSimulationUpdate(world);
    world->step(0.5f);
    entity.afterSimulationUpdate();
    BOOST_TEST(entity.getX() == 4.0f, boost::test_tools::tolerance(0.001f));
    BOOST_TEST(entity.getY() == -2.0f, boost::test_tools::tolerance(0.001f));
    entity.unpause();
    entity.beforeSimulationUpdate(world);
    world->step(0.5f);
    entity.afterSimulationUpdate();
    BOOST_TEST(entity.getX() == 6.0f, boost::test_tools::tolerance(0.001f));
    BOOST_TEST(entity.getY() == -3.0f, boost::test_tools::tolerance(0.001f));
    BOOST_TEST(entity.getPhysicsBody() == body.get());
    BOOST_TEST(body->getValid());
}

BOOST_AUTO_TEST_CASE(entity_move_to_consumes_source_speed_changes) {
    auto game = createGame();
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    Entity entity(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    const auto framesPerSecond = static_cast<NomadFloat>(game->getFps());
    entity.moveTo(10.0f, 0.0f, 2.0f * framesPerSecond);
    VirtualMachine caller(&runtime);
    generated::game::Entity alias(caller, entity.getEntityObject());
    BOOST_TEST(alias.getSpeed(caller) == 2.0f * framesPerSecond);
    alias.setSpeed(caller, 4.0f * framesPerSecond);
    entity.update(&scene);
    entity.afterSimulationUpdate();
    BOOST_TEST(entity.getX() == 4.0f);
    const Interpreter interpreter(caller);
    InterpreterContext context(interpreter);
    RuntimeValue receiver;
    receiver.setObjectValue(entity.getEntityObject());
    context.setVariable("target", runtime.getTypeByName("Entity"), receiver);
    BOOST_REQUIRE(interpreter.execute("target.speed = target.speed / 2.0", context));
    entity.update(&scene);
    entity.afterSimulationUpdate();
    BOOST_TEST(entity.getX() == 6.0f);
    entity.setSpeed(framesPerSecond);
    BOOST_TEST(alias.getSpeed(caller) == framesPerSecond);
    entity.update(&scene);
    entity.afterSimulationUpdate();
    BOOST_TEST(entity.getX() == 7.0f);
    BOOST_TEST(entity.getY() == 0.0f);
    BOOST_TEST(entity.getDestination().getX() == 10.0f);
}

BOOST_AUTO_TEST_CASE(entity_public_move_to_overloads_use_typed_and_lexical_receivers) {
    auto game = createGame();
    const auto arrivalId = compile(
        "sourceMoveArrival",
        "fun retainSourceMoveArrival operation:Entity.OnArrival\nreturn operation\nend\n"
        "return retainSourceMoveArrival fun\nmarkEntryExecuted\nend"
    );
    compile("sourceMoveToOverloads", R"nomad(
fun moveCoordinates target:Entity
    target.moveTo 1.0 2.0 60.0
end
fun moveCoordinatesWithArrival target:Entity operation:Entity.OnArrival
    target.moveToThen 3.0 4.0 120.0 operation
end
fun movePoint target:Entity
    destination = new PointF 5.0 6.0
    target.moveTo destination 0.0
    destination.x = 50.0
end
fun movePointWithArrival target:Entity operation:Entity.OnArrival
    destination = new PointF 7.0 8.0
    target.moveToThen destination (-60.0) operation
    destination.y = 80.0
end
)nomad");
    const auto objectMovement = compileObjectScript("Entity", "entities.publicMovement", R"nomad(
this.moveTo 2.0 3.0 60.0
assert this.destination.x == 2.0
assert this.destination.y == 3.0
assert Entity.OnArrival.isEmpty this.onArriveAtDestination
this.moveToThen 4.0 5.0 120.0 fun
    markEntryExecuted
end
assert this.destination.x == 4.0
assert this.destination.y == 5.0
assert !(Entity.OnArrival.isEmpty this.onArriveAtDestination)
destination = new PointF 6.0 7.0
this.moveTo destination 0.0
assert this.destination.x == 6.0
assert this.destination.y == 7.0
assert Entity.OnArrival.isEmpty this.onArriveAtDestination
destination.x = 8.0
destination.y = 9.0
this.moveToThen destination 6000.0 fun
    this.opacity = 0.5
    markEntryExecuted
end
assert this.destination.x == 8.0
assert this.destination.y == 9.0
)nomad");
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    Scene otherScene(game.get(), 2);
    Entity target(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    Entity ambient(otherScene, game->getEntityVariables(), 2, 20.0f, 30.0f, 0);
    game->getCurrentContext()->reset(&otherScene, &ambient);
    VirtualMachine caller(&runtime);
    const Interpreter interpreter(caller);
    const auto callbackResult = interpreter.runFunction(arrivalId, {});
    const ClosureRef callback(callbackResult.getValue().asObject<Closure>());
    generated::game::Entity alias(caller, target.getEntityObject());
    RuntimeValue receiver;
    receiver.setObjectValue(target.getEntityObject());
    RuntimeValue callbackValue;
    callbackValue.setObjectValue(callback.get());
    struct MovementCase {
        const char* function;
        PointF destination;
        NomadFloat speed;
        bool withCallback;
    };
    const MovementCase cases[]{
        {"moveCoordinates", {1.0f, 2.0f}, 60.0f, false},
        {"moveCoordinatesWithArrival", {3.0f, 4.0f}, 120.0f, true},
        {"movePoint", {5.0f, 6.0f}, 0.0f, false},
        {"movePointWithArrival", {7.0f, 8.0f}, -60.0f, true}
    };
    for (const auto& test : cases) {
        BOOST_TEST_CONTEXT(test.function) {
            target.moveTo(-2.0f, -3.0f, 1.0f, callback);
            alias.setPositionInvalidated(caller, false);
            alias.setVelocityInvalidated(caller, false);
            std::vector<RuntimeValue> arguments{receiver};
            if (test.withCallback) {
                arguments.push_back(callbackValue);
            }

            caller.executeFunction(runtime.getScriptFunctionId(test.function), arguments);
            BOOST_TEST(target.getDestination().getX() == test.destination.getX());
            BOOST_TEST(target.getDestination().getY() == test.destination.getY());
            BOOST_TEST(target.getSpeed() == test.speed);
            BOOST_TEST(alias.getMovingToDestination(caller));
            BOOST_TEST(alias.getVelocityInvalidated(caller));
            BOOST_TEST(!alias.getPositionInvalidated(caller));
            const auto stored = alias.getOnArriveAtDestination(caller);
            if (test.withCallback) {
                BOOST_TEST(stored.getClosure().get() == callback.get());
            } else {
                BOOST_REQUIRE(stored.getClosure() != nullptr);
                BOOST_TEST(stored.getClosure()->isEmpty());
            }

            BOOST_TEST(target.getX() == 0.0f);
            BOOST_TEST(target.getY() == 0.0f);
            BOOST_TEST(ambient.getDestination().getX() == 0.0f);
            BOOST_TEST(ambient.getDestination().getY() == 0.0f);
            BOOST_TEST(game->getCurrentContext()->getThisEntity() == &ambient);
            BOOST_TEST(game->getCurrentContext()->getScene() == &otherScene);
            BOOST_TEST(!entryExecuted);
        }
    }

    const InterpreterValue argument(runtime.getTypeByName("Entity"), receiver);
    (void)interpreter.runObjectMethod(argument, objectMovement, {});
    BOOST_TEST(target.getDestination().getX() == 8.0f);
    BOOST_TEST(target.getDestination().getY() == 9.0f);
    BOOST_TEST(!entryExecuted);
    target.update(&scene);
    BOOST_TEST(entryExecuted);
    BOOST_TEST(target.getOpacity() == 0.5f);
    BOOST_TEST(ambient.getOpacity() == 1.0f);
}

BOOST_AUTO_TEST_CASE(entity_array_movement_evaluates_arguments_once_and_shares_arrival_messages) {
    auto game = createGame();
    BOOST_TEST(runtime.getFunctionId("other.moveTo").isInvalid());
    BOOST_TEST(runtime.getFunctionId("other.moveToThen").isInvalid());
    BOOST_TEST(runtime.getFunctionId("this.moveTo").isInvalid());
    BOOST_TEST(runtime.getFunctionId("this.moveToThen").isInvalid());
    game->setFps(1);
    std::vector<NomadInteger> evaluations;
    std::vector<NomadInteger> arrivalSerials;
    std::vector<NomadId> arrivedEntities;
    auto factories = NomadInteger{0};
    runtime.registerNativeFunction(
        "movementArgument",
        [&](const NomadInteger stage) {
            evaluations.push_back(stage);

            return static_cast<NomadFloat>(stage * 10);
        },
        {{"stage", ""}},
        NomadDoc("")
    );
    runtime.registerNativeFunction("nextArrivalSerial", [&] { return ++factories; }, {}, NomadDoc(""));
    runtime.registerNativeFunction(
        "recordBroadcastArrival",
        [&](VirtualMachine* active) {
            arrivalSerials.push_back(active->getIntegerParameter(0));
            const auto* entity = game->getCurrentContext()->getThisEntity();
            BOOST_REQUIRE(entity != nullptr);
            arrivedEntities.push_back(entity->getId());
            BOOST_TEST(active->getIntegerParameter(1) == entity->getId());
        },
        {
            defParameter("serial", runtime.getIntegerType(), ""),
            defParameter("entityId", runtime.getIntegerType(), "")
        },
        runtime.getVoidType(),
        ""
    );
    const auto broadcast = compile("broadcastMovement", R"nomad(
params targets:Entity[]
fun retainArrival operation:Entity.OnArrival
    return operation
end
fun makeBroadcastArrival
    serial = nextArrivalSerial
    return retainArrival fun
        recordBroadcastArrival serial this.id
    end
end
fun moveSelected targets:Entity[] x:float y:float speed:float operation:Entity.OnArrival
    for entity in targets
        entity.moveToThen x y speed operation
    end
end
moveSelected targets (1.0 + (movementArgument 1)) (movementArgument 2) (movementArgument 3) (makeBroadcastArrival)
)nomad");
    const auto noCallback = compile(
        "broadcastWithoutArrival",
        "params targets:Entity[]\n"
        "fun moveSelectedWithoutArrival targets:Entity[] x:float y:float speed:float\n"
        "for entity in targets\nentity.moveTo x y speed\nend\nend\n"
        "moveSelectedWithoutArrival targets (movementArgument 1) (movementArgument 2) (movementArgument 3)"
    );
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    Entity receiver(scene, game->getEntityVariables(), 1, 100.0f, 200.0f, 0);
    Entity first(scene, game->getEntityVariables(), 2, 1.0f, 2.0f, 0);
    Entity second(scene, game->getEntityVariables(), 3, 21.0f, 22.0f, 0);
    const std::vector<Entity*> selected{&first, &second};
    const auto targets = Array1dObjectRef::adopt(new Array1dObject(runtime.getTypeByName("Entity"), 2));
    for (auto index = NomadIndex{0}; index < selected.size(); ++index) {
        RuntimeValue value;
        value.setObjectValue(selected[index]->getEntityObject());
        targets->setValue(static_cast<NomadInteger>(index), value);
    }

    const auto emptyTargets = Array1dObjectRef::adopt(new Array1dObject(runtime.getTypeByName("Entity"), 0));
    RuntimeValue targetValues;
    targetValues.setObjectValue(targets.get());
    RuntimeValue emptyTargetValues;
    emptyTargetValues.setObjectValue(emptyTargets.get());
    game->executeFunction(broadcast, &scene, &receiver, {targetValues});
    BOOST_TEST(evaluations == std::vector<NomadInteger>({3, 2, 1}), boost::test_tools::per_element());
    BOOST_TEST(factories == 1);
    BOOST_TEST(arrivalSerials.empty());
    const generated::game::Entity firstAlias(*virtualMachine, first.getEntityObject());
    const generated::game::Entity secondAlias(*virtualMachine, second.getEntityObject());
    const auto shared = firstAlias.getOnArriveAtDestination(*virtualMachine);
    BOOST_REQUIRE(shared.getClosure() != nullptr);
    BOOST_TEST(shared.getClosure()->getCaptureCount() == 1U);
    BOOST_TEST(secondAlias.getOnArriveAtDestination(*virtualMachine).getClosure().get() == shared.getClosure().get());
    for (const auto* entity : selected) {
        BOOST_TEST(entity->getDestination().getX() == 11.0f);
        BOOST_TEST(entity->getDestination().getY() == 20.0f);
        BOOST_TEST(entity->getSpeed() == 30.0f);
    }

    game->executeFunction(
        broadcast,
        &scene,
        &receiver,
        {emptyTargetValues}
    );
    BOOST_TEST(evaluations == std::vector<NomadInteger>({3, 2, 1, 3, 2, 1}), boost::test_tools::per_element());
    BOOST_TEST(factories == 2);
    BOOST_TEST(firstAlias.getOnArriveAtDestination(*virtualMachine).getClosure().get() == shared.getClosure().get());
    BOOST_TEST(secondAlias.getOnArriveAtDestination(*virtualMachine).getClosure().get() == shared.getClosure().get());
    first.update(&scene);
    second.update(&scene);
    BOOST_TEST(arrivalSerials == std::vector<NomadInteger>({1, 1}), boost::test_tools::per_element());
    BOOST_TEST(arrivedEntities == std::vector<NomadId>({first.getId(), second.getId()}),
        boost::test_tools::per_element());
    evaluations.clear();
    game->executeFunction(noCallback, &scene, &receiver, {targetValues});
    game->executeFunction(
        noCallback,
        &scene,
        &receiver,
        {emptyTargetValues}
    );
    BOOST_TEST(evaluations == std::vector<NomadInteger>({3, 2, 1, 3, 2, 1}), boost::test_tools::per_element());
    BOOST_TEST(factories == 2);
    for (auto* entity : selected) {
        BOOST_TEST(entity->getDestination().getX() == 10.0f);
        BOOST_TEST(entity->getDestination().getY() == 20.0f);
        const generated::game::Entity alias(*virtualMachine, entity->getEntityObject());
        const auto cleared = alias.getOnArriveAtDestination(*virtualMachine);
        BOOST_CHECK(cleared.getClosure() == nullptr || cleared.getClosure()->isEmpty());
    }

    BOOST_TEST(receiver.getDestination().getX() == 0.0f);
    BOOST_TEST(receiver.getDestination().getY() == 0.0f);
}

BOOST_AUTO_TEST_CASE(entity_source_steering_preserves_diagonal_arrival_and_unrestricted_speeds) {
    auto game = createGame();
    game->setFps(60);
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    Entity entity(scene, game->getEntityVariables(), 1, 4.0f, 5.0f, 0);
    generated::game::Entity alias(*virtualMachine, entity.getEntityObject());
    alias.setPositionInvalidated(*virtualMachine, false);
    entity.moveTo(PointF{10.0f, 13.0f}, 300.0f);
    entity.update(&scene);
    BOOST_TEST(entity.getX() == 4.0f);
    BOOST_TEST(entity.getY() == 5.0f);
    BOOST_TEST(entity.getVelocity().getX() == 3.0f, boost::test_tools::tolerance(0.000001f));
    BOOST_TEST(entity.getVelocity().getY() == 4.0f, boost::test_tools::tolerance(0.000001f));
    entity.afterSimulationUpdate();
    BOOST_TEST(entity.getX() == 7.0f, boost::test_tools::tolerance(0.000001f));
    BOOST_TEST(entity.getY() == 9.0f, boost::test_tools::tolerance(0.000001f));
    entity.update(&scene);
    BOOST_TEST(entity.getX() == 10.0f);
    BOOST_TEST(entity.getY() == 13.0f);
    BOOST_TEST(entity.getVelocity().getX() == 0.0f);
    BOOST_TEST(entity.getVelocity().getY() == 0.0f);
    BOOST_TEST(!alias.getMovingToDestination(*virtualMachine));
    BOOST_TEST(!alias.getPositionInvalidated(*virtualMachine));
    BOOST_TEST(entity.getDestination().getX() == 10.0f);
    BOOST_TEST(entity.getDestination().getY() == 13.0f);
    entity.moveTo(20.0f, 13.0f, 0.0f);
    entity.update(&scene);
    entity.afterSimulationUpdate();
    BOOST_TEST(entity.getX() == 10.0f);
    BOOST_TEST(entity.getY() == 13.0f);
    BOOST_TEST(alias.getMovingToDestination(*virtualMachine));
    entity.moveTo(20.0f, 13.0f, -60.0f);
    entity.update(&scene);
    entity.afterSimulationUpdate();
    BOOST_TEST(entity.getX() == 9.0f);
    BOOST_TEST(entity.getY() == 13.0f);
    BOOST_TEST(alias.getMovingToDestination(*virtualMachine));
    entity.moveTo(9.0f, 13.0f, 0.0f);
    entity.update(&scene);
    BOOST_TEST(!alias.getMovingToDestination(*virtualMachine));
    BOOST_TEST(entity.getVelocity().getX() == 0.0f);
    BOOST_TEST(entity.getVelocity().getY() == 0.0f);
}

BOOST_AUTO_TEST_CASE(entity_source_arrival_preserves_physics_position_writeback) {
    auto game = createGame();
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    const auto world = PhysicsWorldRef::adopt(new PhysicsWorld(0.0f, 0.0f));
    Entity entity(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    entity.setRectangleBody(BodyType::Dynamic, 2.0f, 2.0f);
    entity.beforeSimulationUpdate(world);
    const PhysicsBodyRef body(entity.getPhysicsBody());
    entity.moveTo(3.0f, 4.0f, 5.0f * static_cast<NomadFloat>(game->getFps()));
    entity.update(&scene);
    BOOST_TEST(entity.getX() == 3.0f);
    BOOST_TEST(entity.getY() == 4.0f);
    entity.beforeSimulationUpdate(world);
    BOOST_TEST(body->getX() == 0.0f);
    BOOST_TEST(body->getY() == 0.0f);
    entity.afterSimulationUpdate();
    BOOST_TEST(entity.getX() == 0.0f);
    BOOST_TEST(entity.getY() == 0.0f);
    BOOST_TEST(entity.getDestination().getX() == 3.0f);
    BOOST_TEST(entity.getDestination().getY() == 4.0f);
    BOOST_TEST(entity.getPhysicsBody() == body.get());
}

BOOST_AUTO_TEST_CASE(entity_source_arrival_keeps_callback_order_captures_and_ownership) {
    auto game = createGame();
    std::vector<NomadInteger> stages;
    runtime.registerNativeFunction(
        "recordSteeringStage",
        [&stages, &game](VirtualMachine* active) {
            const auto stage = active->getIntegerParameter(0);
            stages.push_back(stage);
            BOOST_TEST(active == &game->getVirtualMachine());
            if (stage >= 17) {
                const auto* entity = game->getCurrentContext()->getThisEntity();
                BOOST_REQUIRE(entity != nullptr);
                BOOST_TEST(entity->getX() == entity->getDestination().getX());
                BOOST_TEST(entity->getY() == entity->getDestination().getY());
                BOOST_TEST(entity->getVelocity().getX() == 0.0f);
                BOOST_TEST(entity->getVelocity().getY() == 0.0f);
                const generated::game::Entity alias(*active, entity->getEntityObject());
                BOOST_TEST(!alias.getMovingToDestination(*active));
            }
        },
        {defParameter("stage", runtime.getIntegerType(), "")},
        runtime.getVoidType(),
        ""
    );
    compile(
        "steeringCallbacks",
        "fun beforeSteering\nrecordSteeringStage 1\nend\n"
        "fun retainSteeringUpdate callback:Entity.OnUpdate\nreturn callback\nend\n"
        "fun makeSteeringUpdate\nreturn retainSteeringUpdate fun\nrecordSteeringStage 2\nend\nend\n"
        "fun afterSteering\nrecordSteeringStage 3\nend\n"
        "fun retainSteeringArrival operation:Entity.OnArrival\nreturn operation\nend\n"
        "fun makeSteeringArrival stage:int\n"
        "return retainSteeringArrival fun\nrecordSteeringStage stage\nend\nend\n"
        "fun callableSteeringArrival\n"
        "return retainSteeringArrival fun\nrecordSteeringStage 18\nend\nend"
    );
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    Entity entity(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    entity.addSystemBeforeUpdate(
        "before",
        virtualMachine->createClosure(&runtime, runtime.getScriptFunctionId("beforeSteering"))
    );
    const Interpreter interpreter(*virtualMachine);
    const auto update = interpreter.runFunction(runtime.getScriptFunctionId("makeSteeringUpdate"), {});
    entity.setOnUpdate(ClosureRef(update.getValue().asObject<Closure>()));
    entity.addSystemAfterUpdate(
        "after",
        virtualMachine->createClosure(&runtime, runtime.getScriptFunctionId("afterSteering"))
    );
    const InterpreterValue stage(runtime.getIntegerType(), RuntimeValue{NomadInteger{17}});
    const auto value = interpreter.runFunction(runtime.getScriptFunctionId("makeSteeringArrival"), {&stage, 1});
    const ClosureRef callback(value.getValue().asObject<Closure>());
    const auto references = callback->getReferenceCount();
    entity.moveTo(PointF{3.0f, 4.0f}, 5.0f * static_cast<NomadFloat>(game->getFps()), callback);
    BOOST_TEST(callback->getReferenceCount() == references + 1);
    BOOST_TEST(stages.empty());
    const generated::game::Entity alias(*virtualMachine, entity.getEntityObject());
    BOOST_TEST(alias.getOnArriveAtDestination(*virtualMachine).getClosure().get() == callback.get());
    entity.update(&scene);
    BOOST_TEST(stages == std::vector<NomadInteger>({1, 2, 3, 17}), boost::test_tools::per_element());
    BOOST_TEST(callback->getReferenceCount() == references + 1);
    stages.clear();
    entity.update(&scene);
    BOOST_TEST(stages == std::vector<NomadInteger>({1, 2, 3}), boost::test_tools::per_element());
    const auto replacement = interpreter.runFunction(runtime.getScriptFunctionId("callableSteeringArrival"), {});
    entity.moveTo(
        6.0f,
        8.0f,
        5.0f * static_cast<NomadFloat>(game->getFps()),
        ClosureRef(replacement.getValue().asObject<Closure>())
    );
    BOOST_TEST(callback->getReferenceCount() == references);
    stages.clear();
    entity.update(&scene);
    BOOST_TEST(stages == std::vector<NomadInteger>({1, 2, 3, 18}), boost::test_tools::per_element());
}

BOOST_AUTO_TEST_CASE(entity_velocity_methods_preserve_tracked_raw_and_axis_physics_effects) {
    auto game = createGame();
    compile(
        "entityVelocity",
        "fun setTrackedVelocity target:Entity\n"
        "target.setVelocity 2.0 3.0\nend"
    );
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    Entity entity(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    Entity other(scene, game->getEntityVariables(), 2, 0.0f, 0.0f, 0);
    game->getCurrentContext()->reset(&scene, &other);
    const auto world = PhysicsWorldRef::adopt(new PhysicsWorld(0.0f, 0.0f));
    entity.setRectangleBody(BodyType::Dynamic, 2.0f, 2.0f);
    entity.beforeSimulationUpdate(world);
    const PhysicsBodyRef body(entity.getPhysicsBody());
    VirtualMachine caller(&runtime);
    generated::game::Entity alias(caller, entity.getEntityObject());
    RuntimeValue receiver;
    receiver.setObjectValue(entity.getEntityObject());
    caller.executeFunction(runtime.getScriptFunctionId("setTrackedVelocity"), {receiver});
    entity.beforeSimulationUpdate(world);
    BOOST_TEST(b2Body_GetLinearVelocity(body->getBodyId()).x == 2.0f);
    BOOST_TEST(b2Body_GetLinearVelocity(body->getBodyId()).y == 3.0f);
    const Interpreter interpreter(caller);
    InterpreterContext context(interpreter);
    context.setVariable("target", runtime.getTypeByName("Entity"), receiver);
    BOOST_REQUIRE(interpreter.execute("target.velocity.x = 5.0", context));
    entity.beforeSimulationUpdate(world);
    BOOST_TEST(b2Body_GetLinearVelocity(body->getBodyId()).x == 2.0f);
    BOOST_REQUIRE(interpreter.execute("target.setVelocity 5.0 3.0", context));
    entity.beforeSimulationUpdate(world);
    BOOST_TEST(b2Body_GetLinearVelocity(body->getBodyId()).x == 2.0f);
    auto rawVelocity = alias.getVelocity(caller);
    rawVelocity.setX(6.0f);
    alias.setVelocity(caller, rawVelocity);
    entity.beforeSimulationUpdate(world);
    BOOST_TEST(b2Body_GetLinearVelocity(body->getBodyId()).x == 2.0f);
    alias.invokeSetVelocity(caller, 4.0f, -6.0f);
    entity.beforeSimulationUpdate(world);
    BOOST_TEST(b2Body_GetLinearVelocity(body->getBodyId()).x == 4.0f);
    BOOST_TEST(b2Body_GetLinearVelocity(body->getBodyId()).y == -6.0f);
    body->setVelocity(0.0f, 0.0f);
    entity.setVelocity(PointF{4.0f, -6.0f});
    entity.beforeSimulationUpdate(world);
    BOOST_TEST(b2Body_GetLinearVelocity(body->getBodyId()).x == 0.0f);
    alias.invokeSetVelocityX(caller, 4.0f);
    entity.beforeSimulationUpdate(world);
    BOOST_TEST(b2Body_GetLinearVelocity(body->getBodyId()).x == 4.0f);
    BOOST_TEST(b2Body_GetLinearVelocity(body->getBodyId()).y == -6.0f);
    body->setVelocity(0.0f, 0.0f);
    alias.invokeSetVelocityY(caller, -6.0f);
    entity.beforeSimulationUpdate(world);
    BOOST_TEST(b2Body_GetLinearVelocity(body->getBodyId()).x == 4.0f);
    BOOST_TEST(b2Body_GetLinearVelocity(body->getBodyId()).y == -6.0f);
    RuntimeValue alternate;
    alternate.setObjectValue(other.getEntityObject());
    context.setVariable("alternate", runtime.getTypeByName("Entity"), alternate);
    BOOST_REQUIRE(interpreter.execute("alternate.setVelocity 9.0 8.0", context));
    BOOST_TEST(other.getVelocity().getX() == 9.0f);
    BOOST_TEST(other.getVelocity().getY() == 8.0f);
    BOOST_TEST(entity.getVelocity().getX() == 4.0f);
    BOOST_TEST(entity.getVelocity().getY() == -6.0f);
    auto trackedVelocity = alias.getVelocity(caller);
    trackedVelocity.setX(3.0f);
    trackedVelocity.setY(4.0f);
    alias.invokeSetVelocity(caller, trackedVelocity);
    entity.beforeSimulationUpdate(world);
    world->step(0.5f);
    entity.afterSimulationUpdate();
    BOOST_TEST(entity.getX() == 1.5f, boost::test_tools::tolerance(0.001f));
    BOOST_TEST(entity.getY() == 2.0f, boost::test_tools::tolerance(0.001f));
    BOOST_TEST(entity.getPhysicsBody() == body.get());
    BOOST_TEST(game->getCurrentContext()->getThisEntity() == &other);
}

BOOST_AUTO_TEST_CASE(entity_move_controls_cancel_destination_motion_and_allow_arrival_rearming) {
    auto game = createGame();
    auto arrivals = 0;
    runtime.registerNativeFunction(
        "recordMovementArrival",
        [&arrivals](VirtualMachine*) {
            ++arrivals;
        },
        {},
        runtime.getVoidType(),
        ""
    );
    const auto arrivalId = compile(
        "movementArrival",
        "fun retainMovementArrival operation:Entity.OnArrival\nreturn operation\nend\n"
        "return retainMovementArrival fun\nrecordMovementArrival\nend"
    );
    runtime.initializeScripts();
    const auto callbackValue = Interpreter(*virtualMachine).runFunction(arrivalId, {});
    const ClosureRef onArrival(callbackValue.getValue().asObject<Closure>());
    const auto references = onArrival->getReferenceCount();
    Scene scene(game.get(), 1);
    Entity entity(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    VirtualMachine caller(&runtime);
    generated::game::Entity alias(caller, entity.getEntityObject());
    const Interpreter interpreter(caller);
    InterpreterContext context(interpreter);
    RuntimeValue receiver;
    receiver.setObjectValue(entity.getEntityObject());
    context.setVariable("target", runtime.getTypeByName("Entity"), receiver);
    const auto framesPerSecond = static_cast<NomadFloat>(game->getFps());
    entity.moveTo(20.0f, 0.0f, 2.0f * framesPerSecond, onArrival);
    BOOST_REQUIRE(interpreter.execute("target.setVelocity 1.0 3.0", context));
    entity.update(&scene);
    entity.afterSimulationUpdate();
    BOOST_TEST(alias.getMovingToDestination(caller));
    BOOST_TEST(entity.getX() == 2.0f);
    BOOST_TEST(entity.getY() == 0.0f);
    const std::vector<std::pair<NomadString, PointF>> controls{
        {"target.move 1.0 (-2.0)", {1.0f, -2.0f}},
        {"target.move (new PointF (-3.0) 4.0)", {-3.0f, 4.0f}},
        {"target.stopMoving", {0.0f, 0.0f}}
    };
    for (const auto& [source, expected] : controls) {
        BOOST_TEST_CONTEXT(source) {
            entity.setLocation(0.0f, 0.0f);
            entity.moveTo(20.0f, 30.0f, 100.0f * framesPerSecond, onArrival);
            BOOST_REQUIRE(interpreter.execute(source, context));
            entity.update(&scene);
            entity.afterSimulationUpdate();
            BOOST_TEST(!alias.getMovingToDestination(caller));
            BOOST_TEST(entity.getX() == expected.getX());
            BOOST_TEST(entity.getY() == expected.getY());
            BOOST_TEST(entity.getDestination().getX() == 20.0f);
            BOOST_TEST(entity.getDestination().getY() == 30.0f);
            BOOST_TEST(entity.getSpeed() == 100.0f * framesPerSecond);
            BOOST_TEST(alias.getOnArriveAtDestination(caller).getClosure().get() == onArrival.get());
            BOOST_TEST(onArrival->getReferenceCount() == references + 1);
            BOOST_TEST(arrivals == 0);
        }
    }

    entity.moveTo(PointF{20.0f, 30.0f}, 100.0f * framesPerSecond, onArrival);
    entity.move(PointF{2.0f, 3.0f});
    entity.update(&scene);
    entity.afterSimulationUpdate();
    BOOST_TEST(entity.getX() == 2.0f);
    BOOST_TEST(entity.getY() == 3.0f);
    BOOST_TEST(arrivals == 0);
    entity.moveTo(20.0f, 30.0f, 100.0f * framesPerSecond, onArrival);
    entity.startMovingInDirection(0.0f, 5.0f);
    entity.update(&scene);
    entity.afterSimulationUpdate();
    BOOST_TEST(entity.getX() == 7.0f);
    BOOST_TEST(entity.getY() == 3.0f);
    BOOST_TEST(arrivals == 0);
    entity.moveTo(
        20.0f,
        30.0f,
        100.0f * framesPerSecond,
        onArrival
    );
    entity.update(&scene);
    entity.afterSimulationUpdate();
    BOOST_TEST(entity.getX() == 20.0f);
    BOOST_TEST(entity.getY() == 30.0f);
    BOOST_TEST(arrivals == 1);
    BOOST_TEST(!alias.getMovingToDestination(caller));
    entity.update(&scene);
    BOOST_TEST(arrivals == 1);
}

BOOST_AUTO_TEST_CASE(entity_arrival_messages_reject_plain_functions_without_replacing_the_request) {
    auto game = createGame();
    compile("arrivalMessageSignatures", R"nomad(
fun retainArrivalMessage operation:Entity.OnArrival
    return operation
end
fun makeArrivalMessage
    return retainArrivalMessage fun
        this.opacity = 0.25
    end
end
fun receiverlessArrival
end
fun explicitArrivalArgument target:Entity
end
)nomad");
    runtime.initializeScripts();
    const Interpreter interpreter(*virtualMachine);
    const auto value = interpreter.runFunction(runtime.getScriptFunctionId("makeArrivalMessage"), {});
    const ClosureRef callback(value.getValue().asObject<Closure>());
    Scene scene(game.get(), 1);
    Entity entity(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    const generated::game::Entity alias(*virtualMachine, entity.getEntityObject());
    const auto speed = 5.0f * static_cast<NomadFloat>(game->getFps());
    entity.moveTo(3.0f, 4.0f, speed, callback);
    for (const auto* name : {"receiverlessArrival", "explicitArrivalArgument"}) {
        const auto incompatible = virtualMachine->createClosure(&runtime, runtime.getScriptFunctionId(name));
        BOOST_CHECK_THROW(entity.moveTo(7.0f, 8.0f, 1.0f, incompatible), NomadException);
        BOOST_CHECK_THROW(entity.moveTo(PointF{7.0f, 8.0f}, 1.0f, incompatible), NomadException);
        BOOST_TEST(entity.getDestination().getX() == 3.0f);
        BOOST_TEST(entity.getDestination().getY() == 4.0f);
        BOOST_TEST(entity.getSpeed() == speed);
        BOOST_TEST(alias.getMovingToDestination(*virtualMachine));
        BOOST_TEST(alias.getOnArriveAtDestination(*virtualMachine).getClosure().get() == callback.get());
    }

    entity.update(&scene);
    BOOST_TEST(entity.getOpacity() == 0.25f);
}

BOOST_AUTO_TEST_CASE(entity_arrival_messages_reject_removed_receivers_before_animation_updates) {
    auto game = createGame();
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "removeArrivingEntity",
        [&](VirtualMachine*) {
            auto* context = game->getCurrentContext();
            context->getScene()->removeEntity(context->getThisEntity());
        },
        {},
        runtime.getVoidType(),
        ""
    ).isValid());
    compile(
        "removedArrivalReceiver",
        "fun moveThenRemove target:Entity\n"
        "target.moveToThen 3.0 4.0 100000.0 fun\nremoveArrivingEntity\nend\nend\n"
    );
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    scene.addEntity(std::make_unique<Entity>(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0));
    const auto reference = generated::game::Entity(
        *virtualMachine,
        scene.getEntityById(1)->getEntityObject()
    ).toValue(*virtualMachine);
    (void)Interpreter(*virtualMachine).runFunction(
        runtime.getScriptFunctionId("moveThenRemove"),
        {&reference, 1}
    );
    const auto frame = scene.getFrameNumber();
    BOOST_CHECK_EXCEPTION(
        scene.update(game.get()),
        NomadException,
        [](const NomadException& error) {
            return NomadStringView(error.what()).find("Entity is no longer available") != NomadStringView::npos;
        }
    );
    BOOST_TEST(scene.getEntityById(1) == nullptr);
    BOOST_TEST(scene.getFrameNumber() == frame);
    game->getCurrentContext()->reset(nullptr, nullptr);
}

BOOST_AUTO_TEST_CASE(entity_arrival_captures_are_released_on_replacement_and_detach) {
    auto game = createGame();
    const auto factoryId = compile(
        "makeRetainedArrival",
        "params target:Entity\n"
        "fun retain operation:Entity.OnArrival\nreturn operation\nend\n"
        "return retain fun\ntarget.opacity = 0.25\nend"
    );
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    const Interpreter interpreter(*virtualMachine);
    const auto objectsBefore = Runtime::getObjectCount();
    ClosureRef callback;
    EntityObjectRef retainedEntity;
    {
        Entity entity(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
        {
            RuntimeValue receiver;
            receiver.setObjectValue(entity.getEntityObject());
            const InterpreterValue argument(runtime.getTypeByName("Entity"), receiver);
            const auto value = interpreter.runFunction(factoryId, {&argument, 1});
            callback = ClosureRef(value.getValue().asObject<Closure>());
        }

        const auto references = callback->getReferenceCount();
        entity.moveTo(10.0f, 20.0f, 1.0f, callback);
        entity.stopMoving();
        BOOST_TEST(callback->getReferenceCount() == references + 1);
        entity.moveTo(30.0f, 40.0f, 1.0f);
        BOOST_TEST(callback->getReferenceCount() == references);
        entity.moveTo(50.0f, 60.0f, 1.0f, callback);
        BOOST_TEST(callback->getReferenceCount() == references + 1);
        retainedEntity = EntityObjectRef(entity.getEntityObject());
    }

    BOOST_TEST(callback->getReferenceCount() == 1U);
    BOOST_TEST(retainedEntity->asScriptObject() == nullptr);
    callback.reset();
    retainedEntity.reset();
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(entity_arrival_rearming_preserves_selected_receiver_captures_and_failure_state) {
    auto game = createGame();
    std::vector<NomadInteger> stages;
    Entity* arrivingEntity = nullptr;
    Scene* arrivingScene = nullptr;
    ClosureRef nextArrival;
    runtime.registerNativeFunction(
        "recordRearmedArrival",
        [&](VirtualMachine* active) {
            const auto stage = active->getIntegerParameter(0);
            stages.push_back(stage);
            BOOST_TEST(active == virtualMachine.get());
            BOOST_TEST(game->getCurrentContext()->getThisEntity() == arrivingEntity);
            BOOST_TEST(game->getCurrentContext()->getScene() == arrivingScene);
            const generated::game::Entity alias(*active, arrivingEntity->getEntityObject());
            BOOST_TEST(!alias.getMovingToDestination(*active));
            if (stage == 1) {
                arrivingEntity->moveTo(
                    6.0f,
                    8.0f,
                    5.0f * static_cast<NomadFloat>(game->getFps()),
                    nextArrival
                );
            } else {
                active->fault("Expected arrival failure");
            }
        },
        {defParameter("stage", runtime.getIntegerType(), "")},
        runtime.getVoidType(),
        ""
    );
    const auto nextArrivalId = compile(
        "rearmedArrival",
        "fun retainArrival operation:Entity.OnArrival\nreturn operation\nend\n"
        "return retainArrival fun\nrecordRearmedArrival 2\nend"
    );
    compileObjectScript(
        "Entity",
        "entities.arrivalOwner",
        "fun createArrival\n"
        "owner = this\n"
        "return retainArrival fun\n"
        "this.opacity = 0.25\nowner.opacity = 0.5\n"
        "recordRearmedArrival 1\nassert this.opacity == 0.25\nassert owner.opacity == 0.5\n"
        "end\nend"
    );
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    Scene otherScene(game.get(), 2);
    Entity owner(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    Entity target(scene, game->getEntityVariables(), 2, 0.0f, 0.0f, 0);
    Entity other(otherScene, game->getEntityVariables(), 3, 0.0f, 0.0f, 0);
    arrivingEntity = &target;
    arrivingScene = &scene;
    const Interpreter interpreter(*virtualMachine);
    const auto nextArrivalValue = interpreter.runFunction(nextArrivalId, {});
    nextArrival = ClosureRef(nextArrivalValue.getValue().asObject<Closure>());
    const auto factory = runtime.resolveMethod(runtime.getTypeByName("Entity"), "createArrival", {});
    BOOST_REQUIRE(factory.isResolved());
    {
        RuntimeValue receiver;
        receiver.setObjectValue(owner.getEntityObject());
        const InterpreterValue argument(runtime.getTypeByName("Entity"), receiver);
        const auto value = interpreter.runObjectMethod(argument, factory.id, {});
        target.moveTo(
            3.0f,
            4.0f,
            5.0f * static_cast<NomadFloat>(game->getFps()),
            ClosureRef(value.getValue().asObject<Closure>())
        );
    }

    game->getCurrentContext()->reset(&otherScene, &other);
    target.update(&scene);
    BOOST_TEST(stages == std::vector<NomadInteger>({1}), boost::test_tools::per_element());
    BOOST_TEST(owner.getOpacity() == 0.5f);
    BOOST_TEST(target.getOpacity() == 0.25f);
    const generated::game::Entity alias(*virtualMachine, target.getEntityObject());
    BOOST_TEST(alias.getMovingToDestination(*virtualMachine));
    BOOST_TEST(alias.getOnArriveAtDestination(*virtualMachine).getClosure().get() == nextArrival.get());
    BOOST_CHECK_EXCEPTION(
        target.update(&scene),
        NomadException,
        [](const auto& error) {
            return NomadStringView(error.what()).find("Expected arrival failure") != NomadStringView::npos;
        }
    );
    BOOST_TEST(!alias.getMovingToDestination(*virtualMachine));
    BOOST_TEST(alias.getOnArriveAtDestination(*virtualMachine).getClosure().get() == nextArrival.get());
    BOOST_TEST(target.getX() == 6.0f);
    BOOST_TEST(target.getY() == 8.0f);
    target.update(&scene);
    BOOST_TEST(stages == std::vector<NomadInteger>({1, 2}), boost::test_tools::per_element());
}

BOOST_AUTO_TEST_CASE(entity_geometry_fields_share_nomad_native_and_generated_storage) {
    auto game = createGame();
    compile(
        "geometryState",
        "fun editGeometry entity:Entity\n"
        "entity.rectangle.x = 20.0\nentity.rectangle.y = 30.0\n"
        "entity.rectangle.width = 4.0\nentity.rectangle.height = -5.0\n"
        "entity.previousPosition.x = 1.0\nentity.previousPosition.y = 2.0\n"
        "entity.velocity.x = 3.0\nentity.velocity.y = -4.0\n"
        "entity.destination.x = 50.0\nentity.destination.y = 60.0\nend"
    );
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    Entity first(scene, game->getEntityVariables(), 1, 7.0f, 9.0f, 0);
    Entity second(scene, game->getEntityVariables(), 2, 11.0f, 13.0f, 0);
    game->getCurrentContext()->reset(&scene, &second);
    RuntimeValue receiver;
    receiver.setObjectValue(first.getEntityObject());
    VirtualMachine caller(&runtime);
    caller.executeFunction(runtime.getScriptFunctionId("editGeometry"), {receiver});
    BOOST_TEST(first.getX() == 20.0f);
    BOOST_TEST(first.getY() == 30.0f);
    BOOST_TEST(first.getWidth() == 4.0f);
    BOOST_TEST(first.getHeight() == -5.0f);
    BOOST_TEST(first.getPreviousPosition().getX() == 1.0f);
    BOOST_TEST(first.getPreviousPosition().getY() == 2.0f);
    BOOST_TEST(first.getVelocity().getX() == 3.0f);
    BOOST_TEST(first.getVelocity().getY() == -4.0f);
    BOOST_TEST(first.getDestination().getX() == 50.0f);
    BOOST_TEST(first.getDestination().getY() == 60.0f);
    generated::game::Entity alias(caller, first.getEntityObject());
    auto velocity = alias.getVelocity(caller);
    velocity.setX(9.0f);
    BOOST_TEST(first.getVelocity().getX() == 3.0f);
    alias.setVelocity(caller, velocity);
    BOOST_TEST(first.getVelocity().getX() == 9.0f);
    first.afterSimulationUpdate();
    BOOST_TEST(first.getX() == 29.0f);
    BOOST_TEST(first.getY() == 26.0f);
    BOOST_TEST(first.getDeltaX() == 28.0f);
    BOOST_TEST(first.getDeltaY() == 24.0f);
    BOOST_TEST(first.getDestination().getX() == 50.0f);
    BOOST_TEST(first.getDestination().getY() == 60.0f);
    first.setPreviousX(8.0f);
    first.setDestination(70.0f, 80.0f);
    BOOST_TEST(alias.getPreviousPosition(caller).getX() == 8.0f);
    BOOST_TEST(alias.getPreviousPosition(caller).getY() == 2.0f);
    BOOST_TEST(alias.getDestination(caller).getX() == 70.0f);
    BOOST_TEST(alias.getDestination(caller).getY() == 80.0f);
    BOOST_TEST(second.getX() == 11.0f);
    BOOST_TEST(second.getY() == 13.0f);
    BOOST_TEST(second.getVelocity().getX() == 0.0f);
    BOOST_TEST(second.getDestination().getX() == 0.0f);
    BOOST_TEST(game->getCurrentContext()->getThisEntity() == &second);
}

BOOST_DATA_TEST_CASE_F(
    ModuleGameFixture,
    native_entity_geometry_storage_honors_nomad_construction_and_fatal_errors,
    boost::unit_test::data::make({0, 1, 2, 3, 4}),
    failedConstruction
) {
    SystemLanguageTestFixture geometry;
    auto& geometryRuntime = geometry.getRuntime();
    auto constructions = 0;
    auto failRectangleConstruction = false;
    auto pointConstructions = 0;
    auto failingPointConstruction = 0;
    VirtualMachine* constructionMachine = nullptr;
    geometryRuntime.registerNativeFunction(
        "recordRectangleConstruction",
        [&constructions, &constructionMachine, &failRectangleConstruction](VirtualMachine* machine) {
            ++constructions;
            constructionMachine = machine;
            if (failRectangleConstruction) {
                throw NomadException("Expected RectangleF construction failure");
            }
        },
        {},
        geometryRuntime.getVoidType(),
        ""
    );
    geometryRuntime.registerNativeFunction(
        "recordPointConstruction",
        [&pointConstructions, &constructionMachine, &failingPointConstruction](VirtualMachine* machine) {
            ++pointConstructions;
            constructionMachine = machine;
            if (pointConstructions == failingPointConstruction) {
                throw NomadException("Expected PointF construction failure");
            }
        },
        {},
        geometryRuntime.getVoidType(),
        ""
    );
    geometry.addFunction(
        "geometry",
        "struct PointF\nx = 0.0\ny = 0.0\n"
        "init\nrecordPointConstruction\nthis.x = 7.0\nthis.y = -8.0\nend\n"
        "init x:float y:float\nrecordPointConstruction\nthis.x = x\nthis.y = y\nend\n"
        "fun move deltaX:float deltaY:float\n"
        "this.x = this.x + deltaX\nthis.y = this.y + deltaY\nend\nend\n"
        "struct RectangleF\n"
        "x = 0.0\ny = 0.0\nwidth = 0.0\nheight = 0.0\n"
        "init\nend\n"
        "init x:float y:float width:float height:float\n"
        "recordRectangleConstruction\nthis.x = x + 100.0\nthis.y = y - 100.0\n"
        "this.width = width\nthis.height = height\nend\n"
        "prop left this.x\nprop top this.y\nprop right this.x + this.width\n"
        "prop bottom this.y + this.height\nprop topLeft new PointF this.x this.y\n"
        "prop size new PointF this.width this.height\n"
        "fun move deltaX:float deltaY:float\n"
        "this.x = this.x + deltaX\nthis.y = this.y + deltaY\nend\nend"
    );
    BOOST_REQUIRE_MESSAGE(geometry.compile(), geometry.getDiagnostics());
    auto game = Game::createForRuntime(&geometryRuntime, options, true);
    game->setVirtualMachine(geometry.getVirtualMachine());
    compileGameEntity(geometryRuntime);
    geometryRuntime.initializeScripts();
    Scene scene(game.get(), 1);
    if (failedConstruction != 0) {
        failRectangleConstruction = failedConstruction == 4;
        failingPointConstruction = failRectangleConstruction ? 0 : failedConstruction;
        const auto* expectedFailure = failRectangleConstruction ?
            "Expected RectangleF construction failure" : "Expected PointF construction failure";
        BOOST_CHECK_EXCEPTION(
            static_cast<void>(Entity(scene, game->getEntityVariables(), 3, 0.0f, 0.0f, 0)),
            NomadException,
            [expectedFailure](const NomadException& error) {
                return NomadString{error.what()} == expectedFailure;
            }
        );
        BOOST_TEST(constructions == 1);
        BOOST_TEST(pointConstructions == failingPointConstruction);

        // Fatal errors leave bytecode temporaries behind; this scenario must not reuse its VM.
        return;
    }

    const auto objectsBefore = Runtime::getObjectCount();
    {
        Entity first(scene, game->getEntityVariables(), 1, 2.0f, 3.0f, 0);
        BOOST_TEST(constructionMachine == &game->getInterpreter().getVirtualMachine());
        Entity second(scene, game->getEntityVariables(), 2, 4.0f, 5.0f, 0);
        BOOST_TEST(constructionMachine == &game->getInterpreter().getVirtualMachine());
        BOOST_TEST(constructions == 2);
        BOOST_TEST(pointConstructions == 6);
        BOOST_TEST(first.getX() == 102.0f);
        BOOST_TEST(first.getY() == -97.0f);
        BOOST_TEST(!first.hasMoved());
        BOOST_TEST(first.getPreviousPosition().getX() == 102.0f);
        BOOST_TEST(first.getPreviousPosition().getY() == -97.0f);
        BOOST_TEST(first.getVelocity().getX() == 7.0f);
        BOOST_TEST(first.getVelocity().getY() == -8.0f);
        BOOST_TEST(first.getDestination().getX() == 7.0f);
        BOOST_TEST(first.getDestination().getY() == -8.0f);
        first.setLocation(-4.0f, 6.0f);
        first.setSize(-8.0f, 0.0f);
        first.setPreviousPosition({1.0f, 2.0f});
        first.setPreviousX(3.0f);
        first.setPreviousY(4.0f);
        first.setVelocity(Cardinal::North, 5.0f);
        first.setVelocityX(6.0f);
        first.setVelocityY(-9.0f);
        first.setDestination(PointF{10.0f, 11.0f});
        first.setDestinationX(12.0f);
        first.set_destination_y(13.0f);
        BOOST_TEST(first.getPreviousPosition().getX() == 3.0f);
        BOOST_TEST(first.getPreviousPosition().getY() == 4.0f);
        BOOST_TEST(first.getVelocity().getX() == 6.0f);
        BOOST_TEST(first.getVelocity().getY() == -9.0f);
        BOOST_TEST(first.getDestination().getX() == 12.0f);
        BOOST_TEST(first.getDestination().getY() == 13.0f);
        BOOST_TEST(first.getPosition().getX() == -4.0f);
        BOOST_TEST(first.getPosition().getY() == 6.0f);
        BOOST_TEST(first.getSize().getX() == -8.0f);
        BOOST_TEST(first.getSize().getY() == 0.0f);
        BOOST_TEST(second.getX() == 104.0f);
        BOOST_TEST(second.getY() == -95.0f);
        BOOST_TEST(second.getWidth() == 0.0f);
        BOOST_TEST(second.getHeight() == 0.0f);
        BOOST_TEST(second.getPreviousPosition().getX() == 104.0f);
        BOOST_TEST(second.getPreviousPosition().getY() == -95.0f);
        BOOST_TEST(second.getVelocity().getX() == 7.0f);
        BOOST_TEST(second.getVelocity().getY() == -8.0f);
        BOOST_TEST(second.getDestination().getX() == 7.0f);
        BOOST_TEST(second.getDestination().getY() == -8.0f);
        first.move(PointF{1.0f, 2.0f});
        first.move(3.0f, 4.0f);
        first.stopMoving();
        first.moveTo(1000.0f, 1000.0f, 1.0f);
        first.update(&scene);
        first.moveTo(first.getPosition(), 0.0f);
        first.update(&scene);
        auto& machine = geometry.getVirtualMachine();
        generated::game::Entity entityState(machine, first.getEntityObject());
        const auto destinationValue = entityState.getDestination(machine);
        const generated::game::Entity_OnArrival emptyArrival(machine);
        entityState.invokeMoveTo(machine, 1.0f, 2.0f, 3.0f);
        entityState.invokeMoveTo(machine, destinationValue, 4.0f);
        entityState.invokeMoveToThen(machine, destinationValue, 5.0f, emptyArrival);
        BOOST_TEST(constructions == 2);
        BOOST_TEST(pointConstructions == 6);
    }

    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
}

BOOST_AUTO_TEST_CASE(entity_source_rejects_missing_or_incompatible_geometry_declarations) {
    const std::vector<std::pair<NomadString, NomadString>> definitions{
        {"", "RectangleF"},
        {"struct RectangleF\nx = 0\ny = 0.0\nwidth = 0.0\nheight = 0.0\n"
            "init x:float y:float width:float height:float\nend\nend", "float"},
        {"struct RectangleF\nx = 0.0\ny = 0.0\nwidth = 0.0\nheight = 0.0\nend",
            "No overload of 'RectangleF' accepts 4 argument(s)"}
    };
    for (const auto& [source, expected] : definitions) {
        BOOST_TEST_CONTEXT(expected) {
            const auto declarationRuntimeOwner = Runtime::create();
            auto& declarationRuntime = *declarationRuntimeOwner;
            generated::game::registerFontType<FontObject>(declarationRuntime);
            auto compiler = declarationRuntime.createCompiler();
            configureSystemCompiler(*compiler);
            CompilerContext context(compiler.get());
            auto pointSources = loadGameGeometrySources();
            std::erase_if(pointSources.sources, [](const ScriptSource& declaration) {
                return declaration.scriptName != "$game.pointF";
            });
            compiler->registerSources(&context, pointSources);
            if (!source.empty()) {
                compiler->registerSources(&context, {{{"geometry", {"geometry.nomad", source}}}, {}});
            }

            compiler->registerSources(&context, loadGameEntitySources());
            BOOST_TEST(!compiler->compileFunctions(&context));
            const auto error = context.getFirstError();
            BOOST_REQUIRE(error.has_value());
            NomadString diagnosticMessages;
            for (const auto& diagnostic : context.getDiagnostics()) {
                diagnosticMessages += diagnostic.message + "\n";
            }

            BOOST_CHECK_MESSAGE(
                diagnosticMessages.find(expected) != NomadString::npos,
                diagnosticMessages
            );
        }
    }
}

BOOST_AUTO_TEST_CASE(native_entity_rectangle_storage_tracks_physics_without_resetting_destinations) {
    auto game = createGame();
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    const auto world = PhysicsWorldRef::adopt(new PhysicsWorld(0.0f, 0.0f));
    Entity entity(scene, game->getEntityVariables(), 1, 3.0f, 4.0f, 0);
    entity.setRectangleBody(BodyType::Dynamic, 2.0f, 2.0f);
    entity.setDestination(20.0f, 30.0f);
    entity.beforeSimulationUpdate(world);
    const PhysicsBodyRef originalBody(entity.getPhysicsBody());
    entity.setLocation(PointF{100.0f, 200.0f});
    entity.afterSimulationUpdate();
    BOOST_TEST(entity.getX() == 3.0f);
    BOOST_TEST(entity.getY() == 4.0f);
    BOOST_TEST(entity.getDestination().getX() == 20.0f);
    BOOST_TEST(entity.getDestination().getY() == 30.0f);
    VirtualMachine caller(&runtime);
    const Interpreter interpreter(caller);
    InterpreterContext context(interpreter);
    RuntimeValue receiver;
    receiver.setObjectValue(entity.getEntityObject());
    context.setVariable("target", runtime.getTypeByName("Entity"), receiver);
    BOOST_REQUIRE(interpreter.execute(
        "target.x = 10.0\ntarget.y = -2.0\ntarget.width = -7.0\ntarget.height = 0.0",
        context
    ));
    entity.setPreviousPosition(entity.getPosition());
    entity.setVelocity(3.0f, 4.0f);
    entity.beforeSimulationUpdate(world);
    BOOST_TEST(entity.getPhysicsBody() == originalBody.get());
    BOOST_TEST(originalBody->getValid());
    world->step(1.0f);
    entity.afterSimulationUpdate();
    BOOST_TEST(entity.getX() == 13.0f, boost::test_tools::tolerance(0.001f));
    BOOST_TEST(entity.getY() == 2.0f, boost::test_tools::tolerance(0.001f));
    BOOST_TEST(entity.getWidth() == -7.0f);
    BOOST_TEST(entity.getHeight() == 0.0f);
    BOOST_TEST(entity.getDistanceMoved() == 5.0f, boost::test_tools::tolerance(0.001f));
    BOOST_TEST(entity.getDestination().getX() == 10.0f);
    BOOST_TEST(entity.getDestination().getY() == -2.0f);
    BOOST_REQUIRE(interpreter.execute("target.rectangle.x = 200.0", context));
    BOOST_TEST(entity.getX() == 200.0f);
    entity.beforeSimulationUpdate(world);
    entity.afterSimulationUpdate();
    BOOST_TEST(entity.getX() == 13.0f, boost::test_tools::tolerance(0.001f));
    BOOST_TEST(entity.getDestination().getX() == 10.0f);

    Entity unbodied(scene, game->getEntityVariables(), 2, 1.0f, 2.0f, 0);
    unbodied.setDestination(50.0f, 60.0f);
    unbodied.setVelocity(-3.0f, 4.0f);
    unbodied.afterSimulationUpdate();
    BOOST_TEST(unbodied.getX() == -2.0f);
    BOOST_TEST(unbodied.getY() == 6.0f);
    BOOST_TEST(unbodied.getDestination().getX() == 50.0f);
    BOOST_TEST(unbodied.getDestination().getY() == 60.0f);
}

BOOST_AUTO_TEST_CASE(native_entity_point_state_preserves_move_to_and_arrival_callbacks) {
    auto game = createGame();
    auto arrivals = 0;
    Entity* arrivingEntity = nullptr;
    runtime.registerNativeFunction(
        "recordArrival",
        [&arrivals, &arrivingEntity, &game](VirtualMachine*) {
            ++arrivals;
            arrivingEntity = game->getCurrentContext()->getThisEntity();
        },
        {},
        runtime.getVoidType(),
        ""
    );
    const auto onArrival = compile(
        "onArrival",
        "fun retainPointArrival operation:Entity.OnArrival\nreturn operation\nend\n"
        "return retainPointArrival fun\nassert this.x == 10.0\nrecordArrival\nend"
    );
    runtime.initializeScripts();
    const auto callback = Interpreter(*virtualMachine).runFunction(onArrival, {});
    Scene scene(game.get(), 1);
    Entity entity(scene, game->getEntityVariables(), 1, 0.0f, 0.0f, 0);
    entity.moveTo(
        10.0f,
        0.0f,
        2.0f * static_cast<NomadFloat>(game->getFps()),
        ClosureRef(callback.getValue().asObject<Closure>())
    );
    for (auto frame = 0; frame < 5; ++frame) {
        entity.setPreviousPosition(entity.getPosition());
        entity.update(&scene);
        entity.afterSimulationUpdate();
        BOOST_TEST(entity.getX() == 2.0f * static_cast<NomadFloat>(frame + 1));
        BOOST_TEST(entity.getY() == 0.0f);
        BOOST_TEST(entity.getDeltaX() == 2.0f);
        BOOST_TEST(entity.getDeltaY() == 0.0f);
        BOOST_TEST(entity.getDistanceMoved() == 2.0f);
        BOOST_TEST(entity.getDestination().getX() == 10.0f);
        BOOST_TEST(entity.getDestination().getY() == 0.0f);
        BOOST_TEST(arrivals == (frame == 4 ? 1 : 0));
    }

    BOOST_TEST(arrivingEntity == &entity);
    BOOST_TEST(entity.getVelocity().getX() == 0.0f);
    BOOST_TEST(entity.getVelocity().getY() == 0.0f);
    entity.update(&scene);
    entity.afterSimulationUpdate();
    BOOST_TEST(arrivals == 1);
    BOOST_TEST(entity.getX() == 10.0f);
}

BOOST_AUTO_TEST_CASE(native_entity_geometry_properties_use_their_receiver_and_preserve_setter_behavior) {
    auto game = createGame();
    const auto initializer = compileObjectScript(
        "Entity",
        "entities.geometry",
        "assert this.x == 7.0\nassert this.y == 9.0\n"
        "assert this.width == 12.0\nassert this.height == 14.0\n"
        "this.x = 21.5\nthis.y = -2.5\nthis.width = -8.0\nthis.height = 0.0\n"
        "return this.x + this.y + this.width + this.height"
    );
    runtime.initializeScripts();
    const auto* type = runtime.getTypeByName("Entity")->asClassType();
    BOOST_TEST(type->getVariable("x") == nullptr);
    BOOST_TEST(type->getProperty("x") != nullptr);
    Scene scene(game.get(), 1);
    scene.addEntity(std::make_unique<Entity>(
        scene,
        game->getEntityVariables(),
        1,
        7.0f,
        9.0f,
        0
    ));
    scene.addEntity(std::make_unique<Entity>(
        scene,
        game->getEntityVariables(),
        2,
        11.0f,
        13.0f,
        0
    ));
    auto* first = scene.getEntityById(1);
    auto* second = scene.getEntityById(2);
    BOOST_REQUIRE(first != nullptr && second != nullptr);
    first->setSize(12.0f, 14.0f);
    first->setDestination(70.0f, 90.0f);
    second->setSize(17.0f, 19.0f);
    second->setDestination(110.0f, 130.0f);
    game->getCurrentContext()->reset(&scene, second);

    RuntimeValue firstValue;
    firstValue.setObjectValue(first->getEntityObject());
    const InterpreterValue firstReference(type, firstValue);
    const Interpreter interpreter(*virtualMachine);
    BOOST_TEST(interpreter.runObjectMethod(firstReference, initializer, {}).getValue().getFloatValue() == 11.0f);
    BOOST_TEST(first->getX() == 21.5f);
    BOOST_TEST(first->getY() == -2.5f);
    BOOST_TEST(first->getWidth() == -8.0f);
    BOOST_TEST(first->getHeight() == 0.0f);
    BOOST_TEST(first->getDestination().getX() == 21.5f);
    BOOST_TEST(first->getDestination().getY() == -2.5f);
    BOOST_TEST(second->getX() == 11.0f);
    BOOST_TEST(second->getY() == 13.0f);
    BOOST_TEST(second->getWidth() == 17.0f);
    BOOST_TEST(second->getHeight() == 19.0f);
    BOOST_TEST(second->getDestination().getX() == 110.0f);
    BOOST_TEST(second->getDestination().getY() == 130.0f);

    InterpreterContext context(interpreter);
    context.setVariable("target", type, firstValue);
    context.setVariable("alias", type, firstValue);
    BOOST_REQUIRE(interpreter.execute("target.x = -4.25", context));
    BOOST_TEST(first->getDestination().getX() == -4.25f);
    BOOST_TEST(first->getDestination().getY() == -2.5f);
    BOOST_REQUIRE(interpreter.execute("alias.y = 6.5", context));
    BOOST_REQUIRE(interpreter.execute("target.width = 0.0", context));
    BOOST_REQUIRE(interpreter.execute("alias.height = -3.75", context));
    BOOST_REQUIRE(interpreter.execute("alias.x + target.y + alias.width + target.height", context));
    BOOST_TEST(context.getResult()->getValue().getFloatValue() == -1.5f);
    BOOST_TEST(first->getX() == -4.25f);
    BOOST_TEST(first->getY() == 6.5f);
    BOOST_TEST(first->getWidth() == 0.0f);
    BOOST_TEST(first->getHeight() == -3.75f);
    BOOST_TEST(first->getDestination().getX() == -4.25f);
    BOOST_TEST(first->getDestination().getY() == 6.5f);
    BOOST_TEST(second->getX() == 11.0f);
    BOOST_TEST(second->getY() == 13.0f);

    RuntimeValue currentEntityValue;
    currentEntityValue.setObjectValue(second->getEntityObject());
    context.setVariable("currentEntity", type, currentEntityValue);
    BOOST_REQUIRE(interpreter.execute("currentEntity.x = 77.0", context));
    BOOST_TEST(second->getX() == 77.0f);
    BOOST_TEST(second->getDestination().getX() == 77.0f);
    BOOST_TEST(first->getX() == -4.25f);
    BOOST_TEST(game->getCurrentContext()->getThisEntity() == second);
}

BOOST_AUTO_TEST_CASE(native_entity_object_fields_share_storage_and_keep_instances_independent) {
    auto game = createGame();
    const auto initializer = compileObjectScript(
        "Entity",
        "entities.storedFields",
        "struct EntityState\nnumber = 0\ntext = \"\"\n"
        "fun add amount:int\nthis.number = this.number + amount\nreturn this.number\nend\nend\n"
        "this.counter = 10\nthis.label = \"initialized\"\nthis.state = new EntityState\n"
        "this.state.number = 3\nthis.state.text = \"initial state\"\n"
        "fun advance\nthis.counter = this.counter + 1\nthis.state.add 2\nreturn this.counter\nend\n"
        "return this.counter"
    );
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    scene.addEntity(std::make_unique<Entity>(
        scene,
        game->getEntityVariables(),
        1,
        7.0f,
        9.0f,
        0
    ));
    scene.addEntity(std::make_unique<Entity>(
        scene,
        game->getEntityVariables(),
        2,
        11.0f,
        13.0f,
        0
    ));
    auto* first = scene.getEntityById(1);
    auto* second = scene.getEntityById(2);
    BOOST_REQUIRE(first != nullptr && second != nullptr);
    const auto* type = runtime.getTypeByName("Entity")->asClassType();
    RuntimeValue firstValue;
    firstValue.setObjectValue(first->getEntityObject());
    const InterpreterValue firstReference(type, firstValue);
    const InterpreterValue alias(type, firstValue);
    const Interpreter interpreter(*virtualMachine);
    auto firstReceiver = interpreter.createObjectReceiver(*type, first->getEntityObject());
    auto aliasReceiver = interpreter.createObjectReceiver(*type, alias.getValue().getObjectValue());
    auto secondReceiver = interpreter.createObjectReceiver(*type, second->getEntityObject());
    BOOST_TEST(firstReceiver->getMemberValue("counter").getValue().getIntegerValue() == 0);
    BOOST_TEST(firstReceiver->getMemberValue("label").getValue().getStringValue() == "");
    BOOST_TEST(firstReceiver->getMemberValue("state.number").getValue().getIntegerValue() == 0);
    BOOST_TEST(interpreter.runObjectMethod(firstReference, initializer, {}).getValue().getIntegerValue() == 10);
    const auto advance = runtime.resolveMethod(type, "advance", {});
    BOOST_REQUIRE(advance.isResolved());
    BOOST_TEST(interpreter.runObjectMethod(alias, advance.id, {}).getValue().getIntegerValue() == 11);
    BOOST_TEST(firstReceiver->getMemberValue("counter").getValue().getIntegerValue() == 11);
    BOOST_TEST(aliasReceiver->getMemberValue("state.number").getValue().getIntegerValue() == 5);
    BOOST_TEST(secondReceiver->getMemberValue("counter").getValue().getIntegerValue() == 0);
    const auto state = firstReceiver->getMemberValue("state");
    secondReceiver->setMemberValue("state", state);
    const InterpreterValue number(runtime.getIntegerType(), RuntimeValue{NomadInteger{99}});
    secondReceiver->setMemberValue("state.number", number);
    BOOST_TEST(firstReceiver->getMemberValue("state.number").getValue().getIntegerValue() == 5);
    BOOST_TEST(secondReceiver->getMemberValue("state.number").getValue().getIntegerValue() == 99);

    InterpreterContext context(interpreter);
    context.setVariable("current", type, firstValue);
    BOOST_REQUIRE(interpreter.execute("current.counter = 25", context));
    BOOST_REQUIRE(interpreter.execute("current.state.add 4", context));
    BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 9);
    BOOST_TEST(aliasReceiver->getMemberValue("counter").getValue().getIntegerValue() == 25);
    BOOST_TEST(aliasReceiver->getMemberValue("state.number").getValue().getIntegerValue() == 9);
    BOOST_TEST(secondReceiver->getMemberValue("state.number").getValue().getIntegerValue() == 99);
    BOOST_TEST(first->getX() == 7.0f);
    BOOST_TEST(second->getX() == 11.0f);
    BOOST_TEST(runtime.getDynamicVariableId("this.x").isInvalid());
    BOOST_TEST(runtime.getDynamicVariableId("other.x").isInvalid());
    BOOST_TEST(!interpreter.execute("new Entity 1 0.0 0.0", context));
    BOOST_TEST(context.hasError());
}

BOOST_AUTO_TEST_CASE(entity_dynamic_facades_are_retired_except_for_text_alignment) {
    auto game = createGame();
    auto thisDynamicCount = NomadIndex{0};
    for (auto id = runtime.getFirstDynamicVariableId(); id.isValid(); id = runtime.getNextDynamicVariableId(id)) {
        const auto& name = runtime.getDynamicVariableName(id);
        if (name == "this" || name.starts_with("this.")) {
            BOOST_TEST((name == "this" || name == "this.text.alignment"));
            ++thisDynamicCount;
        }
    }

    BOOST_TEST(thisDynamicCount == 2U);
    BOOST_TEST(runtime.getDynamicVariableId("this.text.alignment").isValid());
    BOOST_TEST(runtime.getNativeFunction("this.setSprite") == nullptr);
    BOOST_TEST(runtime.getNativeFunction("this.setText") == nullptr);
    BOOST_TEST(runtime.getContextId("this").isValid());
}

BOOST_AUTO_TEST_CASE(native_entity_removal_releases_fields_and_parent_removal_invalidates_references) {
    NomadStringObject::createEmpty()->releaseRef();

    auto game = createGame();
    const auto initializer = compileObjectScript(
        "Entity",
        "entities.ownedFields",
        "class EntityPayload\nend\n"
        "this.payload = new EntityPayload\nthis.self = this\n"
        "this.counter = 42\nthis.label = $\"entity-{this.counter}\""
    );
    runtime.initializeScripts();
    const auto objectsBefore = Runtime::getObjectCount();
    auto scene = std::make_unique<Scene>(game.get(), 1);
    scene->addEntity(std::make_unique<Entity>(
        *scene,
        game->getEntityVariables(),
        2,
        0.0f,
        0.0f,
        0
    ));
    const auto objectsWithSecond = Runtime::getObjectCount();
    scene->addEntity(std::make_unique<Entity>(
        *scene,
        game->getEntityVariables(),
        1,
        0.0f,
        0.0f,
        0
    ));
    auto* first = scene->getEntityById(1);
    auto* second = scene->getEntityById(2);
    BOOST_REQUIRE(first != nullptr && second != nullptr);
    const auto* type = runtime.getTypeByName("Entity")->asClassType();
    RuntimeValue firstValue;
    firstValue.setObjectValue(first->getEntityObject());
    RuntimeValue secondValue;
    secondValue.setObjectValue(second->getEntityObject());
    const InterpreterValue firstReference(type, firstValue);
    const InterpreterValue secondReference(type, secondValue);
    const Interpreter interpreter(*virtualMachine);
    auto firstReceiver = interpreter.createObjectReceiver(*type, first->getEntityObject());
    auto secondReceiver = interpreter.createObjectReceiver(*type, second->getEntityObject());
    (void)interpreter.runObjectMethod(firstReference, initializer, {});
    BOOST_TEST(firstReceiver->getMemberValue("label").getValue().getStringValue() == "entity-42");
    const auto nameSnapshot = first->getName();
    scene->removeEntity(first);
    BOOST_TEST(scene->getEntityById(1) == nullptr);
    BOOST_TEST(Runtime::getObjectCount() == objectsWithSecond + 1);
    BOOST_TEST(nameSnapshot == "<entity1>");
    const auto reportsRemovedEntity = [](const NomadException& error) {

        return NomadString(error.what()).find("Entity is no longer available") != NomadString::npos;
    };
    BOOST_CHECK_EXCEPTION(
        (void)firstReference.getValue().asObject<EntityObject>()->getEntity(),
        NomadException,
        reportsRemovedEntity
    );
    const auto reportsMissingStorage = [](const NomadException& error) {

        return NomadString(error.what()).find("Stored property receiver has no matching field storage") !=
            NomadString::npos;
    };
    BOOST_CHECK_EXCEPTION(
        (void)firstReceiver->getMemberValue("counter"), NomadException, reportsMissingStorage
    );
    BOOST_CHECK_EXCEPTION(
        (void)firstReceiver->getMemberValue("name"), NomadException, reportsMissingStorage
    );
    const InterpreterValue replacement(runtime.getIntegerType(), RuntimeValue{NomadInteger{1}});
    BOOST_CHECK_EXCEPTION(
        firstReceiver->setMemberValue("counter", replacement), NomadException, reportsMissingStorage
    );
    (void)interpreter.runObjectMethod(secondReference, initializer, {});
    BOOST_TEST(secondReceiver->getMemberValue("counter").getValue().getIntegerValue() == 42);
    scene.reset();
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore + 2);
    BOOST_CHECK_EXCEPTION(
        (void)secondReference.getValue().asObject<EntityObject>()->getEntity(),
        NomadException,
        reportsRemovedEntity
    );
    BOOST_CHECK_EXCEPTION(
        (void)secondReceiver->getMemberValue("counter"), NomadException, reportsMissingStorage
    );
    const InterpreterValue coordinate(runtime.getFloatType(), RuntimeValue{NomadFloat{1.0f}});
    for (const auto* name : {"x", "y", "width", "height"}) {
        BOOST_TEST_CONTEXT(name) {
            BOOST_CHECK_EXCEPTION(
                (void)firstReceiver->getMemberValue(name), NomadException, reportsMissingStorage
            );
            BOOST_CHECK_EXCEPTION(
                firstReceiver->setMemberValue(name, coordinate), NomadException, reportsMissingStorage
            );
            BOOST_CHECK_EXCEPTION(
                (void)secondReceiver->getMemberValue(name), NomadException, reportsMissingStorage
            );
            BOOST_CHECK_EXCEPTION(
                secondReceiver->setMemberValue(name, coordinate), NomadException, reportsMissingStorage
            );
        }
    }
}

BOOST_AUTO_TEST_CASE(native_entity_field_layouts_do_not_expand_after_creation) {
    auto game = createGame();
    runtime.initializeScripts();
    Scene scene(game.get(), 1);
    scene.addEntity(std::make_unique<Entity>(
        scene,
        game->getEntityVariables(),
        1,
        0.0f,
        0.0f,
        0
    ));
    const auto initializer = compileObjectScript(
        "Entity", "entities.newFields", "this.counter = 42\nreturn this.counter"
    );
    runtime.initializeScripts();
    scene.addEntity(std::make_unique<Entity>(
        scene,
        game->getEntityVariables(),
        2,
        0.0f,
        0.0f,
        0
    ));
    const auto* type = runtime.getTypeByName("Entity")->asClassType();
    const Interpreter interpreter(*virtualMachine);
    auto existing = interpreter.createObjectReceiver(*type, scene.getEntityById(1)->getEntityObject());
    auto fresh = interpreter.createObjectReceiver(*type, scene.getEntityById(2)->getEntityObject());
    BOOST_CHECK_EXCEPTION(
        (void)existing->getMemberValue("counter"),
        NomadException,
        [](const NomadException& error) {

            return NomadString(error.what()).find("field index is out of bounds") != NomadString::npos;
        }
    );
    BOOST_TEST(fresh->callMethod(initializer, {}).getValue().getIntegerValue() == 42);
}

BOOST_AUTO_TEST_CASE(scene_creation_methods_preserve_queue_targets_and_callback_captures) {
    auto game = createGame();
    const auto* sceneType = runtime.getTypeByName("Scene")->asClassType();
    BOOST_REQUIRE(sceneType != nullptr);
    for (const auto* name : {"createEntity", "createEntityByName", "createTextByNameEntity"}) {
        const auto* method = sceneType->getMethod(name);
        BOOST_REQUIRE(method != nullptr);
        BOOST_TEST(method->asScriptMethod() != nullptr);
    }

    const auto declarations = compile(
        "declareSceneRequests",
        "class SceneRequests\ncompleted = 0\n"
        "fun enqueue target:Scene\n"
        "requester = this\n"
        "target.createEntity 1.0 10.0 0 fun\nthis.name = \"queued\"\nend\n"
        "target.createEntityByName \"initializeEntity\" 2.0 20.0 0\n"
        "target.createEntityByNameThen \"initializeEntity\" 3.0 30.0 0 fun\n"
        "assert this.x == 3.0\nrequester.completed = requester.completed + 1\nend\n"
        "target.createEntityThen 4.0 40.0 0 fun\nthis.name = \"queued\"\nend fun\n"
        "assert this.x == 4.0\nrequester.completed = requester.completed + 1\nend\n"
        "target.createTextByNameEntity \"initializeEntity\" 5.0 50.0 0 \"named text\"\n"
        "target.createTextEntity 6.0 60.0 0 \"callable text\" fun\nthis.name = \"queued\"\nend\n"
        "target.createTextEntityAndThen \"initializeEntity\" 7.0 70.0 0 \"captured text\" fun\n"
        "assert this.x == 7.0\nrequester.completed = requester.completed + 1\nend\nend\nend\n"
        "fun initializeEntity entity:Entity\nentity.name = \"queued\"\nend\n"
        "fun wrongInitializer\nend\n"
        "fun wrongParameter value:int\nend\n"
        "fun wrongResult entity:Entity\nreturn entity\nend\n"
        "fun overloadedInitializer value:int\nend\n"
        "fun overloadedInitializer entity:Entity\nentity.name = \"overloaded\"\nend\n"
        "fun initializeRequestScene target:Scene\n"
        "requests = new SceneRequests\nglobal.sceneRequests = requests\n"
        "requests.enqueue target\nend\n"
        "fun initializeEmptyScene target:Scene\nend"
    );
    BOOST_TEST(declarations.isValid());
    runtime.initializeScripts();
    const auto firstId = game->createScene(
        "requests", virtualMachine->createClosure(&runtime, runtime.getScriptFunctionId("initializeEmptyScene"))
    );
    const auto secondId = game->createScene(
        "empty", virtualMachine->createClosure(&runtime, runtime.getScriptFunctionId("initializeEmptyScene"))
    );
    auto polls = 0;
    game->setExitHandler({}, [&] {
        return ++polls > 16 ||
            (game->getSceneById(firstId) != nullptr && game->getSceneById(secondId) != nullptr);
    });
    game->run();
    BOOST_REQUIRE(game->getSceneById(firstId) != nullptr);
    BOOST_REQUIRE(game->getSceneById(secondId) != nullptr);
    RuntimeValue targetValue;
    targetValue.setObjectValue(game->getSceneById(firstId)->getSceneObject());
    virtualMachine->executeFunction(runtime.getScriptFunctionId("initializeRequestScene"), {targetValue});
    BOOST_TEST(game->getEntityInitializerId("initializeEntity").isValid());
    BOOST_TEST(game->getEntityInitializerId("overloadedInitializer").isValid());
    BOOST_TEST(game->getEntityInitializerId("wrongInitializer").isInvalid());
    BOOST_TEST(game->getEntityInitializerId("wrongParameter").isInvalid());
    BOOST_TEST(game->getEntityInitializerId("wrongResult").isInvalid());
    polls = 0;
    game->setExitHandler({}, [&] {
        auto count = NomadIndex{0};
        if (auto* scene = game->getSceneById(firstId)) {
            scene->forEachEntities([&count](Entity*) { ++count; });
        }

        return ++polls > 16 || count == 7U;
    });
    game->run();
    auto* first = game->getSceneById(firstId);
    auto* second = game->getSceneById(secondId);
    BOOST_REQUIRE(first != nullptr);
    BOOST_REQUIRE(second != nullptr);
    std::vector<Entity*> entities;
    first->forEachEntities([&entities](Entity* entity) { entities.push_back(entity); });
    BOOST_REQUIRE(entities.size() == 7U);
    for (auto index = NomadIndex{0}; index < entities.size(); ++index) {
        BOOST_TEST(entities[index]->getX() == static_cast<NomadFloat>(index + 1));
        BOOST_TEST(entities[index]->getY() == static_cast<NomadFloat>((index + 1) * 10));
        BOOST_TEST(entities[index]->getName() == "queued");
    }

    BOOST_TEST(entities[4]->getText() == "named text");
    BOOST_TEST(entities[5]->getText() == "callable text");
    BOOST_TEST(entities[6]->getText() == "captured text");
    auto secondCount = NomadIndex{0};
    second->forEachEntities([&secondCount](Entity*) { ++secondCount; });
    BOOST_TEST(secondCount == 0U);
    RuntimeValue requestsValue;
    runtime.getContextVariableValue(runtime.getContextVariableId("global.sceneRequests"), requestsValue);
    const Interpreter interpreter(*virtualMachine);
    auto requests = interpreter.createObjectReceiver(
        *runtime.getTypeByName("SceneRequests")->asClassType(), requestsValue.getObjectValue()
    );
    BOOST_TEST(requests->getMemberValue("completed").getValue().getIntegerValue() == 3);

    auto& logger = log::getLogger();
    logger.flush();
    const auto previousLevel = logger.getLogLevel();
    const auto sinkId = logger.createMemorySink();
    BOOST_SCOPE_EXIT_ALL(&) {
        logger.removeSink(sinkId);
        logger.setLogLevel(previousLevel);
    };

    logger.setLogLevel(LogLevel::Warning);
    auto* sink = static_cast<MemorySink*>(logger.getSink(sinkId));
    BOOST_REQUIRE(sink != nullptr);
    generated::game::Scene target(*virtualMachine, first->getSceneObject());
    game->getCurrentContext()->reset(second, nullptr);
    target.invokeCreateEntityByName(*virtualMachine, "missing.entity", 8.0f, 80.0f, 0);
    target.invokeCreateTextByNameEntity(*virtualMachine, "missing.entity", 9.0f, 90.0f, 0, "missing text");
    for (const auto* name : {"wrongInitializer", "wrongParameter", "wrongResult"}) {
        target.invokeCreateEntityByName(*virtualMachine, name, 10.0f, 100.0f, 0);
    }

    BOOST_TEST(game->getCurrentContext()->getScene() == second);
    polls = 0;
    game->setExitHandler({}, [&polls] { return ++polls > 2; });
    game->run();
    auto firstCount = NomadIndex{0};
    first->forEachEntities([&firstCount](Entity*) { ++firstCount; });
    BOOST_TEST(firstCount == 7U);
    logger.flush();
    BOOST_TEST(std::ranges::count_if(sink->getEntries(), [](const LogEntry& entry) {
        return entry.level == LogLevel::Warning &&
            entry.message.find("must name a void script function taking one Entity argument") != NomadString::npos;
    }) == 5);
}

BOOST_AUTO_TEST_CASE(tile_map_entity_initializers_receive_the_created_entity_and_reject_wrong_signatures) {
    auto game = createGame();
    compile(
        "mapInitializers",
        "fun createMapScene target:Scene\nend\n"
        "fun initializeMapEntity entity:Entity\n"
        "assert entity.x == 3.0\nassert entity.y == 4.0\n"
        "assert entity.width == 5.0\nassert entity.height == 6.0\n"
        "entity.name = \"map entity\"\nend\n"
        "fun wrongMapInitializer\nend\n"
    );
    directory.write("entities.tmj", R"json({
        "width": 1,
        "height": 1,
        "tilewidth": 16,
        "tileheight": 16,
        "tilesets": [{"firstgid": 1, "tilecount": 1, "tiles": []}],
        "layers": [{
            "name": "layer-0-entities",
            "objects": [
                {"id": 1, "x": 3.0, "y": 4.0, "width": 5.0, "height": 6.0,
                 "properties": [{"name": "script", "value": "initializeMapEntity"}]},
                {"id": 2, "x": 7.0, "y": 8.0, "width": 0.0, "height": 0.0,
                 "properties": [{"name": "script", "value": "wrongMapInitializer"}]}
            ]
        }]
    })json");
    runtime.initializeScripts();
    auto* textures = game->getResources()->getTextures();
    textures->reserveAdditionalTextures(1);
    textures->commitPreparedTextures({textures->createTexture("map-tiles", 16, 16)});
    const auto sceneId = game->createScene(
        "map", virtualMachine->createClosure(&runtime, runtime.getScriptFunctionId("createMapScene"))
    );
    auto polls = 0;
    game->setExitHandler({}, [&] { return ++polls > 16 || game->getSceneById(sceneId) != nullptr; });
    game->run();
    auto* scene = game->getSceneById(sceneId);
    BOOST_REQUIRE(scene != nullptr);
    scene->loadTileMap("entities.tmj", "map-tiles");
    BOOST_TEST(scene->getEntityById(1) == nullptr);
    polls = 0;
    game->setExitHandler({}, [&] { return ++polls > 16 || scene->getEntityById(1) != nullptr; });
    game->run();
    const auto* entity = scene->getEntityById(1);
    BOOST_REQUIRE(entity != nullptr);
    BOOST_TEST(entity->getName() == "map entity");
    BOOST_TEST(entity->getWidth() == 5.0f);
    BOOST_TEST(entity->getHeight() == 6.0f);
    auto count = NomadIndex{0};
    scene->forEachEntities([&count](Entity*) { ++count; });
    BOOST_TEST(count == 1U);
}

BOOST_AUTO_TEST_CASE(queued_scene_initializers_preserve_captures_and_run_before_post_create) {
    auto* game = createHubOwnedGame();
    const auto enqueue = compile(
        "enqueueCapturedScenes",
        "params label:string\n"
        "captured = $\"{label}:scene\"\n"
        "global.sceneStage = 0\n"
        "global.capturedScene = game.createSceneThen fun\n"
        "assert game.isInScene\n"
        "assert global.sceneStage == 0\n"
        "this.z = 17\nthis.setCameraPosition 4.0 5.0\nglobal.sceneLabel = captured\n"
        "global.initializedScene = this\nglobal.sceneStage = 1\n"
        "end fun\n"
        "assert game.isInScene\n"
        "assert global.sceneStage == 1\nglobal.sceneStage = 2\n"
        "end\n"
        "global.otherScene = game.createScene fun\n"
        "global.otherLabel = captured\n"
        "end\n"
        "captured = \"changed after enqueue\"\n"
    );
    runtime.initializeScripts();
    RuntimeValue label;
    const RuntimeValueGuard labelOwner(*runtime.getStringType(), &label);
    label.setStringValue("captured");
    virtualMachine->executeFunction(enqueue, {label});
    RuntimeValue requested;
    runtime.getContextVariableValue(runtime.getContextVariableId("global.capturedScene"), requested);
    const auto firstId = requested.getIdValue();
    runtime.getContextVariableValue(runtime.getContextVariableId("global.otherScene"), requested);
    const auto secondId = requested.getIdValue();
    BOOST_TEST(game->getSceneById(firstId) == nullptr);
    auto polls = 0;
    game->setExitHandler({}, [&] {
        return ++polls > 16 ||
            (game->getSceneById(firstId) != nullptr && game->getSceneById(secondId) != nullptr);
    });
    game->run();
    BOOST_REQUIRE(game->getSceneById(firstId) != nullptr);
    BOOST_TEST(game->getSceneById(firstId)->getZ() == 17);
    BOOST_TEST(game->getSceneById(firstId)->getCameraX() == 4.0f);
    BOOST_TEST(game->getSceneById(firstId)->getCameraY() == 5.0f);
    RuntimeValue value;
    runtime.getContextVariableValue(runtime.getContextVariableId("global.sceneLabel"), value);
    BOOST_TEST(value.getStringValue() == "captured:scene");
    runtime.getContextVariableValue(runtime.getContextVariableId("global.otherLabel"), value);
    BOOST_TEST(value.getStringValue() == "captured:scene");
    runtime.getContextVariableValue(runtime.getContextVariableId("global.initializedScene"), value);
    BOOST_TEST(value.getObjectValue() == game->getSceneById(firstId)->getSceneObject());
    runtime.getContextVariableValue(runtime.getContextVariableId("global.sceneStage"), value);
    BOOST_TEST(value.getIntegerValue() == 2);
}

BOOST_AUTO_TEST_CASE(queued_entity_initializers_preserve_captures_and_target_context) {
    auto game = createGame();
    const auto enqueue = compile(
        "enqueueCapturedEntities",
        "fun createEmptyScene target:Scene\nend\n"
        "fun enqueue target:Scene label:string\n"
        "captured = $\"{label}:entity\"\n"
        "target.createEntity 1.0 10.0 0 fun\nthis.name = captured\nend\n"
        "target.createEntityThen 2.0 20.0 0 fun\n"
        "this.name = captured\nthis.x = this.x + 1.0\n"
        "end fun\n"
        "assert this.x == 3.0\nassert this.name == captured\nthis.y = 25.0\nend\n"
        "target.createTextEntity 4.0 40.0 0 \"captured text\" fun\nthis.name = captured\nend\n"
        "captured = \"changed after enqueue\"\nend\n"
    );
    runtime.initializeScripts();
    BOOST_TEST(enqueue.isValid());
    const auto sceneId = game->createScene(
        "capturedEntities", virtualMachine->createClosure(&runtime, runtime.getScriptFunctionId("createEmptyScene"))
    );
    auto polls = 0;
    game->setExitHandler({}, [&] { return ++polls > 16 || game->getSceneById(sceneId) != nullptr; });
    game->run();
    auto* scene = game->getSceneById(sceneId);
    BOOST_REQUIRE(scene != nullptr);
    RuntimeValue sceneValue;
    sceneValue.setObjectValue(scene->getSceneObject());
    RuntimeValue label;
    const RuntimeValueGuard labelOwner(*runtime.getStringType(), &label);
    label.setStringValue("captured");
    virtualMachine->executeFunction(runtime.getScriptFunctionId("enqueue"), {sceneValue, label});
    auto count = NomadIndex{0};
    scene->forEachEntities([&count](Entity*) { ++count; });
    BOOST_TEST(count == 0U);
    polls = 0;
    game->setExitHandler({}, [&] {
        count = 0;
        scene->forEachEntities([&count](Entity*) { ++count; });

        return ++polls > 16 || count == 3U;
    });
    game->run();
    std::vector<Entity*> entities;
    scene->forEachEntities([&entities](Entity* entity) { entities.push_back(entity); });
    BOOST_REQUIRE(entities.size() == 3U);
    for (const auto* entity : entities) {
        BOOST_TEST(entity->getName() == "captured:entity");
        const generated::game::Entity handle(*virtualMachine, entity->getEntityObject());
        BOOST_TEST(handle.getId(*virtualMachine) == entity->getId());
        BOOST_TEST(scene->getEntityById(toNomadId(handle.getId(*virtualMachine))) == entity);
    }

    BOOST_TEST(entities[0]->getX() == 1.0);
    BOOST_TEST(entities[1]->getX() == 3.0);
    BOOST_TEST(entities[1]->getY() == 25.0);
    BOOST_TEST(entities[2]->getText() == "captured text");
}

BOOST_AUTO_TEST_CASE(entity_creation_initializer_failure_prevents_completion_without_replacing_the_entity) {
    auto game = createGame();
    auto completed = false;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "failEntityCreation",
        [](VirtualMachine*) { throw NomadException("Entity initializer failed"); },
        {},
        runtime.getVoidType(),
        ""
    ).isValid());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "completeEntityCreation",
        [&](VirtualMachine*) { completed = true; },
        {},
        runtime.getVoidType(),
        ""
    ).isValid());
    compile(
        "failingEntityCreation",
        "fun createFailureScene target:Scene\nend\n"
        "fun enqueueFailure target:Scene\n"
        "target.createEntityThen 1.0 2.0 0 fun\n"
        "this.name = \"initialized before failure\"\nfailEntityCreation\n"
        "end fun\ncompleteEntityCreation\nend\nend\n"
    );
    runtime.initializeScripts();
    const auto sceneId = game->createScene(
        "failure", virtualMachine->createClosure(&runtime, runtime.getScriptFunctionId("createFailureScene"))
    );
    auto polls = 0;
    game->setExitHandler({}, [&] { return ++polls > 16 || game->getSceneById(sceneId) != nullptr; });
    game->run();
    auto* scene = game->getSceneById(sceneId);
    BOOST_REQUIRE(scene != nullptr);
    RuntimeValue target;
    target.setObjectValue(scene->getSceneObject());
    virtualMachine->executeFunction(runtime.getScriptFunctionId("enqueueFailure"), {target});
    BOOST_TEST(scene->getEntityById(1) == nullptr);
    polls = 0;
    game->setExitHandler({}, [&] { return ++polls > 16; });
    BOOST_CHECK_EXCEPTION(
        game->run(),
        NomadException,
        [](const NomadException& error) {
            return NomadString{error.what()} == "Entity initializer failed";
        }
    );
    BOOST_TEST(!completed);
    BOOST_REQUIRE(scene->getEntityById(1) != nullptr);
    BOOST_TEST(scene->getEntityById(1)->getName() == "initialized before failure");
}

BOOST_AUTO_TEST_CASE(entity_creation_completion_rejects_an_entity_removed_during_initialization) {
    auto game = createGame();
    auto completed = false;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "removeInitializingEntity",
        [&](VirtualMachine*) {
            auto* context = game->getCurrentContext();
            context->getScene()->removeEntity(context->getThisEntity());
        },
        {},
        runtime.getVoidType(),
        ""
    ).isValid());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "completeRemovedEntity",
        [&](VirtualMachine*) { completed = true; },
        {},
        runtime.getVoidType(),
        ""
    ).isValid());
    compile(
        "removedCreationEntity",
        "fun createRemovalScene target:Scene\nend\n"
        "fun enqueueRemoval target:Scene\n"
        "target.createEntityThen 1.0 2.0 0 fun\nremoveInitializingEntity\n"
        "end fun\ncompleteRemovedEntity\nend\nend\n"
    );
    runtime.initializeScripts();
    const auto sceneId = game->createScene(
        "removal", virtualMachine->createClosure(&runtime, runtime.getScriptFunctionId("createRemovalScene"))
    );
    auto polls = 0;
    game->setExitHandler({}, [&] { return ++polls > 16 || game->getSceneById(sceneId) != nullptr; });
    game->run();
    auto* scene = game->getSceneById(sceneId);
    BOOST_REQUIRE(scene != nullptr);
    RuntimeValue target;
    target.setObjectValue(scene->getSceneObject());
    virtualMachine->executeFunction(runtime.getScriptFunctionId("enqueueRemoval"), {target});
    polls = 0;
    game->setExitHandler({}, [&] { return ++polls > 16; });
    BOOST_CHECK_EXCEPTION(
        game->run(),
        NomadException,
        [](const NomadException& error) {
            return NomadString{error.what()}.find("Entity is no longer available") != NomadString::npos;
        }
    );
    BOOST_TEST(!completed);
    BOOST_TEST(scene->getEntityById(1) == nullptr);
    game->getCurrentContext()->reset(nullptr, nullptr);
}

BOOST_AUTO_TEST_CASE(canceling_queued_entity_creation_releases_both_message_captures) {
    auto game = createGame();
    compile(
        "cancelEntityMessages",
        "fun createCancellationScene target:Scene\nend\n"
        "fun enqueueCancelled target:Scene label:string\n"
        "captured = $\"{label}:pending\"\n"
        "target.createEntityThen 1.0 2.0 0 fun\nthis.name = captured\n"
        "end fun\nassert this.name == captured\nend\nreturn captured\nend\n"
    );
    runtime.initializeScripts();
    const auto sceneId = game->createScene(
        "cancellation", virtualMachine->createClosure(&runtime, runtime.getScriptFunctionId("createCancellationScene"))
    );
    auto polls = 0;
    game->setExitHandler({}, [&] { return ++polls > 16 || game->getSceneById(sceneId) != nullptr; });
    game->run();
    auto* scene = game->getSceneById(sceneId);
    BOOST_REQUIRE(scene != nullptr);
    RuntimeValue target;
    target.setObjectValue(scene->getSceneObject());
    RuntimeValue label;
    const RuntimeValueGuard labelOwner(*runtime.getStringType(), &label);
    label.setStringValue("captured");
    const std::array arguments{
        InterpreterValue(runtime.getTypeByName("Scene"), target),
        InterpreterValue(runtime.getStringType(), label)
    };
    const auto captured = Interpreter(*virtualMachine).runFunction(
        runtime.getScriptFunctionId("enqueueCancelled"), arguments
    );
    auto* retained = captured.getValue().getObjectValue();
    BOOST_REQUIRE(retained != nullptr);
    BOOST_TEST(retained->getReferenceCount() > 1);
    BOOST_TEST(scene->getEntityById(1) == nullptr);
    game->releaseScriptState();
    BOOST_TEST(retained->getReferenceCount() == 1);
    BOOST_TEST(captured.getValue().getStringValue() == "captured:pending");
}

BOOST_AUTO_TEST_CASE(scene_creation_captures_trailing_callbacks_before_values_and_runs_them_after_queuing) {
    auto game = createGame();
    std::vector<NomadInteger> evaluations;
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "recordSceneCreation",
        [&](const NomadInteger marker) { evaluations.push_back(marker); },
        {{"marker", ""}},
        ""
    ).isValid());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "requestX",
        [&] {
            evaluations.push_back(5);

            return NomadFloat{7.0f};
        },
        {},
        ""
    ).isValid());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "requestY",
        [&] {
            evaluations.push_back(4);

            return NomadFloat{13.0f};
        },
        {},
        ""
    ).isValid());
    BOOST_REQUIRE(runtime.registerNativeFunction(
        "requestLayer",
        [&] {
            evaluations.push_back(3);

            return NomadInteger{2};
        },
        {},
        ""
    ).isValid());
    compile("sceneCallbackOrder", R"nomad(
fun emptyScene target:Scene
end
fun keep operation:Entity.OnCreation
    return operation
end
fun makeInitializer label:string
    recordSceneCreation 2
    return keep fun
        this.name = label
        this.x = this.x + 1.0
        recordSceneCreation 6
    end
end
fun makeCompletion label:string
    recordSceneCreation 1
    return keep fun
        assert this.name == label
        assert this.x == 8.0
        assert this.y == 13.0
        this.y = 14.0
        recordSceneCreation 7
    end
end
fun enqueue target:Scene label:string
    target.createEntityThen requestX requestY requestLayer (makeInitializer label) (makeCompletion label)
    label = "changed after queuing"
end
fun enqueueSimple target:Scene label:string
    target.createEntity requestX requestY requestLayer (makeInitializer label)
    label = "changed after queuing"
end
fun enqueueThen target:Scene label:string
    target.createEntityThen 4.0 8.0 1 fun
        this.name = label
        recordSceneCreation 8
    end then
    assert this.name == label
    this.y = 9.0
    recordSceneCreation 9
end
)nomad");
    BOOST_TEST(evaluations.empty());
    runtime.initializeScripts();
    const auto sceneId = game->createScene(
        "callbackOrder", virtualMachine->createClosure(&runtime, runtime.getScriptFunctionId("emptyScene"))
    );
    auto polls = 0;
    game->setExitHandler({}, [&] {
        return ++polls > 16 || game->getSceneById(sceneId) != nullptr;
    });
    game->run();
    auto* scene = game->getSceneById(sceneId);
    BOOST_REQUIRE(scene != nullptr);
    RuntimeValue sceneValue;
    sceneValue.setObjectValue(scene->getSceneObject());
    RuntimeValue label;
    const RuntimeValueGuard labelOwner(*runtime.getStringType(), &label);
    label.setStringValue("captured");
    virtualMachine->executeFunction(runtime.getScriptFunctionId("enqueue"), {sceneValue, label});
    virtualMachine->executeFunction(runtime.getScriptFunctionId("enqueueThen"), {sceneValue, label});
    virtualMachine->executeFunction(runtime.getScriptFunctionId("enqueueSimple"), {sceneValue, label});
    BOOST_TEST(
        evaluations == std::vector<NomadInteger>({1, 2, 3, 4, 5, 2, 3, 4, 5}),
        boost::test_tools::per_element()
    );
    BOOST_TEST(scene->getEntityById(1) == nullptr);
    BOOST_TEST(scene->getEntityById(2) == nullptr);
    BOOST_TEST(scene->getEntityById(3) == nullptr);
    polls = 0;
    game->setExitHandler({}, [&] {
        return ++polls > 16 || scene->getEntityById(3) != nullptr;
    });
    game->run();
    const auto* first = scene->getEntityById(1);
    const auto* second = scene->getEntityById(2);
    const auto* third = scene->getEntityById(3);
    BOOST_REQUIRE(first != nullptr);
    BOOST_REQUIRE(second != nullptr);
    BOOST_REQUIRE(third != nullptr);
    BOOST_TEST(
        evaluations == std::vector<NomadInteger>({1, 2, 3, 4, 5, 2, 3, 4, 5, 6, 7, 8, 9, 6}),
        boost::test_tools::per_element()
    );
    BOOST_TEST(first->getName() == "captured");
    BOOST_TEST(first->getX() == 8.0f);
    BOOST_TEST(first->getY() == 14.0f);
    BOOST_TEST(first->getLayer() == 2);
    BOOST_TEST(second->getName() == "captured");
    BOOST_TEST(second->getX() == 4.0f);
    BOOST_TEST(second->getY() == 9.0f);
    BOOST_TEST(second->getLayer() == 1);
    BOOST_TEST(third->getName() == "captured");
    BOOST_TEST(third->getX() == 8.0f);
    BOOST_TEST(third->getY() == 13.0f);
    BOOST_TEST(third->getLayer() == 2);
}

BOOST_AUTO_TEST_CASE(canceling_queued_scene_initializers_releases_their_captured_values) {
    NomadStringObject::createEmpty()->releaseRef();

    auto* game = createHubOwnedGame();
    const auto enqueue = compile(
        "cancelCapturedScene",
        "params label:string\ncaptured = $\"{label}:pending\"\n"
        "game.createScene fun\ngame.name = captured\nend\n"
    );
    runtime.initializeScripts();
    RuntimeValue label;
    const RuntimeValueGuard labelOwner(*runtime.getStringType(), &label);
    label.setStringValue("captured");
    const auto objectsBefore = Runtime::getObjectCount();
    virtualMachine->executeFunction(enqueue, {label});
    BOOST_TEST(Runtime::getObjectCount() > objectsBefore);
    game->releaseScriptState();
    BOOST_TEST(Runtime::getObjectCount() == objectsBefore);
    BOOST_TEST(game->getName().empty());
}

BOOST_AUTO_TEST_CASE(window_aliases_and_child_views_mutate_live_game_state) {
    auto game = createGame();
    const auto functionId = compile(
        "updateWindow",
        "window = game.window\nmouse = window.mouse\nresolution = window.resolution\n"
        "window.setSizeAndCenter 640 360\nwindow.setResolution 320 180\n"
        "window.title = \"Property title\"\nassert window.title == \"Property title\"\n"
        "window.setTitle \"Method title\"\n"
        "window.setFps 75\nassert window.fps == 75\nwindow.fps = 90\n"
        "mouse.x = 16.0\nmouse.y = -4.0\n"
        "assert game.window.mouse.x == 16.0\nassert game.window.mouse.y == -4.0\n"
        "assert mouse.deltaX == -16.0\nassert mouse.deltaY == 4.0\n"
        "resolution.width = 400\nresolution.height = 225\n"
        "window.width = 720\nwindow.height = 405\n"
        "return $\"{window.title}:{resolution.width}x{resolution.height}\""
    );
    RuntimeValue result;
    const RuntimeValueGuard resultOwner(*runtime.getStringType(), &result);
    runtime.initializeScripts();
    virtualMachine->executeFunction(functionId, {}, result);
    BOOST_TEST(result.getStringValue() == "Method title:400x225");
    BOOST_TEST(game->getWindowSize().getX() == 720);
    BOOST_TEST(game->getWindowSize().getY() == 405);
    BOOST_TEST(game->getResolution().getX() == 400);
    BOOST_TEST(game->getResolution().getY() == 225);
    BOOST_TEST(game->getFps() == 90U);

    const Interpreter interpreter(*virtualMachine);
    InterpreterContext context(interpreter);
    BOOST_REQUIRE(interpreter.execute("window = game.window", context));
    BOOST_REQUIRE(interpreter.execute("resolution = window.resolution", context));
    game->setResolution(128, 72);
    BOOST_REQUIRE(interpreter.execute("resolution.width", context));
    BOOST_TEST(context.getResult()->getValue().getIntegerValue() == 128);
    BOOST_REQUIRE(interpreter.execute("resolution.height = 96", context));
    BOOST_TEST(game->getResolution().getY() == 96);
    BOOST_REQUIRE(interpreter.execute("window.title = \"Interpreter title\"", context));
    BOOST_REQUIRE(interpreter.execute("game.window.title", context));
    BOOST_TEST(context.getResult()->getValue().getStringValue() == "Interpreter title");
}

BOOST_AUTO_TEST_CASE(window_members_enforce_permissions_without_legacy_registrations) {
    auto game = createGame();
    for (
        auto id = runtime.getFirstDynamicVariableId();
        id.isValid();
        id = runtime.getNextDynamicVariableId(id)
    ) {
        BOOST_TEST(!runtime.getDynamicVariableName(id).starts_with("window."));
    }

    for (const auto* function : runtime.getNativeFunctions()) {
        BOOST_TEST(!function->getQualifiedName().starts_with("window."));
        BOOST_TEST(!function->getQualifiedName().starts_with("game.window."));
    }

    const Interpreter interpreter(*virtualMachine);
    InterpreterContext context(interpreter);
    for (const auto* source : {
        "game.window = 42",
        "game.window.mouse = game.window.mouse",
        "game.window.resolution = game.window.resolution",
        "game.window.mouse.deltaX = 1.0",
        "game.window.hasFocus = true",
        "game.window.isFullScreen = true",
        "game.window.fps = 1.0",
        "new game.Window"
    }) {
        BOOST_TEST_CONTEXT(source) {
            BOOST_TEST(!interpreter.execute(source, context));
            BOOST_TEST(context.hasError());
        }
    }
}

BOOST_AUTO_TEST_CASE(retained_window_and_child_references_reject_use_after_game_destruction) {
    auto game = createGame();
    const Interpreter interpreter(*virtualMachine);
    const auto constantId = runtime.getConstantId("game.window");
    RuntimeValue value;
    runtime.getConstantValue(constantId, value);
    const InterpreterValue window(runtime.getConstantType(constantId), value);
    auto windowReceiver = interpreter.createObjectReceiver(
        *window.getType()->asClassType(), window.getValue().getObjectValue()
    );
    const auto mouse = windowReceiver->getMemberValue("mouse");
    const auto resolution = windowReceiver->getMemberValue("resolution");
    auto mouseReceiver = interpreter.createObjectReceiver(
        *mouse.getType()->asClassType(), mouse.getValue().getObjectValue()
    );
    auto resolutionReceiver = interpreter.createObjectReceiver(
        *resolution.getType()->asClassType(), resolution.getValue().getObjectValue()
    );
    const auto method = runtime.resolveMethod(window.getType(), "setFps", {runtime.getIntegerType()});
    BOOST_REQUIRE(method.isResolved());
    const auto readFunctionId = compile(
        "readRetainedWindow", "params window:game.Window\nreturn window.width"
    );
    runtime.initializeScripts();
    game.reset();

    const auto reportsUnavailableWindow = [](const NomadException& error) {

        return NomadString(error.what()).find("Window is no longer available") != NomadString::npos;
    };
    BOOST_CHECK_EXCEPTION(
        (void)windowReceiver->getMemberValue("width"), NomadException, reportsUnavailableWindow
    );
    BOOST_CHECK_EXCEPTION(
        (void)mouseReceiver->getMemberValue("x"), NomadException, reportsUnavailableWindow
    );
    BOOST_CHECK_EXCEPTION(
        (void)resolutionReceiver->getMemberValue("width"), NomadException, reportsUnavailableWindow
    );
    const InterpreterValue fps(runtime.getIntegerType(), RuntimeValue{NomadInteger{60}});
    BOOST_CHECK_EXCEPTION(
        (void)interpreter.runObjectMethod(window, method.id, {&fps, 1}),
        NomadException,
        reportsUnavailableWindow
    );
    RuntimeValue result;
    BOOST_CHECK_EXCEPTION(
        virtualMachine->executeFunction(readFunctionId, {window.getValue()}, result),
        NomadException,
        reportsUnavailableWindow
    );
}

BOOST_AUTO_TEST_CASE(window_callbacks_capture_lexical_receivers_and_can_clear_themselves) {
    auto game = createGame();
    const auto functionId = compile(
        "installWindowCallbacks",
        "class WindowEvents\nresizeWidth = 0\nresizeHeight = 0\ncloseCount = 0\n"
        "fun install\n"
        "game.window.onResize fun width height\n"
        "this.resizeWidth = width\nthis.resizeHeight = height\n"
        "game.window.clearOnResize\nend\n"
        "game.window.onClose fun\nthis.closeCount = this.closeCount + 1\n"
        "game.window.clearOnClose\nend\nend\nend\n"
        "events = new WindowEvents\nglobal.windowEvents = events\nevents.install"
    );
    runtime.initializeScripts();
    virtualMachine->executeFunction(functionId);
    auto windowCount = 0;
    auto** windows = SDL_GetWindows(&windowCount);
    BOOST_REQUIRE(windows != nullptr);
    const auto windowId = windowCount == 1 ? SDL_GetWindowID(windows[0]) : SDL_WindowID{};
    SDL_free(windows);
    BOOST_REQUIRE(windowId != 0);
    SDL_FlushEvents(SDL_EVENT_FIRST, SDL_EVENT_LAST);

    for (const auto width : {320, 640}) {
        SDL_Event event{};
        event.type = SDL_EVENT_WINDOW_RESIZED;
        event.window.windowID = windowId;
        event.window.data1 = width;
        event.window.data2 = width / 2;
        BOOST_REQUIRE(SDL_PushEvent(&event));
    }

    for (auto index = 0; index < 2; ++index) {
        SDL_Event event{};
        event.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
        event.window.windowID = windowId;
        BOOST_REQUIRE(SDL_PushEvent(&event));
    }

    auto polls = 0;
    game->setExitHandler({}, [&polls] {

        return ++polls > 16;
    });
    game->run();
    BOOST_TEST(!game->running());
    const Interpreter interpreter(*virtualMachine);
    RuntimeValue eventsValue;
    runtime.getContextVariableValue(runtime.getContextVariableId("global.windowEvents"), eventsValue);
    const InterpreterValue events(runtime.getTypeByName("WindowEvents"), eventsValue);
    auto receiver = interpreter.createObjectReceiver(
        *events.getType()->asClassType(), events.getValue().getObjectValue()
    );
    BOOST_TEST(receiver->getMemberValue("resizeWidth").getValue().getIntegerValue() == 320);
    BOOST_TEST(receiver->getMemberValue("resizeHeight").getValue().getIntegerValue() == 160);
    BOOST_TEST(receiver->getMemberValue("closeCount").getValue().getIntegerValue() == 1);
}

BOOST_AUTO_TEST_CASE(window_properties_remain_available_in_debug_inspection) {
    options.debug = true;
    auto game = createGame();
    game->onEntryExecuted();
    game->setDebugConsoleVisible(true);
    auto polls = 0;
    game->setExitHandler({}, [&polls] {

        return ++polls > 3;
    });
    BOOST_CHECK_NO_THROW(game->run());
    BOOST_TEST(polls > 3);
}

BOOST_AUTO_TEST_CASE(windowed_creation_does_not_compile_or_execute_entry)
{
    const auto functionCount = runtime.getScriptFunctionCount();
    auto game = Game::createForRuntime(&runtime, options, false);

    BOOST_TEST(game->getRuntime() == &runtime);
    BOOST_TEST(game->getResources() != nullptr);
    BOOST_TEST(game->getCanvas() != nullptr);
    BOOST_TEST(runtime.getScriptFunctionCount() == functionCount);
    BOOST_TEST(!entryExecuted);
}

BOOST_AUTO_TEST_CASE(headless_creation_does_not_compile_or_execute_entry)
{
    const auto functionCount = runtime.getScriptFunctionCount();
    options.debug = true;
    auto game = Game::createForRuntime(&runtime, options, true);

    BOOST_TEST(game->getRuntime() == &runtime);
    BOOST_TEST(runtime.isDebug());
    BOOST_TEST(runtime.getScriptFunctionCount() == functionCount);
    BOOST_TEST(!entryExecuted);
}

BOOST_AUTO_TEST_CASE(debug_console_interprets_format_literal_arithmetic)
{
    options.debug = true;
    auto game = createGame(false);
    auto machine = runtime.createVirtualMachine();
    const Interpreter contextEvaluator(*machine);
    InterpreterContext context(contextEvaluator);

    for (const auto* source : {R"($"{1+2}")", R"(text = $"{1+2}")", "text"}) {
        BOOST_REQUIRE(context.getInterpreter().execute(source, context));
        BOOST_REQUIRE(context.getResult() != nullptr);
        if (!context.getResult()->getType()->isVoid()) {
            BOOST_TEST(context.getResult()->getType()->toString(context.getResult()->getStorage().data()) == "3");
        }
    }
}

BOOST_AUTO_TEST_CASE(explicit_sprite_loading_does_not_execute_the_script_entry)
{
    auto game = createGame(false);
    const auto prepared = compile("prepared", "return 17\n");
    BOOST_REQUIRE(prepared.isValid());
    game->loadSprites();
    RuntimeValue result;
    virtualMachine->executeFunction(runtime.getScriptFunctionId("prepared"), {}, result);
    BOOST_TEST(result.getIntegerValue() == 17);
    BOOST_TEST(!entryExecuted);
}

BOOST_AUTO_TEST_CASE(sprite_loading_is_deferred_until_explicit_loading)
{
    directory.write("sprites/broken.png", "not a PNG");
    options.sprites.directories = std::vector<NomadPath>{"sprites"};
    auto game = createGame(false);
    BOOST_CHECK_THROW(
        game->loadSprites(),
        SpritePackerException
    );
    BOOST_TEST(game->getResources()->getSprites()->getSpriteCount() == 0U);
}

BOOST_AUTO_TEST_CASE(game_executes_its_entry_and_releases_script_state)
{
    options.entryFunction = "init";
    auto game = createGame();
    game->executeEntry();
    game->onEntryExecuted();

    BOOST_TEST(entryExecuted);
    game->releaseScriptState();
    game->releaseScriptState();
    BOOST_TEST(game->getRuntime() == &runtime);
    BOOST_TEST(!game->running());
}

BOOST_AUTO_TEST_CASE(exit_poll_stops_run_before_processing_a_frame)
{
    auto game = createGame();
    auto pollCount = 0;
    auto requestCount = 0;
    game->setExitHandler(
        [&requestCount] {
            ++requestCount;
        },
        [&pollCount] {
            ++pollCount;
            return true;
        }
    );

    game->run();

    BOOST_TEST(pollCount == 1);
    BOOST_TEST(requestCount == 0);
    BOOST_TEST(!game->running());
}

BOOST_AUTO_TEST_CASE(quit_stops_game_before_notifying_host)
{
    auto game = createGame();
    auto requested = false;
    game->setExitHandler(
        [&game, &requested] {
            BOOST_TEST(!game->running());
            if (!requested) {
                requested = true;
                game->quit();
            }
        },
        {}
    );

    game->quit();

    BOOST_TEST(requested);
    BOOST_TEST(!game->running());
}

BOOST_AUTO_TEST_SUITE_END()
