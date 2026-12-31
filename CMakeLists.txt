cmake_minimum_required(VERSION 3.28)
project(hydra VERSION 0.3.0 LANGUAGES C RC)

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

set(REPOSITORY "dreadpiratejoelius/hydra") # on GitHub; updates come from its releases
set(MOD_VERSION 26.3) # suggested for new instances; the 26.x mods are compiled against it

add_library(hydra_options INTERFACE)
target_compile_options(hydra_options INTERFACE /W4 /WX /utf-8 /external:W0)
target_compile_definitions(hydra_options INTERFACE
    UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX _WIN32_WINNT=0x0A00 _CRT_SECURE_NO_WARNINGS
    HYDRA_VERSION="${PROJECT_VERSION}" HYDRA_REPOSITORY="${REPOSITORY}" HYDRA_GAME_VERSION="${MOD_VERSION}")

add_library(hydra_core STATIC launcher/src/util.c launcher/src/game.c launcher/src/install.c launcher/src/instance.c launcher/src/options.c launcher/src/prism.c launcher/src/update.c launcher/src/settings.c)
target_include_directories(hydra_core PUBLIC launcher/src)
target_link_libraries(hydra_core PUBLIC hydra_options PRIVATE yyjson bcrypt winhttp psapi shell32)

add_executable(hydra WIN32 launcher/src/main_ui.c launcher/src/grid.c launcher/src/picture.c launcher/res/hydra.rc launcher/res/hydra.manifest)
target_link_libraries(hydra PRIVATE hydra_core comctl32 shell32 ole32 windowscodecs dwmapi)

add_executable(hydra-cli launcher/src/main_cli.c)
target_link_libraries(hydra-cli PRIVATE hydra_core)

# The Fabric mod, in one build per group of Minecraft versions. hydra.exe carries them all, so it runs as a single file.
find_program(JAVAC javac HINTS ENV JAVA_HOME PATH_SUFFIXES bin REQUIRED)
find_program(JAR jar HINTS ENV JAVA_HOME PATH_SUFFIXES bin REQUIRED)
set(GAME_CLASSPATH "${CMAKE_BINARY_DIR}/mod-${MOD_VERSION}/classpath.txt")
add_custom_command(OUTPUT "${GAME_CLASSPATH}"
    COMMAND hydra-cli classpath ${MOD_VERSION} "${GAME_CLASSPATH}"
    DEPENDS hydra-cli VERBATIM)
set(MOD_RC "")

# hydra_add_mod(<build name> MINECRAFT <versions it runs on> PARTS <folders in mod/> JAVAC <options...>)
function(hydra_add_mod name)
    cmake_parse_arguments(PARSE_ARGV 1 MOD "" "MINECRAFT" "PARTS;JAVAC")
    set(out "${CMAKE_BINARY_DIR}/mod-${name}")
    set(jar "${out}/hydra-mod-${name}.jar")
    set(sources "")
    set(inputs "")
    set(mixins "")
    set(contents -C "${out}/classes" . -C "${out}/meta" .)
    foreach(part IN LISTS MOD_PARTS)
        set(dir "${CMAKE_SOURCE_DIR}/mod/${part}")
        file(GLOB_RECURSE part_sources CONFIGURE_DEPENDS "${dir}/src/*.java")
        file(GLOB_RECURSE part_stubs CONFIGURE_DEPENDS "${dir}/stubs/*.java")
        file(GLOB part_mixins CONFIGURE_DEPENDS "${dir}/resources/*.mixins.json")
        list(APPEND sources ${part_sources})
        list(APPEND inputs ${part_stubs} ${part_mixins})
        foreach(file IN LISTS part_mixins)
            get_filename_component(file "${file}" NAME)
            list(APPEND mixins "\"${file}\"")
            list(APPEND contents -C "${dir}/resources" "${file}")
        endforeach()
    endforeach()
    list(JOIN mixins ", " MIXINS)
    set(MINECRAFT "${MOD_MINECRAFT}")
    configure_file(mod/fabric.mod.json.in "${out}/meta/fabric.mod.json" @ONLY)
    add_custom_command(OUTPUT "${jar}"
        COMMAND "${CMAKE_COMMAND}" -E rm -rf "${out}/classes"
        COMMAND "${JAVAC}" "@${GAME_CLASSPATH}" -proc:none -Xlint:all,-classfile,-path,-options ${MOD_JAVAC} -d "${out}/classes" ${sources}
        COMMAND "${JAR}" --create --file "${jar}" ${contents}
        DEPENDS "${GAME_CLASSPATH}" ${sources} ${inputs} "${out}/meta/fabric.mod.json"
        COMMENT "Building the Hydra mod (${name})"
        VERBATIM)
    add_custom_target(hydra_mod_${name} ALL
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${jar}" "$<TARGET_FILE_DIR:hydra>/hydra-mod-${name}.jar"
        DEPENDS "${jar}" VERBATIM)
    add_dependencies(hydra_mod_${name} hydra)
    string(REPLACE "." "_" id "${name}")
    set(MOD_RC "${MOD_RC}MOD_${id} JAR \"${jar}\"\n" PARENT_SCOPE)
    set(MOD_JARS ${MOD_JARS} "${jar}" PARENT_SCOPE)
endfunction()

# Keep in step with mod_for_version(). 26.x ships with readable names, so plain javac against 26.3 is enough. Classes
# that 26.3 does not have are declared in stubs, which are compiled against but never packed.
set(GLFW_STUBS -sourcepath "${CMAKE_SOURCE_DIR}/mod/window-glfw/stubs" -implicit:none)
hydra_add_mod(26.3 MINECRAFT ">=26.3 <26.5" PARTS start common window-sdl world JAVAC --release 25)
hydra_add_mod(26.2 MINECRAFT "~26.2" PARTS start common window-glfw world JAVAC --release 25 ${GLFW_STUBS})
hydra_add_mod(26.1 MINECRAFT "~26.1" PARTS start common window-glfw world-26.1 JAVAC --release 25 ${GLFW_STUBS})
# 1.14 to 1.21.11 run under Fabric's own names, which stay the same between versions.
hydra_add_mod(legacy MINECRAFT ">=1.14 <=1.21.11" PARTS start legacy JAVAC --release 8
    -sourcepath "${CMAKE_SOURCE_DIR}/mod/legacy/stubs$<SEMICOLON>${CMAKE_SOURCE_DIR}/mod/window-glfw/stubs" -implicit:none)

file(CONFIGURE OUTPUT "${CMAKE_BINARY_DIR}/mod.rc" CONTENT "${MOD_RC}")
set_source_files_properties("${CMAKE_BINARY_DIR}/mod.rc" PROPERTIES OBJECT_DEPENDS "${MOD_JARS}")
target_sources(hydra PRIVATE "${CMAKE_BINARY_DIR}/mod.rc" ${MOD_JARS})

enable_testing()
add_executable(test_core tests/test_core.c)
target_link_libraries(test_core PRIVATE hydra_core yyjson shell32)
add_test(NAME core COMMAND test_core)
set_tests_properties(core PROPERTIES ENVIRONMENT "HYDRA_HOME=${CMAKE_BINARY_DIR}/test-home")
