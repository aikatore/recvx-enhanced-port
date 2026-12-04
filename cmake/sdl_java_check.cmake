# The APK's copy of SDL's Java (android/app/src/main/java/org/libsdl/app/) against the SDL it is built with: the same
# version (SDLActivity refuses to start on a C/Java mismatch) and our `recvx:` changes still in it (a re-copy from a new
# SDL drops them; THIRD_PARTY_NOTICES.md). include() it with SDL_SRC set (the Android build), or as the ctest sdl_java:
#   cmake -DSDL_SRC=<SDL source> -P cmake/sdl_java_check.cmake
set(_java "${CMAKE_CURRENT_LIST_DIR}/../android/app/src/main/java/org/libsdl/app")
if(NOT CMAKE_SCRIPT_MODE_FILE)   # (the build: checked again when either file changes)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_java}/SDLActivity.java" "${SDL_SRC}/include/SDL3/SDL_version.h")
endif()
file(READ "${SDL_SRC}/include/SDL3/SDL_version.h" _h)
file(READ "${_java}/SDLActivity.java" _a)
foreach(_p MAJOR MINOR MICRO)
    string(REGEX MATCH "#define SDL_${_p}_VERSION +([0-9]+)" _m "${_h}")
    set(_c "${CMAKE_MATCH_1}")
    string(REGEX MATCH "SDL_${_p}_VERSION = ([0-9]+);" _m "${_a}")
    if(_c STREQUAL "" OR NOT _c STREQUAL "${CMAKE_MATCH_1}")
        message(FATAL_ERROR "SDL ${_p} version: C ${_c}, android/'s SDLActivity.java '${CMAKE_MATCH_1}': copy SDL's "
                            "android-project/app/src/main/java/org/libsdl/app/ again and keep the lines marked recvx: (docs/BUILDING.md)")
    endif()
endforeach()
# the recvx: lines (now: openFileDescriptor's catch (Exception e)); raise the count with each new one
file(GLOB _files "${_java}/*.java")
set(_n 0)
foreach(_f ${_files})
    file(READ "${_f}" _t)
    string(REGEX MATCHALL "// recvx:" _l "${_t}")
    list(LENGTH _l _k)
    math(EXPR _n "${_n} + ${_k}")
endforeach()
if(_n LESS 1)
    message(FATAL_ERROR "android/'s SDL Java has ${_n} of its 1 recvx: changes: re-apply them (git log -p -- android/app/src/main/java/org/libsdl/app)")
endif()
