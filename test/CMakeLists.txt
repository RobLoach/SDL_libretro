# SDL_libretro unit tests. Added from the top-level CMakeLists.txt via
# add_subdirectory() when SDL_LIBRETRO_BUILD_TESTS is on.

# Build the test targets first, so `make test` works straight after configuring.
# Only these targets: the build tree may belong to a parent project.
add_custom_target(SDL_libretro_tests)
add_test(NAME SDL_libretro_test_build
    COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --config $<CONFIG>
        --target SDL_libretro_tests)
set_tests_properties(SDL_libretro_test_build PROPERTIES FIXTURES_SETUP SDL_libretro_built)

# Compile check: the implementation still compiles when SDL_libretro.h was
# already included earlier in the translation unit.
add_executable(SDL_libretro_include_test SDL_libretro_include_test.c)
target_link_libraries(SDL_libretro_include_test PRIVATE SDL_libretro)
add_dependencies(SDL_libretro_tests SDL_libretro_include_test)
add_test(NAME SDL_libretro_include_test COMMAND SDL_libretro_include_test)
set_tests_properties(SDL_libretro_include_test PROPERTIES FIXTURES_REQUIRED SDL_libretro_built)

# Compile check: the same, with SDL_ini and Nuklear compiled in another file.
add_executable(SDL_libretro_no_impl_test SDL_libretro_include_test.c SDL_libretro_no_impl_test.c)
target_link_libraries(SDL_libretro_no_impl_test PRIVATE SDL_libretro)
target_compile_definitions(SDL_libretro_no_impl_test PRIVATE
    SDL_LIBRETRO_NO_INI_IMPLEMENTATION
    SDL_LIBRETRO_MENU_NO_NK_IMPLEMENTATION
    SDL_LIBRETRO_ENABLE_MENU_THEMES)
if(SDL_LIBRETRO_MENU)
    target_link_libraries(SDL_libretro_no_impl_test PRIVATE SDL_libretro_menu)
endif()
add_dependencies(SDL_libretro_tests SDL_libretro_no_impl_test)
add_test(NAME SDL_libretro_no_impl_test COMMAND SDL_libretro_no_impl_test)
set_tests_properties(SDL_libretro_no_impl_test PROPERTIES FIXTURES_REQUIRED SDL_libretro_built)

# The tests use SDL's test framework, which an installed SDL3 may not ship.
if(NOT TARGET SDL3::SDL3_test)
    message(WARNING "SDL3::SDL3_test was not found, so the SDL_libretro tests "
        "are skipped. Install SDL3 with SDL_TEST_LIBRARY=ON, or set "
        "SDL_LIBRETRO_BUILD_TESTS=OFF to silence this warning.")
    return()
endif()

set(LIBRETRO_COMMON_INCLUDE ${PROJECT_SOURCE_DIR}/vendor/libretro-common/include)

add_library(test_core SHARED test_core.c)
target_include_directories(test_core PRIVATE ${LIBRETRO_COMMON_INCLUDE})
set_target_properties(test_core PROPERTIES PREFIX "" SUFFIX ${CMAKE_SHARED_LIBRARY_SUFFIX})

# A test-core build that skips the early GET_VFS_INTERFACE probe. Used by the
# PhysFS extract-to-disk fallback test, and as the second scanned core for the
# menu's Select Core picker test.
add_library(test_core_novfs SHARED test_core.c)
target_include_directories(test_core_novfs PRIVATE ${LIBRETRO_COMMON_INCLUDE})
target_compile_definitions(test_core_novfs PRIVATE TEST_CORE_NO_EARLY_VFS)
set_target_properties(test_core_novfs PROPERTIES PREFIX "" SUFFIX ${CMAKE_SHARED_LIBRARY_SUFFIX})

add_executable(SDL_libretro_test SDL_libretro_test.c)
target_link_libraries(SDL_libretro_test PRIVATE SDL_libretro SDL3::SDL3_test)
target_compile_definitions(SDL_libretro_test PRIVATE
    TEST_CORE_PATH="$<TARGET_FILE:test_core>"
    TEST_CORE_NOVFS_PATH="$<TARGET_FILE:test_core_novfs>"
    TEST_CONTENT_PATH="${CMAKE_CURRENT_SOURCE_DIR}/test_content.txt")

if(SDL_LIBRETRO_MENU)
    target_link_libraries(SDL_libretro_test PRIVATE SDL_libretro_menu)
endif()

if(SDL_LIBRETRO_PHYSFS)
    target_link_libraries(SDL_libretro_test PRIVATE SDL_libretro_physfs)

    # Zip fixtures for the PhysFS loader tests:
    #   test_content.zip  - base name matches the .txt inside
    #   test_content.7z   - the same, as a .7z
    #   test_fullpath.zip - holds a need_fullpath (".vfs") file
    #   test_priority.zip - base-name match must beat another candidate
    #   test_disc.zip     - a .cue sheet must beat a plain candidate
    #   test_nested.zip   - content in a subdirectory is still found
    #   test_second.zip   - a second need_fullpath zip with distinct bytes
    #   test_basename.zip - a base-name match must have a loadable extension
    #   test_siblings.zip - need_fullpath content beside a file in a subdirectory
    #   test_fopen.zip    - need_fullpath content the test core opens with stdio
    #   test_junk.zip     - macOS clutter beside the content
    set(TEST_ZIP_STAGING "${CMAKE_CURRENT_BINARY_DIR}/test_zip_staging")
    file(MAKE_DIRECTORY ${TEST_ZIP_STAGING})
    file(MAKE_DIRECTORY ${TEST_ZIP_STAGING}/sub/dir)
    configure_file(test_content.txt ${TEST_ZIP_STAGING}/test_content.txt COPYONLY)
    configure_file(test_content.txt ${TEST_ZIP_STAGING}/game.vfs COPYONLY)
    file(WRITE ${TEST_ZIP_STAGING}/aaa.txt "WRONG PICK")
    file(WRITE ${TEST_ZIP_STAGING}/test_priority.txt "PRIORITY PICK")
    file(WRITE ${TEST_ZIP_STAGING}/data.txt "WRONG DISC PICK")
    file(WRITE ${TEST_ZIP_STAGING}/disc.cue "CUE SHEET PICK")
    file(WRITE ${TEST_ZIP_STAGING}/sub/dir/nested.txt "NESTED PICK")
    file(WRITE ${TEST_ZIP_STAGING}/second.vfs "SECOND ZIP PICK")
    file(WRITE ${TEST_ZIP_STAGING}/test_basename.nfo "WRONG NFO PICK")
    file(WRITE ${TEST_ZIP_STAGING}/test_basename.txt "BASENAME PICK")
    file(MAKE_DIRECTORY ${TEST_ZIP_STAGING}/siblings/data)
    configure_file(test_content.txt ${TEST_ZIP_STAGING}/siblings/game.vfs COPYONLY)
    file(WRITE ${TEST_ZIP_STAGING}/siblings/data/track.bin "TRACK")
    file(WRITE ${TEST_ZIP_STAGING}/fopen.vfs "FOPEN PICK")
    file(MAKE_DIRECTORY ${TEST_ZIP_STAGING}/junk/__MACOSX)
    file(WRITE ${TEST_ZIP_STAGING}/junk/__MACOSX/._zelda.txt "WRONG MACOS PICK")
    file(WRITE ${TEST_ZIP_STAGING}/junk/._zelda.txt "WRONG DOUBLE PICK")
    file(WRITE ${TEST_ZIP_STAGING}/junk/zelda.txt "ROOT PICK")
    # Archives the given files, relative to the working directory, into
    # <binary dir>/<file> in the given `cmake -E tar` format, and stops the
    # configure step if that fails.
    function(sdl_libretro_test_archive file format working_directory)
        execute_process(COMMAND ${CMAKE_COMMAND} -E tar cf
            ${CMAKE_CURRENT_BINARY_DIR}/${file} --format=${format} ${ARGN}
            WORKING_DIRECTORY ${working_directory}
            RESULT_VARIABLE archive_result
            ERROR_VARIABLE archive_error)
        if(NOT archive_result EQUAL 0)
            message(FATAL_ERROR "Could not create the test fixture "
                "${CMAKE_CURRENT_BINARY_DIR}/${file} (${archive_result}): ${archive_error}")
        endif()
    endfunction()
    sdl_libretro_test_archive(test_junk.zip zip ${TEST_ZIP_STAGING}/junk __MACOSX/._zelda.txt ._zelda.txt zelda.txt)
    sdl_libretro_test_archive(test_content.zip zip ${TEST_ZIP_STAGING} test_content.txt)
    sdl_libretro_test_archive(test_content.7z 7zip ${TEST_ZIP_STAGING} test_content.txt)
    sdl_libretro_test_archive(test_fullpath.zip zip ${TEST_ZIP_STAGING} game.vfs)
    sdl_libretro_test_archive(test_priority.zip zip ${TEST_ZIP_STAGING} aaa.txt test_priority.txt)
    sdl_libretro_test_archive(test_disc.zip zip ${TEST_ZIP_STAGING} data.txt disc.cue)
    sdl_libretro_test_archive(test_nested.zip zip ${TEST_ZIP_STAGING} sub/dir/nested.txt)
    sdl_libretro_test_archive(test_second.zip zip ${TEST_ZIP_STAGING} second.vfs)
    sdl_libretro_test_archive(test_basename.zip zip ${TEST_ZIP_STAGING} test_basename.nfo test_basename.txt)
    sdl_libretro_test_archive(test_siblings.zip zip ${TEST_ZIP_STAGING}/siblings game.vfs data/track.bin)
    sdl_libretro_test_archive(test_fopen.zip zip ${TEST_ZIP_STAGING} fopen.vfs)
    target_compile_definitions(SDL_libretro_test PRIVATE
        TEST_CONTENT_ZIP_PATH="${CMAKE_CURRENT_BINARY_DIR}/test_content.zip"
        TEST_CONTENT_7Z_PATH="${CMAKE_CURRENT_BINARY_DIR}/test_content.7z"
        TEST_FULLPATH_ZIP_PATH="${CMAKE_CURRENT_BINARY_DIR}/test_fullpath.zip"
        TEST_PRIORITY_ZIP_PATH="${CMAKE_CURRENT_BINARY_DIR}/test_priority.zip"
        TEST_DISC_ZIP_PATH="${CMAKE_CURRENT_BINARY_DIR}/test_disc.zip"
        TEST_NESTED_ZIP_PATH="${CMAKE_CURRENT_BINARY_DIR}/test_nested.zip"
        TEST_SECOND_ZIP_PATH="${CMAKE_CURRENT_BINARY_DIR}/test_second.zip"
        TEST_BASENAME_ZIP_PATH="${CMAKE_CURRENT_BINARY_DIR}/test_basename.zip"
        TEST_SIBLINGS_ZIP_PATH="${CMAKE_CURRENT_BINARY_DIR}/test_siblings.zip"
        TEST_FOPEN_ZIP_PATH="${CMAKE_CURRENT_BINARY_DIR}/test_fopen.zip"
        TEST_JUNK_ZIP_PATH="${CMAKE_CURRENT_BINARY_DIR}/test_junk.zip")
endif()

add_dependencies(SDL_libretro_tests SDL_libretro_test test_core test_core_novfs)
add_test(NAME SDL_libretro_test COMMAND SDL_libretro_test)
set_tests_properties(SDL_libretro_test PROPERTIES FIXTURES_REQUIRED SDL_libretro_built TIMEOUT 300)
