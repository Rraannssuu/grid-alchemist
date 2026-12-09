cmake_minimum_required(VERSION 3.16)
project(GridAlchemist LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_executable(GridAlchemist
    src/main.cpp
    src/db/DatabaseManager.cpp
    src/ui/CardAtlas.hpp
    src/ui/CardAtlas.cpp
    src/core/GameTypes.hpp
    src/core/Evaluator.hpp
    src/core/Evaluator.cpp
    src/core/GameSession.hpp
    src/core/GameSession.cpp
    src/core/Hash.hpp
    src/ui/UiHelpers.hpp
    src/ui/ShopScreen.hpp
    src/ui/ShopScreen.cpp
    src/ui/LeaderboardScreen.hpp
    src/ui/LeaderboardScreen.cpp
    src/ui/VfxManager.hpp
    src/ui/VfxManager.cpp
    src/ui/SoundEffects.hpp
    src/ui/SoundEffects.cpp
    src/ui/TutorialScreen.hpp
    src/ui/TutorialScreen.cpp
)

target_include_directories(GridAlchemist PRIVATE src)

if(UNIX)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(MARIADB REQUIRED IMPORTED_TARGET libmariadb)
    find_package(raylib REQUIRED)
    target_link_libraries(GridAlchemist PRIVATE raylib PkgConfig::MARIADB)
elseif(WIN32)
    find_package(raylib CONFIG REQUIRED)
    # On Windows, teammates using vcpkg or MariaDB Connector/C can point these paths
    target_link_libraries(GridAlchemist PRIVATE raylib libmariadb)
endif()

target_compile_options(GridAlchemist PRIVATE
    $<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic>
)

# Copy/link assets next to the executable on build
add_custom_command(TARGET GridAlchemist POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E create_symlink
        "${CMAKE_SOURCE_DIR}/assets"
        "$<TARGET_FILE_DIR:GridAlchemist>/assets"
)