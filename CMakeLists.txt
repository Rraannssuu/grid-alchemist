cmake_minimum_required(VERSION 3.16)
project(GridAlchemist LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(USE_SQLITE "Use embedded SQLite instead of MariaDB" OFF)
if(ANDROID OR MINGW)
    set(USE_SQLITE ON CACHE BOOL "" FORCE)
endif()

set(COMMON_SOURCES
    src/main.cpp
    src/core/Evaluator.cpp
    src/core/GameSession.cpp
    src/ui/CardAtlas.cpp
    src/ui/ShopScreen.cpp
    src/ui/LeaderboardScreen.cpp
    src/ui/VfxManager.cpp
    src/ui/SoundEffects.cpp
    src/ui/TutorialScreen.cpp
)

if(USE_SQLITE)
    add_executable(GridAlchemist ${COMMON_SOURCES} src/db/DatabaseManager_sqlite.cpp)
    if(EXISTS "${CMAKE_SOURCE_DIR}/third_party/sqlite/sqlite3.c")
        target_sources(GridAlchemist PRIVATE third_party/sqlite/sqlite3.c)
        target_include_directories(GridAlchemist PRIVATE third_party/sqlite)
        set_source_files_properties(third_party/sqlite/sqlite3.c PROPERTIES COMPILE_FLAGS "-w")
    else()
        find_package(SQLite3 REQUIRED)
        target_link_libraries(GridAlchemist PRIVATE SQLite::SQLite3)
    endif()
else()
    add_executable(GridAlchemist ${COMMON_SOURCES} src/db/DatabaseManager.cpp)
endif()

target_include_directories(GridAlchemist PRIVATE src)

if(MINGW)
    set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    set(BUILD_GAMES OFF CACHE BOOL "" FORCE)
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
    add_subdirectory(third_party/raylib)
    target_link_libraries(GridAlchemist PRIVATE raylib)
    # Fully standalone .exe (no libgcc/libstdc++/winpthread DLLs needed; -mwindows hides console)
    target_link_options(GridAlchemist PRIVATE -static -static-libgcc -static-libstdc++ -mwindows)
elseif(UNIX AND NOT ANDROID)
    find_package(raylib REQUIRED)
    target_link_libraries(GridAlchemist PRIVATE raylib)
    if(NOT USE_SQLITE)
        find_package(PkgConfig REQUIRED)
        pkg_check_modules(MARIADB REQUIRED IMPORTED_TARGET libmariadb)
        target_link_libraries(GridAlchemist PRIVATE PkgConfig::MARIADB)
    endif()
elseif(WIN32)
    find_package(raylib CONFIG REQUIRED)
    target_link_libraries(GridAlchemist PRIVATE raylib)
    if(NOT USE_SQLITE)
        target_link_libraries(GridAlchemist PRIVATE libmariadb)
    endif()
endif()

if(NOT ANDROID AND NOT MINGW)
    add_custom_command(TARGET GridAlchemist POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E create_symlink
            "${CMAKE_SOURCE_DIR}/assets"
            "$<TARGET_FILE_DIR:GridAlchemist>/assets"
    )
endif()

target_compile_options(GridAlchemist PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:$<$<CXX_COMPILER_ID:GNU,Clang>:-Wall -Wextra -Wpedantic>>
)