foreach(REQUIRED IN ITEMS NOMAD_CLI NOMAD_RUNTIME_SUFFIX NOMAD_SYSTEM_LIBRARY NOMAD_COLLECTIONS_LIBRARY NOMAD_GAME_LIBRARY NOMAD_OS_LIBRARY NOMAD_LOG_LIBRARY NOMAD_FIXTURE_LIBRARY NOMAD_TEST_ROOT)
    if(NOT DEFINED ${REQUIRED})
        message(FATAL_ERROR "${REQUIRED} is required")
    endif()
endforeach()

include("${CMAKE_CURRENT_LIST_DIR}/TestProcess.cmake")

file(REMOVE_RECURSE "${NOMAD_TEST_ROOT}")
set(PROJECT "${NOMAD_TEST_ROOT}/system application")
nomadRunTestCommand("Create system application" COMMAND "${NOMAD_CLI}" init "${PROJECT}")
file(READ "${PROJECT}/nomad.toml" CONFIGURATION)
string(REGEX MATCH "executable = \"([^\"]+)\"" EXECUTABLE_FIELD "${CONFIGURATION}")
if(NOT EXECUTABLE_FIELD)
    message(FATAL_ERROR "Generated project has no executable name")
endif()
set(EXECUTABLE_NAME "${CMAKE_MATCH_1}")
string(REPLACE "modules = [\"game\"]" "modules = [\"system\"]" CONFIGURATION "${CONFIGURATION}")
string(REPLACE "entry = \"main\"\n" "" CONFIGURATION "${CONFIGURATION}")
file(WRITE "${PROJECT}/nomad.toml" "${CONFIGURATION}")
file(WRITE "${PROJECT}/res/scripts/main.nomad" "print \"SYSTEM_MODULE_COMPLETE\"\nsystem.exit\n")
nomadRunTestCommand("Check system-only application" COMMAND "${NOMAD_CLI}" check "${PROJECT}")
nomadRunTestCommand("Reject running an API-only application" EXPECT_FAILURE
    COMMAND "${NOMAD_CLI}" run "${PROJECT}")
get_filename_component(SDK_DIRECTORY "${NOMAD_CLI}" DIRECTORY)
set(RUNTIME "${SDK_DIRECTORY}/nomad-runtime${NOMAD_RUNTIME_SUFFIX}")
nomadRunTestCommand("Runtime help requires no project"
    COMMAND "${RUNTIME}" --help WORKING_DIRECTORY "${NOMAD_TEST_ROOT}" OUTPUT_MATCH "project-path")
nomadRunTestCommand("Runtime short help tolerates module-owned options"
    COMMAND "${RUNTIME}" --module-option "module value" -h
    WORKING_DIRECTORY "${NOMAD_TEST_ROOT}" OUTPUT_MATCH "no-assertions")
nomadRunTestCommand("Reject an empty project path" EXPECT_FAILURE
    COMMAND "${RUNTIME}" --project-path=
    WORKING_DIRECTORY "${NOMAD_TEST_ROOT}"
    OUTPUT_VARIABLE EMPTY_PATH_OUTPUT ERROR_VARIABLE EMPTY_PATH_ERROR)
if(NOT "${EMPTY_PATH_OUTPUT}${EMPTY_PATH_ERROR}" MATCHES "argument for option '--project-path'")
    message(FATAL_ERROR "Empty project path did not report a value error: ${EMPTY_PATH_OUTPUT}${EMPTY_PATH_ERROR}")
endif()
nomadRunTestCommand("Select project directory from outside project"
    COMMAND "${RUNTIME}" --project-path "${PROJECT}"
    WORKING_DIRECTORY "${NOMAD_TEST_ROOT}" EXPECT_FAILURE)
nomadRunTestCommand("Select project configuration from outside project"
    COMMAND "${RUNTIME}" --project-path "${PROJECT}/nomad.toml"
    WORKING_DIRECTORY "${NOMAD_TEST_ROOT}" EXPECT_FAILURE)
nomadRunTestCommand("Reject missing project path argument"
    EXPECT_FAILURE COMMAND "${RUNTIME}" --project-path
    WORKING_DIRECTORY "${NOMAD_TEST_ROOT}")
nomadRunTestCommand("Reject option in place of project path"
    EXPECT_FAILURE COMMAND "${RUNTIME}" --project-path --debug
    WORKING_DIRECTORY "${NOMAD_TEST_ROOT}")
nomadRunTestCommand("Package system-only application" TIMEOUT 120 COMMAND "${NOMAD_CLI}" package "${PROJECT}")
file(GLOB ARCHIVES "${PROJECT}/dist/*.zip")
list(LENGTH ARCHIVES COUNT)
if(NOT COUNT EQUAL 1)
    message(FATAL_ERROR "Expected one system application package: ${ARCHIVES}")
endif()
list(GET ARCHIVES 0 ARCHIVE)
set(EXTRACTED "${NOMAD_TEST_ROOT}/extracted")
file(ARCHIVE_EXTRACT INPUT "${ARCHIVE}" DESTINATION "${EXTRACTED}")
if(NOT EXISTS "${EXTRACTED}/modules/system/${NOMAD_SYSTEM_LIBRARY}"
    OR EXISTS "${EXTRACTED}/modules/collections"
    OR EXISTS "${EXTRACTED}/modules/game"
    OR EXISTS "${EXTRACTED}/modules/log" OR EXISTS "${EXTRACTED}/${NOMAD_SYSTEM_LIBRARY}")
    message(FATAL_ERROR "System application did not include exactly the required Nomad modules")
endif()
file(GLOB GRAPHICAL_LIBRARIES "${EXTRACTED}/*SDL*" "${EXTRACTED}/*box2d*")
if(GRAPHICAL_LIBRARIES)
    message(FATAL_ERROR "System-only package contains graphical dependencies: ${GRAPHICAL_LIBRARIES}")
endif()
file(READ "${EXTRACTED}/nomad.toml" RELEASE)
if(RELEASE MATCHES "[\"']game[\"']" OR NOT RELEASE MATCHES "[\"']system[\"']")
    message(FATAL_ERROR "Release module list does not match the resolved system-only modules")
endif()
set(PROGRAM "${EXTRACTED}/${EXECUTABLE_NAME}${NOMAD_RUNTIME_SUFFIX}")
nomadRunTestCommand("Reject running a packaged API-only application" COMMAND "${PROGRAM}"
    WORKING_DIRECTORY "${EXTRACTED}" EXPECT_FAILURE)
file(RENAME "${EXTRACTED}/modules/system/${NOMAD_SYSTEM_LIBRARY}"
    "${EXTRACTED}/modules/system/${NOMAD_SYSTEM_LIBRARY}.missing")
nomadRunTestCommand("Reject missing packaged module without SDK fallback"
    EXPECT_FAILURE COMMAND "${PROGRAM}" WORKING_DIRECTORY "${EXTRACTED}")

string(REPLACE "modules = [\"system\"]" "modules = [\"system\", \"collections\"]"
    CONFIGURATION "${CONFIGURATION}")
file(WRITE "${PROJECT}/nomad.toml" "${CONFIGURATION}")
nomadRunTestCommand("Check application with collections module" COMMAND "${NOMAD_CLI}" check "${PROJECT}")
nomadRunTestCommand("Reject running API-only collections modules" COMMAND "${NOMAD_CLI}" run "${PROJECT}"
    EXPECT_FAILURE)
nomadRunTestCommand("Package application with collections module" TIMEOUT 120
    COMMAND "${NOMAD_CLI}" package "${PROJECT}" --force)
file(GLOB ARCHIVES "${PROJECT}/dist/*.zip")
list(LENGTH ARCHIVES COUNT)
if(NOT COUNT EQUAL 1)
    message(FATAL_ERROR "Expected one collections application package: ${ARCHIVES}")
endif()
list(GET ARCHIVES 0 ARCHIVE)
set(COLLECTIONS_EXTRACTED "${NOMAD_TEST_ROOT}/collections-extracted")
file(ARCHIVE_EXTRACT INPUT "${ARCHIVE}" DESTINATION "${COLLECTIONS_EXTRACTED}")
if(NOT EXISTS "${COLLECTIONS_EXTRACTED}/modules/collections/${NOMAD_COLLECTIONS_LIBRARY}")
    message(FATAL_ERROR "Collections application package is missing the collections module")
endif()
nomadRunTestCommand("Reject running packaged API-only collections modules"
    COMMAND "${COLLECTIONS_EXTRACTED}/${EXECUTABLE_NAME}${NOMAD_RUNTIME_SUFFIX}"
    WORKING_DIRECTORY "${COLLECTIONS_EXTRACTED}" EXPECT_FAILURE)

string(REPLACE "modules = [\"system\", \"collections\"]"
    "modules = [\"game\", \"os\"]" CONFIGURATION "${CONFIGURATION}")
set(ENV{SDL_VIDEODRIVER} "dummy")
set(ENV{SDL_AUDIODRIVER} "dummy")
file(WRITE "${PROJECT}/nomad.toml" "${CONFIGURATION}")
file(MAKE_DIRECTORY "${PROJECT}/tests")
file(WRITE "${PROJECT}/res/scripts/main.nomad"
    "fun applicationAnswer\nreturn 42\nend\nprint \"APPLICATION_ENTRY_MUST_NOT_RUN\"\nsystem.exit\n")
file(WRITE "${PROJECT}/tests/checks.nomad" [=[
it "uses application and game APIs without launching the application" fun
    expect (applicationAnswer) == 42
    point = new PointF 2.0 3.0
    expect point.x == 2.0
end
]=])
nomadRunTestCommand("Run selected application tests without the game entry or loop"
    COMMAND "${NOMAD_CLI}" test "${PROJECT}"
    OUTPUT_VARIABLE TEST_OUTPUT OUTPUT_MATCH "Tests: 1; passed: 1; failed: 0; expectations: 2; failed expectations: 0")
if(TEST_OUTPUT MATCHES "APPLICATION_ENTRY_MUST_NOT_RUN")
    message(FATAL_ERROR "Test mode executed the application entry")
endif()
nomadRunTestCommand("Select tests directly through the regular runtime"
    COMMAND "${RUNTIME}" --test --project-path "${PROJECT}/nomad.toml"
    OUTPUT_MATCH "PASS uses application and game APIs")
file(WRITE "${PROJECT}/tests/checks.nomad"
    "it \"continues after expectations fail\" fun\nexpect false \"failure\"\nprint \"AFTER_TEST_FAILURE\"\nend\n")
nomadRunTestCommand("Test command preserves nonfatal failures and nonzero process status"
    EXPECT_FAILURE COMMAND "${NOMAD_CLI}" test "${PROJECT}" --no-assertions
    OUTPUT_MATCH "AFTER_TEST_FAILURE")
file(REMOVE "${PROJECT}/tests/checks.nomad")
file(WRITE "${PROJECT}/res/scripts/main.nomad" [=[
class CollisionProcessState
    count = 0
end
fun isDynamic type:body
    return type == body.dynamic
end
fun retainedPhysicsBody
    ownWorld = new PhysicsWorld 0.0 0.0
    return new PhysicsBody ownWorld body.kinematic
end
assert (math.hypotenuse 3.0 4.0) == 5.0
assert (math.absolute (-7)) == 7
assert (math.clamp 8 1 4) == 4
assert (math.absolute ((math.atan2 1.0 0.0) - math.PI / 2.0)) < 0.000001
assert (math.logarithm10 100.0) == 2.0
assert (isDynamic body.dynamic)
assert (isDynamic body.static) == false
assert (isDynamic body.kinematic) == false
open hub physicsFixture
    world = new PhysicsWorld 0.0 0.0
    resource = new PhysicsBody physicsFixture.world body.dynamic
end
world = physicsFixture.world
alias = world
resource = physicsFixture.resource
resourceAlias = resource
assert world.valid
assert resource.valid
resourceShape = resource.addCircle (new PointF) 1.0 1 3 false
resource.setContactEvents resourceShape true
resource.setContactEvents resourceShape false
resource.addRectangle (new RectangleF 0.0 0.0 2.0 2.0) 2 3 true
resource.setTransform 3.0 4.0 0.25
initialAngle = resource.angle
assert initialAngle > 0.24
assert initialAngle < 0.26
resource.setVelocity 2.0 0.0
world.step 0.5
assert resource.x > 3.99
assert resource.x < 4.01
assert resource.y > 3.99
assert resource.y < 4.01
assert resource.angle > initialAngle - 0.0001
assert resource.angle < initialAngle + 0.0001
world.step 0.0
resource.destroy
assert resourceAlias.valid == false
resourceAlias.destroy
retained = retainedPhysicsBody
assert retained.valid
retained.destroy
remaining = new PhysicsBody world body.static
sensor = new PhysicsBody world body.kinematic
visitor = new PhysicsBody world body.dynamic
sensorShape = sensor.addCircle (new PointF) 2.0 1 2 true
visitorShape = visitor.addCircle (new PointF) 1.0 2 1 false
notifications = new CollisionProcessState
world.step (1.0 / 60.0)
world.forEachCollision fun collision
    assert collision.kind == PhysicsCollisionKind.SensorBegin
    assert collision.firstShape == sensorShape
    assert collision.secondShape == visitorShape
    notifications.count = notifications.count + 1
end
assert notifications.count == 1
world.destroy
assert alias.valid == false
assert remaining.valid == false
remaining.destroy
alias.destroy
print "PHYSICS_WORLD_COMPLETE"
system.exit
]=])
nomadRunTestCommand("Check native physics world declarations"
    COMMAND "${NOMAD_CLI}" check "${PROJECT}")
nomadRunTestCommand("Construct physics worlds before entry and share resource lifetimes"
    COMMAND "${NOMAD_CLI}" run "${PROJECT}" OUTPUT_MATCH "PHYSICS_WORLD_COMPLETE")
file(WRITE "${PROJECT}/res/scripts/main.nomad"
    "world = new PhysicsWorld 0.0 0.0\nworld.destroy\nworld.step 0.0\n")
nomadRunTestCommand("Reject stepping a destroyed physics world"
    COMMAND "${NOMAD_CLI}" run "${PROJECT}" EXPECT_FAILURE
    OUTPUT_VARIABLE PHYSICS_OUTPUT ERROR_VARIABLE PHYSICS_ERROR)
if(NOT "${PHYSICS_OUTPUT}${PHYSICS_ERROR}" MATCHES "PhysicsWorld has been destroyed")
    message(FATAL_ERROR "Expected a destroyed-world diagnostic: ${PHYSICS_OUTPUT}${PHYSICS_ERROR}")
endif()
file(WRITE "${PROJECT}/res/scripts/main.nomad"
    "world = new PhysicsWorld 0.0 0.0\n"
    "resource = new PhysicsBody world body.dynamic\n"
    "world.destroy\nresource.setVelocity 0.0 0.0\n")
nomadRunTestCommand("Reject using a physics body after its world is destroyed"
    COMMAND "${NOMAD_CLI}" run "${PROJECT}" EXPECT_FAILURE
    OUTPUT_VARIABLE PHYSICS_OUTPUT ERROR_VARIABLE PHYSICS_ERROR)
if(NOT "${PHYSICS_OUTPUT}${PHYSICS_ERROR}" MATCHES "PhysicsBody has been destroyed")
    message(FATAL_ERROR "Expected a destroyed-body diagnostic: ${PHYSICS_OUTPUT}${PHYSICS_ERROR}")
endif()
file(WRITE "${PROJECT}/res/scripts/main.nomad" [=[
delegate Query value:int return int
hub metadataProbe
    calls = 0
end
fun increment value:int
    metadataProbe.calls = metadataProbe.calls + 1
    return value + 1
end
fun selectSignature signature:delegate<Query>
    return signature
end
fun eraseSignature signature:delegate
    return signature
end
signature = eraseSignature (selectSignature Query)
assert Query.name == "Query"
assert signature.name == "Query"
assert signature.parameterCount == 1
assert signature.returnTypeName == "int"
assert metadataProbe.calls == 0
assert (Query.invoke 41 increment) == 42
assert metadataProbe.calls == 1
class DiscoveryValue
    number = 0
    init number:int
        this.number = number
    end
end
delegate DiscoveryQuery value:DiscoveryValue return int
fun firstDiscovery value:DiscoveryValue
    metadataProbe.calls = metadataProbe.calls + 1
    return value.number + 1
end
hub discovery
    fun second value:DiscoveryValue
        metadataProbe.calls = metadataProbe.calls + 1
        return value.number + 2
    end
end
callbacks = system.getFunctions DiscoveryQuery
assert callbacks.count == 2
assert metadataProbe.calls == 1
total = 0
for callback in callbacks
    assert callback.module == ""
    assert callback.fileName == "main.nomad"
    assert callback.sourcePath == "main.nomad"
    assert callback.isScriptEntry == false
    total = total + (DiscoveryQuery.invoke (new DiscoveryValue 7) callback)
end
assert total == 17
assert metadataProbe.calls == 3
fun sumArray values:int[*]
    total = 0
    for value in values
        total = total + value
    end
    return total
end
values = new int[3]
values[1] = 42
assert (sumArray values) == 42
grid = new string[2 3]
grid[1 2] = "array"
assert grid[1 2] == "array"
assert grid.count == 6
dimensions = grid.shape
assert dimensions.count == 2
assert dimensions[0] == 2
assert dimensions[1] == 3
dimensions[0] = 0
assert grid.shape[0] == 2
empty = new int[2 0 3]
assert empty.count == 0
emptySnapshot = empty.toReadOnly
assert emptySnapshot.shape[0] == 2
assert emptySnapshot.shape[1] == 0
assert emptySnapshot.shape[2] == 3
fun callerLocation file:filename line:linenumber
    assert file == "main.nomad"
    assert line > 0
    return file.length + line
end
assert (callerLocation) > 10
print "DELEGATE_SIGNATURE_COMPLETE"
system.exit
]=])
nomadRunTestCommand("Inspect signatures without invoking callbacks on the regular runtime"
    COMMAND "${NOMAD_CLI}" run "${PROJECT}" OUTPUT_MATCH "DELEGATE_SIGNATURE_COMPLETE")
file(WRITE "${PROJECT}/res/scripts/main.nomad" [=[
fun initializeEntity entity:game.Entity
    assert this.animation.name == ""
    assert this.animation.variant == "idle"
    assert this.animation.direction == "south"
    assert this.animation.speed == 1
    assert this.animation.repeat
    assert this.animation.reverse == false
    assert this.name == "initializeEntity"
    assert this.mask == 0
    assert this.collisionMask == 0
    assert this.sensorMask == 0
    assert this.body.shape == 1
    assert this.body.width == 0.0
    assert this.body.height == 0.0
    assert this.radius == 0.0
    assert this.sprite.x == 0.0
    assert this.sprite.y == 0.0
    assert this.visible
    assert this.opacity == 1.0
    assert this.z == 0.0
    assert this.paused == false
    assert this.speed == 0.0
    assert this.x == 1.0
    assert this.y == 2.0
    assert this.width == 0.0
    assert this.height == 0.0
    this.name = "runtime-source-name"
    select.byName "runtime-source-name"
    assert select.count == 1
    assert other.name == "runtime-source-name"
    this.animation.name = "runtime-animation"
    this.animation.variant = "walk"
    this.animation.direction = "north"
    assert other.animation.name == "runtime-animation"
    assert other.animation.variant == "walk"
    assert other.animation.direction == "north"
    this.animation.speed = -2
    this.animation.repeat = false
    this.animation.reverse = true
    assert other.animation.speed == -2
    assert other.animation.repeat == false
    assert other.animation.reverse
    this.mask = 1
    this.collisionMask = 2
    this.sensorMask = 4
    assert other.mask == 1
    assert other.collisionMask == 2
    assert other.sensorMask == 4
    this.body.circle body.dynamic 3.0
    assert this.body.shape == 3
    assert this.radius == 3.0
    this.body.rectangle body.kinematic 4.0 5.0
    assert this.body.shape == 2
    assert this.body.width == 4.0
    assert this.body.height == 5.0
    assert this.radius == 3.0
    this.body.none
    assert this.body.shape == 1
    this.setSpriteAnchor 12.0 8.0
    assert other.sprite.x == 12.0
    assert other.sprite.y == 8.0
    assert this.x == 1.0
    assert this.y == 2.0
    this.visible = false
    this.opacity = 0.25
    this.z = 3.5
    this.x = 7.0
    this.y = -9.0
    this.width = -3.0
    this.height = 0.0
    assert this.visible == false
    assert this.opacity == 0.25
    assert this.z == 3.5
    assert this.x == 7.0
    assert this.y == -9.0
    assert this.width == -3.0
    assert this.height == 0.0
    this.paused = true
    this.speed = -2.5
    assert this.paused
    assert this.speed == -2.5
    this.paused = false
    this.velocity.set 3.0 (-4.0)
    assert this.velocity.x == 3.0
    assert this.velocity.y == -4.0
    this.velocity.x = 5.0
    assert this.velocity.x == 5.0
    this.velocity.clear
    assert this.velocity.x == 0.0
    assert this.velocity.y == 0.0
    print "ENTITY_SOURCE_STATE_COMPLETE"
    system.exit
end
fun initializeScene
    current = game.scene
    current.createEntityByName "initializeEntity" 1.0 2.0 0
end
game.createScene initializeScene
]=])
nomadRunTestCommand("Construct source Entity state before queued initialization"
    COMMAND "${NOMAD_CLI}" run "${PROJECT}" OUTPUT_MATCH "ENTITY_SOURCE_STATE_COMPLETE")
file(WRITE "${PROJECT}/res/scripts/main.nomad" [=[
fun steeringArrival
    assert this.x == 4.0
    assert this.y == 6.0
    assert this.velocity.x == 0.0
    assert this.velocity.y == 0.0
    print "ENTITY_SOURCE_STEERING_COMPLETE"
    system.exit
end
fun initializeMovingEntity entity:game.Entity
    this.moveToThen 4.0 6.0 150.0 steeringArrival
end
fun initializeMovingScene
    current = game.scene
    current.createEntityByName "initializeMovingEntity" 1.0 2.0 0
end
game.createScene initializeMovingScene
]=])
nomadRunTestCommand("Steer through source Entity code and invoke the native arrival callback"
    COMMAND "${NOMAD_CLI}" run "${PROJECT}" OUTPUT_MATCH "ENTITY_SOURCE_STEERING_COMPLETE")
file(WRITE "${PROJECT}/res/scripts/main.nomad"
    "assert os.argv.count == 0\nprint \"OS_EMPTY_ARGUMENTS_COMPLETE\"\nsystem.exit\n")
nomadRunTestCommand("Run OS application without separator"
    COMMAND "${NOMAD_CLI}" run "${PROJECT}" OUTPUT_MATCH "OS_EMPTY_ARGUMENTS_COMPLETE")
nomadRunTestCommand("Run OS application with empty argument list"
    COMMAND "${NOMAD_CLI}" run "${PROJECT}" -- OUTPUT_MATCH "OS_EMPTY_ARGUMENTS_COMPLETE")
file(WRITE "${PROJECT}/res/scripts/main.nomad" [=[
assert os.argv.count == 6
assert os.argv[0] == "Player 日本語"
assert os.argv[1] == "--help"
assert os.argv[2] == "--project-path"
assert os.argv[3] == "--debug"
assert os.argv[4] == "--no-debug"
assert os.argv[5] == "--"
assert os.currentDirectory.length > 0
assert os.executablePath.length > 0
assert os.tempDirectory.length > 0
assert os.env.contains "NOMAD_OS_LOCAL"
assert os.env["NOMAD_OS_LOCAL"] == "snapshot"
print "OS_MODULE_COMPLETE"
system.exit
]=])
set(APPLICATION_ARGUMENTS "Player 日本語" --help --project-path --debug --no-debug --)
set(ENV{NOMAD_OS_LOCAL} "snapshot")
nomadRunTestCommand("Check OS application without capturing host information"
    COMMAND "${NOMAD_CLI}" check "${PROJECT}")
nomadRunTestCommand("Forward application arguments through project manager"
    COMMAND "${NOMAD_CLI}" run "${PROJECT}" --debug -- ${APPLICATION_ARGUMENTS}
    OUTPUT_MATCH "OS_MODULE_COMPLETE")
nomadRunTestCommand("Direct runtime arguments stop at separator"
    COMMAND "${RUNTIME}" --project-path "${PROJECT}" -- ${APPLICATION_ARGUMENTS}
    WORKING_DIRECTORY "${NOMAD_TEST_ROOT}" OUTPUT_MATCH "OS_MODULE_COMPLETE")
nomadRunTestCommand("Package OS application" TIMEOUT 120
    COMMAND "${NOMAD_CLI}" package "${PROJECT}" --force --assertions)
file(GLOB ARCHIVES "${PROJECT}/dist/*.zip")
list(GET ARCHIVES 0 ARCHIVE)
set(OS_EXTRACTED "${NOMAD_TEST_ROOT}/os-extracted")
file(ARCHIVE_EXTRACT INPUT "${ARCHIVE}" DESTINATION "${OS_EXTRACTED}")
if(NOT EXISTS "${OS_EXTRACTED}/modules/os/${NOMAD_OS_LIBRARY}" OR
    NOT EXISTS "${OS_EXTRACTED}/modules/collections/${NOMAD_COLLECTIONS_LIBRARY}" OR
    NOT EXISTS "${OS_EXTRACTED}/modules/game/${NOMAD_GAME_LIBRARY}")
    message(FATAL_ERROR "OS package did not include exactly its required Nomad modules")
endif()
file(READ "${OS_EXTRACTED}/nomad.toml" RELEASE)
if(NOT RELEASE MATCHES "[\"']os[\"']" OR NOT RELEASE MATCHES "[\"']collections[\"']")
    message(FATAL_ERROR "OS package configuration does not include resolved module dependencies")
endif()
nomadRunTestCommand("Packaged OS application receives application arguments"
    COMMAND "${OS_EXTRACTED}/${EXECUTABLE_NAME}${NOMAD_RUNTIME_SUFFIX}" -- ${APPLICATION_ARGUMENTS}
    WORKING_DIRECTORY "${OS_EXTRACTED}" OUTPUT_MATCH "OS_MODULE_COMPLETE")
foreach(ASSIGNMENT IN ITEMS "os.argv[0] = \"updated\"" "os.env[\"key\"] = \"updated\"")
    file(WRITE "${PROJECT}/res/scripts/main.nomad" "${ASSIGNMENT}\nsystem.exit\n")
    nomadRunTestCommand("Reject writing OS collection contents: ${ASSIGNMENT}"
        COMMAND "${NOMAD_CLI}" check "${PROJECT}" EXPECT_FAILURE ERROR_VARIABLE DIAGNOSTIC)
    if(NOT "${DIAGNOSTIC}" MATCHES "read-only")
        message(FATAL_ERROR "Expected read-only diagnostic for ${ASSIGNMENT}: ${DIAGNOSTIC}")
    endif()
endforeach()

set(LOG_PROJECT "${NOMAD_TEST_ROOT}/log application")
nomadRunTestCommand("Create log application" COMMAND "${NOMAD_CLI}" init "${LOG_PROJECT}")
file(READ "${LOG_PROJECT}/nomad.toml" LOG_CONFIGURATION)
string(REPLACE "modules = [\"game\"]" "modules = [\"log\"]"
    LOG_CONFIGURATION "${LOG_CONFIGURATION}")
string(REGEX MATCH "executable = \"([^\"]+)\"" LOG_EXECUTABLE_FIELD "${LOG_CONFIGURATION}")
if(NOT LOG_EXECUTABLE_FIELD)
    message(FATAL_ERROR "Generated log project has no executable name")
endif()
set(LOG_EXECUTABLE_NAME "${CMAKE_MATCH_1}")
string(APPEND LOG_CONFIGURATION
    "\n[log]\nlevel = 'debug'\ndelivery-mode = 'synchronous'\n"
    "[[log.sinks]]\ntype = 'file'\nlevel = 'debug'\ndirectory = 'runtime-logs'\n"
    "name = 'integration'\nrotate-at-startup = false\n")
file(WRITE "${LOG_PROJECT}/nomad.toml" "${LOG_CONFIGURATION}")
file(WRITE "${LOG_PROJECT}/res/scripts/main.nomad"
    "log.debug \"debug\"\nlog.info \"info\"\nlog.warning \"warning\"\n"
    "log.error \"error\"\nlog.critical \"critical\"\n")
nomadRunTestCommand("Check independent log module" COMMAND "${NOMAD_CLI}" check "${LOG_PROJECT}")
nomadRunTestCommand("Preview independent log package"
    COMMAND "${NOMAD_CLI}" package "${LOG_PROJECT}" --dry-run)
nomadRunTestCommand("Package independent log module" TIMEOUT 120 COMMAND "${NOMAD_CLI}" package "${LOG_PROJECT}")
if(EXISTS "${LOG_PROJECT}/runtime-logs")
    message(FATAL_ERROR "Log checking or packaging activated file sinks")
endif()
file(GLOB LOG_ARCHIVES "${LOG_PROJECT}/dist/*.zip")
list(LENGTH LOG_ARCHIVES LOG_ARCHIVE_COUNT)
if(NOT LOG_ARCHIVE_COUNT EQUAL 1)
    message(FATAL_ERROR "Expected one log application package: ${LOG_ARCHIVES}")
endif()
list(GET LOG_ARCHIVES 0 LOG_ARCHIVE)
set(LOG_EXTRACTED "${NOMAD_TEST_ROOT}/log-extracted")
file(ARCHIVE_EXTRACT INPUT "${LOG_ARCHIVE}" DESTINATION "${LOG_EXTRACTED}")
if(NOT EXISTS "${LOG_EXTRACTED}/modules/log/${NOMAD_LOG_LIBRARY}"
    OR EXISTS "${LOG_EXTRACTED}/modules/system"
    OR EXISTS "${LOG_EXTRACTED}/modules/game"
    OR EXISTS "${LOG_EXTRACTED}/modules/os"
    OR EXISTS "${LOG_EXTRACTED}/modules/collections")
    message(FATAL_ERROR "Log-only package did not include exactly its required Nomad modules")
endif()
string(REPLACE "modules = [\"log\"]" "modules = [\"game\", \"log\"]"
    LOG_CONFIGURATION "${LOG_CONFIGURATION}")
file(WRITE "${LOG_PROJECT}/nomad.toml" "${LOG_CONFIGURATION}")
file(APPEND "${LOG_PROJECT}/res/scripts/main.nomad" "print \"LOG_MODULE_COMPLETE\"\nsystem.exit\n")
nomadRunTestCommand("Run game with explicit log module"
    COMMAND "${NOMAD_CLI}" run "${LOG_PROJECT}"
    WORKING_DIRECTORY "${NOMAD_TEST_ROOT}" OUTPUT_MATCH "LOG_MODULE_COMPLETE")
file(READ "${LOG_PROJECT}/runtime-logs/integration.log" LOG_OUTPUT)
if(NOT LOG_OUTPUT MATCHES "\\[DEBUG\\] debug" OR NOT LOG_OUTPUT MATCHES "\\[CRITICAL\\] critical")
    message(FATAL_ERROR "Development launch did not write configured log output: ${LOG_OUTPUT}")
endif()
nomadRunTestCommand("Package game with configured logging" TIMEOUT 120
    COMMAND "${NOMAD_CLI}" package "${LOG_PROJECT}" --force)
set(LOG_GAME_EXTRACTED "${NOMAD_TEST_ROOT}/log-game-extracted")
file(ARCHIVE_EXTRACT INPUT "${LOG_ARCHIVE}" DESTINATION "${LOG_GAME_EXTRACTED}")
if(EXISTS "${LOG_GAME_EXTRACTED}/runtime-logs")
    message(FATAL_ERROR "Generated development logs were included in the package")
endif()
nomadRunTestCommand("Run packaged game with configured logging from another directory"
    COMMAND "${LOG_GAME_EXTRACTED}/${LOG_EXECUTABLE_NAME}${NOMAD_RUNTIME_SUFFIX}"
    --project-path "${LOG_GAME_EXTRACTED}"
    WORKING_DIRECTORY "${NOMAD_TEST_ROOT}" OUTPUT_MATCH "LOG_MODULE_COMPLETE")
file(READ "${LOG_GAME_EXTRACTED}/runtime-logs/integration.log" LOG_RELEASE_OUTPUT)
if(NOT LOG_RELEASE_OUTPUT MATCHES "\\[DEBUG\\] debug"
    OR NOT LOG_RELEASE_OUTPUT MATCHES "\\[CRITICAL\\] critical")
    message(FATAL_ERROR "Packaged launch did not write configured log output: ${LOG_RELEASE_OUTPUT}")
endif()
if(EXISTS "${NOMAD_TEST_ROOT}/runtime-logs")
    message(FATAL_ERROR "Configured log paths were resolved relative to the working directory")
endif()

set(SCRIPT_SDK "${NOMAD_TEST_ROOT}/script-sdk")
set(SCRIPT_PROJECT "${NOMAD_TEST_ROOT}/module script application")
file(MAKE_DIRECTORY "${SCRIPT_SDK}/modules")
set(NOMAD_RUNTIME_DESTINATION "${SCRIPT_SDK}")
foreach(PROGRAM IN ITEMS "${NOMAD_CLI}" "${RUNTIME}" "${SDK_DIRECTORY}/nomadc${NOMAD_RUNTIME_SUFFIX}")
    set(NOMAD_RUNTIME "${PROGRAM}")
    unset(NOMAD_RUNTIME_DEPENDENCIES)
    if(WIN32)
        set(NOMAD_RUNTIME_DEPENDENCIES "${NOMAD_SCRIPT_SDK_RUNTIME_DEPENDENCIES}")
    endif()
    include("${CMAKE_CURRENT_LIST_DIR}/../cmake/BundleRuntimeDependencies.cmake")
endforeach()
file(COPY "${SDK_DIRECTORY}/templates" "${SDK_DIRECTORY}/runtime" DESTINATION "${SCRIPT_SDK}")
file(COPY "${SDK_DIRECTORY}/modules/system" DESTINATION "${SCRIPT_SDK}/modules")
file(MAKE_DIRECTORY "${SCRIPT_SDK}/modules/fixture")
file(COPY "${NOMAD_FIXTURE_LIBRARY}" DESTINATION "${SCRIPT_SDK}/modules/fixture")
get_filename_component(FIXTURE_LIBRARY_NAME "${NOMAD_FIXTURE_LIBRARY}" NAME)
file(WRITE "${SCRIPT_SDK}/modules/fixture/module.toml"
    "schema = 1\n[module]\nname = 'fixture'\n[nomad]\nmodules = ['system']\n")
file(WRITE "${SCRIPT_SDK}/modules/fixture/runtime.json"
    "{\"schema\":1,\"files\":[{\"path\":\"${FIXTURE_LIBRARY_NAME}\",\"role\":\"library\"}]}")
file(MAKE_DIRECTORY "${SCRIPT_SDK}/modules/system/scripts" "${SCRIPT_SDK}/modules/fixture/scripts")
file(WRITE "${SCRIPT_SDK}/modules/system/scripts/main.nomad"
    "fun dependencyAnswer\nreturn 40\nend\nassert false\n")
file(WRITE "${SCRIPT_SDK}/modules/fixture/scripts/main.nomad" [=[
open hub packaged
class Configuration
answer = moduleDefault
end
end
fun moduleDefault
print "MODULE_DEFAULT_INITIALIZED"
return dependencyAnswer
end
fun moduleAnswer
return 42
end
print "MODULE_FILE_BODY_EXECUTED"
assert false
]=])
nomadRunTestCommand("Initialize module-script application"
    COMMAND "${SCRIPT_SDK}/nomad${NOMAD_RUNTIME_SUFFIX}" init "${SCRIPT_PROJECT}")
file(READ "${SCRIPT_PROJECT}/nomad.toml" SCRIPT_CONFIGURATION)
string(REGEX MATCH "executable = \"([^\"]+)\"" SCRIPT_EXECUTABLE_FIELD "${SCRIPT_CONFIGURATION}")
if(NOT SCRIPT_EXECUTABLE_FIELD)
    message(FATAL_ERROR "Generated module-script project has no executable name")
endif()
set(SCRIPT_EXECUTABLE "${CMAKE_MATCH_1}${NOMAD_RUNTIME_SUFFIX}")
string(REPLACE "modules = [\"game\"]" "modules = [\"fixture\"]"
    SCRIPT_CONFIGURATION "${SCRIPT_CONFIGURATION}")
file(WRITE "${SCRIPT_PROJECT}/nomad.toml" "${SCRIPT_CONFIGURATION}\n[fixture]\nentry = 'main'\n")
file(WRITE "${SCRIPT_PROJECT}/res/scripts/main.nomad" [=[
settings = new packaged.Configuration
assert settings.answer == 40
answer = moduleAnswer
nativeValue = toInt "2"
assert answer == settings.answer + nativeValue
assert fixture.argumentCount == 2
name = fixture.projectName
assert name.length > 0
print "MODULE_SCRIPTS_COMPLETE"
system.exit
]=])
set(ASSERTION_PROJECT "${NOMAD_TEST_ROOT}/assertion application")
file(MAKE_DIRECTORY "${ASSERTION_PROJECT}/res/scripts")
set(ASSERTION_CONFIGURATION "${SCRIPT_CONFIGURATION}\n[fixture]\nentry = 'main'\n")
set(ASSERTION_SOURCE "assert false\nprint \"ASSERTION_OMITTED\"\nsystem.exit\n")
file(WRITE "${ASSERTION_PROJECT}/nomad.toml" "${ASSERTION_CONFIGURATION}")
file(WRITE "${ASSERTION_PROJECT}/res/scripts/main.nomad" "${ASSERTION_SOURCE}")
set(ASSERTION_CLI "${SCRIPT_SDK}/nomad${NOMAD_RUNTIME_SUFFIX}")
set(ASSERTION_RUNTIME "${SCRIPT_SDK}/nomad-runtime${NOMAD_RUNTIME_SUFFIX}")
file(WRITE "${ASSERTION_PROJECT}/res/scripts/main.nomad"
    "if fixture.argumentCount == 9\nprint \"RUNTIME_ARGUMENTS_PRESERVED\"\nend\nsystem.exit\n")
nomadRunTestCommand("Runtime preserves host, module, and application argument tokens"
    COMMAND "${ASSERTION_RUNTIME}" --module-option "module value"
        "--project-path=${ASSERTION_PROJECT}" --no-assertions "loose value"
        -- --help --project-path elsewhere
    OUTPUT_MATCH "RUNTIME_ARGUMENTS_PRESERVED")
file(WRITE "${ASSERTION_PROJECT}/res/scripts/main.nomad" "${ASSERTION_SOURCE}")
function(nomadExpectAssertionFailure DESCRIPTION)
    nomadRunTestCommand("${DESCRIPTION}" ${ARGN} EXPECT_FAILURE
        OUTPUT_VARIABLE ASSERTION_OUTPUT ERROR_VARIABLE ASSERTION_ERROR)
    if(NOT "${ASSERTION_OUTPUT}${ASSERTION_ERROR}" MATCHES "Assertion failed")
        message(FATAL_ERROR "${DESCRIPTION} did not fail an assertion: ${ASSERTION_OUTPUT}${ASSERTION_ERROR}")
    endif()
endfunction()
nomadExpectAssertionFailure("Development runs include assertions by default"
    COMMAND "${ASSERTION_CLI}" run "${ASSERTION_PROJECT}")
nomadRunTestCommand("Run forwards disabled assertions"
    COMMAND "${ASSERTION_CLI}" run "${ASSERTION_PROJECT}" --no-assertions
    OUTPUT_MATCH "ASSERTION_OMITTED")
nomadRunTestCommand("Runtime accepts disabled assertions"
    COMMAND "${ASSERTION_RUNTIME}" --project-path "${ASSERTION_PROJECT}" --no-assertions
    OUTPUT_MATCH "ASSERTION_OMITTED")
nomadRunTestCommand("Check forwards assertion options"
    COMMAND "${ASSERTION_CLI}" check "${ASSERTION_PROJECT}" --no-assertions)
nomadRunTestCommand("Reject conflicting run assertion flags" EXPECT_FAILURE
    COMMAND "${ASSERTION_CLI}" run "${ASSERTION_PROJECT}" --assertions --no-assertions)
nomadRunTestCommand("Reject conflicting runtime assertion flags" EXPECT_FAILURE
    COMMAND "${ASSERTION_RUNTIME}" --project-path "${ASSERTION_PROJECT}" --assertions --no-assertions)
file(WRITE "${ASSERTION_PROJECT}/nomad.toml" "${ASSERTION_CONFIGURATION}\n[compiler]\nassertions = false\n")
nomadRunTestCommand("TOML disables assertions during development"
    COMMAND "${ASSERTION_CLI}" run "${ASSERTION_PROJECT}" OUTPUT_MATCH "ASSERTION_OMITTED")
nomadExpectAssertionFailure("Run assertion option overrides TOML"
    COMMAND "${ASSERTION_CLI}" run "${ASSERTION_PROJECT}" --assertions)
nomadRunTestCommand("Assertion-looking application arguments remain opaque"
    COMMAND "${ASSERTION_CLI}" run "${ASSERTION_PROJECT}" -- --assertions --no-assertions
    OUTPUT_MATCH "ASSERTION_OMITTED")
file(WRITE "${ASSERTION_PROJECT}/nomad.toml" "${ASSERTION_CONFIGURATION}")
nomadRunTestCommand("Package with default assertion settings" TIMEOUT 120
    COMMAND "${ASSERTION_CLI}" package "${ASSERTION_PROJECT}")
file(GLOB ASSERTION_ARCHIVES "${ASSERTION_PROJECT}/dist/*.zip")
list(GET ASSERTION_ARCHIVES 0 ASSERTION_ARCHIVE)
set(ASSERTION_EXTRACTED "${NOMAD_TEST_ROOT}/assertion-extracted")
file(ARCHIVE_EXTRACT INPUT "${ASSERTION_ARCHIVE}" DESTINATION "${ASSERTION_EXTRACTED}")
nomadRunTestCommand("Packaged assertions default to disabled"
    COMMAND "${ASSERTION_EXTRACTED}/${SCRIPT_EXECUTABLE}"
    WORKING_DIRECTORY "${ASSERTION_EXTRACTED}" OUTPUT_MATCH "ASSERTION_OMITTED")
nomadExpectAssertionFailure("Packaged assertion override enables checks"
    COMMAND "${ASSERTION_EXTRACTED}/${SCRIPT_EXECUTABLE}" --assertions
    WORKING_DIRECTORY "${ASSERTION_EXTRACTED}")
file(SHA256 "${ASSERTION_PROJECT}/res/scripts/main.nomad" ASSERTION_SOURCE_HASH)
file(SHA256 "${ASSERTION_EXTRACTED}/res/scripts/main.nomad" ASSERTION_PACKAGED_HASH)
file(SHA256 "${SCRIPT_SDK}/modules/system/scripts/math.nomad" ASSERTION_MATH_HASH)
file(SHA256 "${ASSERTION_EXTRACTED}/modules/system/scripts/math.nomad" ASSERTION_PACKAGED_MATH_HASH)
if(NOT ASSERTION_SOURCE_HASH STREQUAL ASSERTION_PACKAGED_HASH
    OR NOT ASSERTION_MATH_HASH STREQUAL ASSERTION_PACKAGED_MATH_HASH)
    message(FATAL_ERROR "Packaging changed application or module source text")
endif()
file(WRITE "${ASSERTION_PROJECT}/nomad.toml" "${ASSERTION_CONFIGURATION}\n[compiler]\nassertions = false\n")
nomadRunTestCommand("Package assertion override enables checks" TIMEOUT 120
    COMMAND "${ASSERTION_CLI}" package "${ASSERTION_PROJECT}" --assertions --force)
set(ASSERTION_ENABLED_EXTRACTED "${NOMAD_TEST_ROOT}/assertion-enabled-extracted")
file(ARCHIVE_EXTRACT INPUT "${ASSERTION_ARCHIVE}" DESTINATION "${ASSERTION_ENABLED_EXTRACTED}")
nomadExpectAssertionFailure("Packaged assertion setting persists"
    COMMAND "${ASSERTION_ENABLED_EXTRACTED}/${SCRIPT_EXECUTABLE}"
    WORKING_DIRECTORY "${ASSERTION_ENABLED_EXTRACTED}")
nomadRunTestCommand("Packaged runtime option overrides enabled checks"
    COMMAND "${ASSERTION_ENABLED_EXTRACTED}/${SCRIPT_EXECUTABLE}" --no-assertions
    WORKING_DIRECTORY "${ASSERTION_ENABLED_EXTRACTED}" OUTPUT_MATCH "ASSERTION_OMITTED")

nomadRunTestCommand("Preview module-script package"
    COMMAND "${SCRIPT_SDK}/nomad${NOMAD_RUNTIME_SUFFIX}" package "${SCRIPT_PROJECT}" --dry-run --assertions
    OUTPUT_VARIABLE SCRIPT_PREVIEW)
if(EXISTS "${SCRIPT_PROJECT}/dist" OR SCRIPT_PREVIEW MATCHES "MODULE_DEFAULT_INITIALIZED|MODULE_FILE_BODY_EXECUTED")
    message(FATAL_ERROR "Module-script dry run wrote output or executed module code")
endif()
nomadRunTestCommand("Package module-script application" TIMEOUT 120
    COMMAND "${SCRIPT_SDK}/nomad${NOMAD_RUNTIME_SUFFIX}" package "${SCRIPT_PROJECT}" --assertions
    OUTPUT_VARIABLE SCRIPT_PACKAGE_OUTPUT)
if(SCRIPT_PACKAGE_OUTPUT MATCHES "MODULE_DEFAULT_INITIALIZED|MODULE_FILE_BODY_EXECUTED")
    message(FATAL_ERROR "Module packaging executed script code")
endif()
file(GLOB SCRIPT_ARCHIVES "${SCRIPT_PROJECT}/dist/*.zip")
list(LENGTH SCRIPT_ARCHIVES SCRIPT_ARCHIVE_COUNT)
if(NOT SCRIPT_ARCHIVE_COUNT EQUAL 1)
    message(FATAL_ERROR "Expected one module-script package: ${SCRIPT_ARCHIVES}")
endif()
list(GET SCRIPT_ARCHIVES 0 SCRIPT_ARCHIVE)
set(SCRIPT_EXTRACTED "${NOMAD_TEST_ROOT}/script-extracted")
file(ARCHIVE_EXTRACT INPUT "${SCRIPT_ARCHIVE}" DESTINATION "${SCRIPT_EXTRACTED}")
set(SCRIPT_RELOCATED "${NOMAD_TEST_ROOT}/relocated module application")
file(RENAME "${SCRIPT_EXTRACTED}" "${SCRIPT_RELOCATED}")
file(RENAME "${SCRIPT_SDK}" "${SCRIPT_SDK}.unavailable")
file(RENAME "${SCRIPT_PROJECT}" "${SCRIPT_PROJECT}.unavailable")
if(CMAKE_HOST_WIN32)
    set(ENV{PATH} "$ENV{SystemRoot}/System32;$ENV{SystemRoot}")
else()
    set(ENV{PATH} "/usr/bin:/bin")
endif()
unset(ENV{LD_LIBRARY_PATH})
unset(ENV{LD_PRELOAD})
unset(ENV{DYLD_LIBRARY_PATH})
unset(ENV{DYLD_FALLBACK_LIBRARY_PATH})
nomadRunTestCommand("Run relocated module-script application without its SDK or sources"
    COMMAND "${SCRIPT_RELOCATED}/${SCRIPT_EXECUTABLE}" --project-path "${SCRIPT_RELOCATED}"
    WORKING_DIRECTORY "${NOMAD_TEST_ROOT}" OUTPUT_MATCH "MODULE_SCRIPTS_COMPLETE"
    OUTPUT_VARIABLE SCRIPT_RUN_OUTPUT)
string(REGEX MATCHALL "MODULE_DEFAULT_INITIALIZED" SCRIPT_INITIALIZATIONS "${SCRIPT_RUN_OUTPUT}")
list(LENGTH SCRIPT_INITIALIZATIONS SCRIPT_INITIALIZATION_COUNT)
if(NOT SCRIPT_INITIALIZATION_COUNT EQUAL 1 OR SCRIPT_RUN_OUTPUT MATCHES "MODULE_FILE_BODY_EXECUTED")
    message(FATAL_ERROR "Relocated application did not preserve normal initialization: ${SCRIPT_RUN_OUTPUT}")
endif()
set(PACKAGED_FIXTURE "${SCRIPT_RELOCATED}/modules/fixture")
file(RENAME "${PACKAGED_FIXTURE}/module.toml" "${PACKAGED_FIXTURE}/module.toml.missing")
nomadRunTestCommand("Reject missing packaged manifest without SDK fallback" EXPECT_FAILURE
    COMMAND "${SCRIPT_RELOCATED}/${SCRIPT_EXECUTABLE}" --project-path "${SCRIPT_RELOCATED}"
    WORKING_DIRECTORY "${NOMAD_TEST_ROOT}" ERROR_VARIABLE SCRIPT_MISSING_MANIFEST)
if(NOT SCRIPT_MISSING_MANIFEST MATCHES "module.toml")
    message(FATAL_ERROR "Missing packaged manifest did not report its path: ${SCRIPT_MISSING_MANIFEST}")
endif()
file(RENAME "${PACKAGED_FIXTURE}/module.toml.missing" "${PACKAGED_FIXTURE}/module.toml")
file(RENAME "${PACKAGED_FIXTURE}/${FIXTURE_LIBRARY_NAME}" "${SCRIPT_RELOCATED}/${FIXTURE_LIBRARY_NAME}")
nomadRunTestCommand("Reject flat module library fallback" EXPECT_FAILURE
    COMMAND "${SCRIPT_RELOCATED}/${SCRIPT_EXECUTABLE}" --project-path "${SCRIPT_RELOCATED}"
    WORKING_DIRECTORY "${NOMAD_TEST_ROOT}" ERROR_VARIABLE SCRIPT_MISSING_LIBRARY)
if(NOT SCRIPT_MISSING_LIBRARY MATCHES "Failed to load module 'fixture'")
    message(FATAL_ERROR "Missing nested module library was not diagnosed: ${SCRIPT_MISSING_LIBRARY}")
endif()
file(REMOVE_RECURSE "${NOMAD_TEST_ROOT}")
