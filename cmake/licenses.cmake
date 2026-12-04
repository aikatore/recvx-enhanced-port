# recvx_licenses(TARGET DIR NAME FILE [NAME FILE ...]): the licence texts of what TARGET links statically, as
# DIR/NAME.txt, copied from the fetched sources (or pc/licenses/) on every build of TARGET. pc/tools/package.sh puts
# DIR into each release archive as licenses/, the Android build into the APK's assets (THIRD_PARTY_NOTICES.md).
# A missing text stops the configure. Included by pc/CMakeLists.txt and pc/server/CMakeLists.txt.
function(recvx_licenses target dir)
    set(cmds)
    while(ARGN)
        list(POP_FRONT ARGN name file)
        if(NOT EXISTS "${file}")
            message(FATAL_ERROR "the licence text of ${name} is missing: ${file}")
        endif()
        list(APPEND cmds COMMAND ${CMAKE_COMMAND} -E copy_if_different "${file}" "${dir}/${name}.txt")
    endwhile()
    file(REMOVE_RECURSE "${dir}")   # (no text left over from a configure that linked more)
    add_custom_target(${target}_licenses COMMAND ${CMAKE_COMMAND} -E make_directory "${dir}" ${cmds}
                      COMMENT "licence texts -> ${dir}" VERBATIM)
    add_dependencies(${target} ${target}_licenses)
endfunction()
