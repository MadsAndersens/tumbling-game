cmake_minimum_required(VERSION 3.16)
project(tumbling_game VERSION 0.4.0 LANGUAGES CXX C)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# Physics engine (owned by the physics work in ../code) and the figure rig header (../figure).
set(TUMBLE_CODE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../code CACHE PATH "physics engine source")
set(TUMBLE_FIGURE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/../figure CACHE PATH "figure rig source")
file(GLOB TUMBLE_SRC ${TUMBLE_CODE_DIR}/src/*.cpp)
add_library(tumble_engine STATIC ${TUMBLE_SRC})
target_include_directories(tumble_engine PUBLIC ${TUMBLE_CODE_DIR}/include)

# GLFW: system package if present, otherwise fetched from GitHub.
option(TUMBLE_PACKAGED "build for a package: files next to the program, GLFW built in (see ../packaging)" OFF)
# Freestyle stays out of the downloads until the maintainer releases it: then make this default ON for them too.
set(TUMBLE_FREESTYLE_DEFAULT ON)
if(TUMBLE_PACKAGED)
  set(TUMBLE_FREESTYLE_DEFAULT OFF)
endif()
option(TUMBLE_FREESTYLE "Freestyle on the title screen" ${TUMBLE_FREESTYLE_DEFAULT})
if(NOT TUMBLE_PACKAGED)
  find_package(glfw3 3.3 QUIET)
endif()
if(NOT glfw3_FOUND)
  include(FetchContent)
  set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
  set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
  set(GLFW_BUILD_WAYLAND OFF CACHE BOOL "" FORCE)   # X11 only: no wayland-scanner needed
  FetchContent_Declare(glfw GIT_REPOSITORY https://github.com/glfw/glfw.git GIT_TAG 3.4)
  FetchContent_MakeAvailable(glfw)
endif()
find_package(OpenGL REQUIRED)
find_package(Threads REQUIRED)

add_executable(tumbling_game
  src/main.cpp src/gfx.cpp src/figure_mesh.cpp src/shoulder_fix.cpp src/wardrobe.cpp src/fur.cpp src/tumbler.cpp src/style.cpp src/scene.cpp src/post.cpp src/shaders.cpp src/hall.cpp src/equipment.cpp src/venues.cpp src/crowd.cpp src/game.cpp src/hud.cpp src/runup.cpp
  third_party/glad/src/gl.c src/third_party_impl.cpp src/audio.cpp src/impacts.cpp
  src/score.cpp src/frontend.cpp src/controls.cpp src/creator.cpp src/builder.cpp src/bench.cpp src/lessons.cpp src/compete.cpp src/replay.cpp src/save.cpp src/career.cpp src/platform.cpp src/board.cpp
  src/update.cpp third_party/monocypher/monocypher.c)
target_include_directories(tumbling_game PRIVATE src third_party third_party/glad/include ${TUMBLE_FIGURE_DIR}/include)
target_link_libraries(tumbling_game PRIVATE tumble_engine glfw OpenGL::GL Threads::Threads ${CMAKE_DL_LIBS})
if(TUMBLE_FREESTYLE)
  target_compile_definitions(tumbling_game PRIVATE TUMBLE_FREESTYLE=1)
endif()
# Free play (runtime choice of the next element) switches on by itself once the
# engine has PassController::chooseNext(SkillId) (physics work in progress).
include(CheckCXXSourceCompiles)
set(CMAKE_REQUIRED_INCLUDES ${TUMBLE_CODE_DIR}/include)
set(CMAKE_REQUIRED_FLAGS "-std=c++17")
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
check_cxx_source_compiles("#include \"tumble/skills.hpp\"
void f(tumble::PassController& pc) { pc.chooseNext(tumble::SkillId::BackTuck); }" TUMBLE_HAS_CHOOSE_NEXT)
check_cxx_source_compiles("#include \"tumble/skills.hpp\"
void f(tumble::PassController& pc) { pc.twistSnap = true; (void)pc.twistTarget(); }" TUMBLE_HAS_TWIST_SNAP)
check_cxx_source_compiles("#include \"tumble/skills.hpp\"
void f(tumble::PassController& pc) { pc.hold(tumble::Shape::Tight); (void)pc.air(); (void)tumble::SkillId::Salto; }" TUMBLE_HAS_FLY)
check_cxx_source_compiles("#include \"tumble/skills.hpp\"
void f(tumble::PassController& pc) { (void)pc.air().twistMost; (void)pc.air().name; (void)pc.pass(); (void)tumble::saltoName(tumble::SkillReport{}); }" TUMBLE_HAS_FLY_TWIST)
check_cxx_source_compiles("#include \"tumble/skills.hpp\"
void f(tumble::PassController& pc) { pc.aimAt(7, 0.0, 1.0); (void)pc.aimMiss(); }" TUMBLE_HAS_AIM)
foreach(sk DoubleLayout TripleBackTuck FullFullTuck Miller)
  check_cxx_source_compiles("#include \"tumble/skills.hpp\"
int f() { return int(tumble::SkillId::${sk}); }" TUMBLE_HAS_SKILL_${sk})
endforeach()
unset(CMAKE_TRY_COMPILE_TARGET_TYPE)
if(TUMBLE_HAS_FLY)
  target_compile_definitions(tumbling_game PRIVATE TUMBLE_HAS_FLY=1)
endif()
if(TUMBLE_HAS_AIM)
  target_compile_definitions(tumbling_game PRIVATE TUMBLE_HAS_AIM=1)
endif()
if(TUMBLE_HAS_FLY_TWIST)
  target_compile_definitions(tumbling_game PRIVATE TUMBLE_HAS_FLY_TWIST=1)
endif()
if(TUMBLE_HAS_TWIST_SNAP)
  target_compile_definitions(tumbling_game PRIVATE TUMBLE_HAS_TWIST_SNAP=1)
endif()
if(TUMBLE_HAS_SKILL_DoubleLayout)
  target_compile_definitions(tumbling_game PRIVATE TUMBLE_HAS_DOUBLE_LAYOUT=1)
endif()
if(TUMBLE_HAS_SKILL_TripleBackTuck)
  target_compile_definitions(tumbling_game PRIVATE TUMBLE_HAS_TRIPLE=1)
endif()
if(TUMBLE_HAS_SKILL_FullFullTuck)
  target_compile_definitions(tumbling_game PRIVATE TUMBLE_HAS_FULL_FULL=1)
endif()
if(TUMBLE_HAS_SKILL_Miller)
  target_compile_definitions(tumbling_game PRIVATE TUMBLE_HAS_MILLER=1)
endif()
if(TUMBLE_HAS_CHOOSE_NEXT)
  target_compile_definitions(tumbling_game PRIVATE TUMBLE_HAS_CHOOSE_NEXT=1)
endif()
# Updates (src/update.*): where the releases are, and for tests another key than src/update_key.inc.
set(TUMBLE_RELEASES_URL "https://github.com/MadsAndersens/tumbling-game/releases" CACHE STRING "page the game gets new versions from")
set(TUMBLE_UPDATE_KEY "" CACHE STRING "public key for updates, instead of the maintainer's")
if(TUMBLE_UPDATE_KEY)
  target_compile_definitions(tumbling_game PRIVATE TUMBLE_UPDATE_KEY="${TUMBLE_UPDATE_KEY}")
endif()
# The online scoreboard (src/board.*, ../scoreboard): the address of its service. Empty = the game has none.
set(TUMBLE_SCOREBOARD_URL "" CACHE STRING "address of the scoreboard's service")
target_compile_definitions(tumbling_game PRIVATE TUMBLE_SCOREBOARD_URL="${TUMBLE_SCOREBOARD_URL}")
if(WIN32)
  target_link_libraries(tumbling_game PRIVATE winhttp shell32)
endif()
target_compile_definitions(tumbling_game PRIVATE
  TUMBLE_VERSION="${PROJECT_VERSION}" TUMBLE_RELEASES_URL="${TUMBLE_RELEASES_URL}"
  TUMBLE_SOURCE_GAME_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
  TUMBLE_SOURCE_FIGURE_DIR="${TUMBLE_FIGURE_DIR}/out")
if(TUMBLE_PACKAGED)
  include(${CMAKE_CURRENT_SOURCE_DIR}/../packaging/package.cmake)
endif()

# Judging, saving and lessons without a window: ctest, or run build/score_test
enable_testing()
add_executable(score_test EXCLUDE_FROM_ALL tests/score_test.cpp src/score.cpp src/career.cpp src/tumbler.cpp src/save.cpp src/game.cpp src/runup.cpp)
target_include_directories(score_test PRIVATE third_party/glad/include src ${TUMBLE_FIGURE_DIR}/include)
target_link_libraries(score_test PRIVATE tumble_engine Threads::Threads)
get_target_property(TUMBLE_GAME_DEFS tumbling_game COMPILE_DEFINITIONS)
target_compile_definitions(score_test PRIVATE ${TUMBLE_GAME_DEFS})
add_test(NAME score COMMAND score_test)

# Judges the passes sent to the scoreboard (../scoreboard)
add_executable(score_check EXCLUDE_FROM_ALL tools/score_check.cpp src/score.cpp src/game.cpp src/runup.cpp)
target_include_directories(score_check PRIVATE third_party/glad/include src ${TUMBLE_FIGURE_DIR}/include)
target_link_libraries(score_check PRIVATE tumble_engine Threads::Threads)
target_compile_definitions(score_check PRIVATE ${TUMBLE_GAME_DEFS})

# The tumbler's own style on whole passes: ctest, or run build/style_test
add_executable(style_test EXCLUDE_FROM_ALL tests/style_test.cpp src/style.cpp src/tumbler.cpp src/save.cpp src/career.cpp src/score.cpp src/game.cpp src/runup.cpp)
target_include_directories(style_test PRIVATE third_party/glad/include src ${TUMBLE_FIGURE_DIR}/include)
target_link_libraries(style_test PRIVATE tumble_engine Threads::Threads)
target_compile_definitions(style_test PRIVATE ${TUMBLE_GAME_DEFS})
add_test(NAME style COMMAND style_test)

# Updates: ctest, or run build/update_test
add_executable(update_test EXCLUDE_FROM_ALL tests/update_test.cpp src/update.cpp src/platform.cpp src/save.cpp src/career.cpp src/score.cpp src/game.cpp src/runup.cpp third_party/monocypher/monocypher.c)
target_include_directories(update_test PRIVATE third_party third_party/glad/include src ${TUMBLE_FIGURE_DIR}/include)
target_link_libraries(update_test PRIVATE tumble_engine Threads::Threads)
target_compile_definitions(update_test PRIVATE ${TUMBLE_GAME_DEFS})
if(APPLE)
  target_link_libraries(update_test PRIVATE "-framework CoreFoundation")
elseif(WIN32)
  target_link_libraries(update_test PRIVATE winhttp shell32)
endif()
add_test(NAME update COMMAND update_test)

# Falls: ctest, or run build/crash_test (any argument: every fall on a line)
add_executable(crash_test EXCLUDE_FROM_ALL tests/crash_test.cpp src/game.cpp src/runup.cpp)
target_include_directories(crash_test PRIVATE third_party/glad/include src ${TUMBLE_FIGURE_DIR}/include)
target_link_libraries(crash_test PRIVATE tumble_engine Threads::Threads)
target_compile_definitions(crash_test PRIVATE ${TUMBLE_GAME_DEFS})
add_test(NAME crash COMMAND crash_test)

# The mouse in the freestyle builder: ctest, or run build/bench_test
add_executable(bench_test EXCLUDE_FROM_ALL tests/bench_test.cpp src/bench.cpp)
target_include_directories(bench_test PRIVATE third_party/glad/include src)
target_link_libraries(bench_test PRIVATE tumble_engine)
add_test(NAME bench COMMAND bench_test)

# Deleting in the menus: ctest, or run build/menu_test. All of the game but its window
get_target_property(TUMBLE_GAME_SOURCES tumbling_game SOURCES)
get_target_property(TUMBLE_GAME_LIBS tumbling_game LINK_LIBRARIES)
list(REMOVE_ITEM TUMBLE_GAME_SOURCES src/main.cpp)
add_executable(menu_test EXCLUDE_FROM_ALL tests/menu_test.cpp ${TUMBLE_GAME_SOURCES})
target_include_directories(menu_test PRIVATE src third_party third_party/glad/include ${TUMBLE_FIGURE_DIR}/include)
target_link_libraries(menu_test PRIVATE ${TUMBLE_GAME_LIBS})
target_compile_definitions(menu_test PRIVATE ${TUMBLE_GAME_DEFS})
add_test(NAME menu COMMAND menu_test)
