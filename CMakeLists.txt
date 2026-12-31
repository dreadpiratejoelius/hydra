cmake_minimum_required(VERSION 3.28)
project(hydra VERSION 0.1.0 LANGUAGES C RC)

set(CMAKE_C_STANDARD 17)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

include(FetchContent)
FetchContent_Declare(yyjson
    URL https://github.com/ibireme/yyjson/archive/refs/tags/0.13.0.tar.gz
    URL_HASH SHA256=34e0f62a2bc11ab20d601e8ca1cc2b2079503aa45119a19133d89d19b94a0fae
    EXCLUDE_FROM_ALL)
FetchContent_MakeAvailable(yyjson)

set(MOD_VERSION 26.3) # the Minecraft version the mod is built for

add_library(hydra_options INTERFACE)
target_compile_options(hydra_options INTERFACE /W4 /WX /utf-8 /external:W0)
target_compile_definitions(hydra_options INTERFACE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 _CRT_SECURE_NO_WARNINGS
    HYDRA_GAME_VERSION="${MOD_VERSION}")

add_library(hydra_core STATIC launcher/src/util.c launcher/src/game.c launcher/src/instance.c launcher/src/options.c launcher/src/prism.c)
target_include_directories(hydra_core PUBLIC launcher/src)
target_link_libraries(hydra_core PUBLIC hydra_options PRIVATE yyjson bcrypt winhttp psapi)

add_executable(hydra WIN32 launcher/src/main_ui.c launcher/res/hydra.rc launcher/res/hydra.manifest)
target_link_libraries(hydra PRIVATE hydra_core comctl32 shell32)

add_executable(hydra-cli launcher/src/main_cli.c)
target_link_libraries(hydra-cli PRIVATE hydra_core)

# The Fabric mod. The game ships with readable names, so plain javac is enough.
find_program(JAVAC javac HINTS ENV JAVA_HOME PATH_SUFFIXES bin REQUIRED)
find_program(JAR jar HINTS ENV JAVA_HOME PATH_SUFFIXES bin REQUIRED)
set(MOD_DIR "${CMAKE_BINARY_DIR}/mod-${MOD_VERSION}")
set(MOD_JAR "${MOD_DIR}/hydra-mod-${MOD_VERSION}.jar")
file(GLOB_RECURSE MOD_SOURCES CONFIGURE_DEPENDS mod/src/*.java)
file(GLOB MOD_RESOURCES CONFIGURE_DEPENDS mod/resources/*)
add_custom_command(OUTPUT "${MOD_JAR}"
    COMMAND hydra-cli classpath ${MOD_VERSION} "${MOD_DIR}/classpath.txt"
    COMMAND "${CMAKE_COMMAND}" -E rm -rf "${MOD_DIR}/classes"
    COMMAND "${JAVAC}" "@${MOD_DIR}/classpath.txt" -proc:none --release 25 -Xlint:all,-classfile,-path -d "${MOD_DIR}/classes" ${MOD_SOURCES}
    COMMAND "${JAR}" --create --file "${MOD_JAR}" -C "${MOD_DIR}/classes" . -C "${CMAKE_SOURCE_DIR}/mod/resources" .
    DEPENDS hydra-cli ${MOD_SOURCES} ${MOD_RESOURCES}
    COMMENT "Building the Hydra mod for ${MOD_VERSION}"
    VERBATIM)
add_custom_target(hydra_mod ALL
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${MOD_JAR}" "$<TARGET_FILE_DIR:hydra>/hydra-mod-${MOD_VERSION}.jar"
    DEPENDS "${MOD_JAR}" VERBATIM)
add_dependencies(hydra_mod hydra)

# hydra.exe carries the mod inside itself, so it runs as a single file.
string(REPLACE "." "_" MOD_ID "${MOD_VERSION}")
file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/mod.rc" CONTENT "MOD_${MOD_ID} JAR \"${MOD_JAR}\"\n")
set_source_files_properties("${CMAKE_BINARY_DIR}/mod.rc" PROPERTIES OBJECT_DEPENDS "${MOD_JAR}")
target_sources(hydra PRIVATE "${CMAKE_BINARY_DIR}/mod.rc" "${MOD_JAR}")

enable_testing()
add_executable(test_core tests/test_core.c)
target_link_libraries(test_core PRIVATE hydra_core shell32)
add_test(NAME core COMMAND test_core)
set_tests_properties(core PROPERTIES ENVIRONMENT "HYDRA_HOME=${CMAKE_BINARY_DIR}/test-home")
