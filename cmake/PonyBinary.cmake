# add_pony_binary(<target>
#   NAME   <output-name>      # binary name (passed to ponyc -b)
#   SOURCE <dir>              # directory ponyc compiles
#   [ALL]                    # build under ALL (default: built on demand only)
#   [PATHS <dir> ...]        # extra --path arguments for use resolution
#   [WATCH <dir> ...])       # directories whose *.pony files are build inputs
#
# Compiles a Pony program with the just-built ponyc into the output directory, as
# a custom target (built under ALL only when the ALL option is passed). Used by
# the self-hosted tool binaries (pony-lint/doc/lsp, which pass ALL) and the
# pony-*-tests binaries.
#
# Reads PONY_DEBUG and PONY_THIN_LTO from the environment at build time via a
# cmake -P wrapper (BuildPonyBinary.cmake), so the flags are not baked in at
# configure time.
#
# Rebuilds when a watched .pony source or a shared tool library source under
# tools/lib (TOOLS_LIB_SOURCES) changes, when ponyc, ponyc-compiler, ponylink or
# BuildPonyBinary.cmake changes, or when a reconfigure changes the ponyc
# arguments or the list of inputs. Fails at configure time when a WATCH
# directory gives no .pony file that the build can track.
#
# Writes the binary's path and its inputs, one per line, to
# <name>-inputs-<config>.txt in the current binary directory. Records that
# file's path in the global property PONY_BINARY_INPUTS_FILE_<name>.
# CheckPonyBinaryCurrent.cmake reads the file to check the binary against its
# inputs.

# Provides pony_prereq_glob.
include(${CMAKE_CURRENT_LIST_DIR}/PonyGlob.cmake)

function(add_pony_binary _target)
    cmake_parse_arguments(_pb "ALL" "NAME;SOURCE" "PATHS;WATCH" ${ARGN})

    # $<TARGET_FILE_DIR:ponyc> can't be used here because a target genex is
    # invalid in add_custom_command(OUTPUT).
    set(_out "${PONY_OUTPUT_DIR}")
    set(_exe "${_out}/${_pb_NAME}${CMAKE_EXECUTABLE_SUFFIX}")

    set(_path_args "")
    foreach(_p IN LISTS _pb_PATHS)
        list(APPEND _path_args --path ${_p})
    endforeach()

    # Write the base arguments (one per line) to a file. file(GENERATE)
    # evaluates generator expressions ($<CONFIG> etc.) at generation time.
    # The cmake -P wrapper reads this file, prepends/appends env-var-driven
    # flags, and invokes ponyc.
    set(_ponyc_args
        ${PONY_CPU_FLAG} ${PONY_TOOLS_SSL_FLAG}
        ${_path_args} ${PONYC_SELFHOSTED_TOOL_PATH_ARGS}
        -b ${_pb_NAME} -o ${_out} ${_pb_SOURCE})
    set(_argsfile "${CMAKE_CURRENT_BINARY_DIR}/${_pb_NAME}-ponyc-args-$<CONFIG>.txt")
    list(JOIN _ponyc_args "\n" _args_content)
    file(GENERATE OUTPUT ${_argsfile} CONTENT "${_args_content}\n")

    # file(GENERATE) rewrites a file only when its content changes. The
    # arguments file and the inputs file are therefore newer than the binary
    # only after a reconfigure changes them. With both as inputs, the build
    # rebuilds the binary after a source is deleted, or added with an mtime
    # older than the binary.
    set(_inputs_file "${CMAKE_CURRENT_BINARY_DIR}/${_pb_NAME}-inputs-$<CONFIG>.txt")
    set(_inputs "")
    foreach(_w IN LISTS _pb_WATCH)
        pony_prereq_glob(_found "${_w}/*.pony")
        if(NOT _found)
            message(FATAL_ERROR "${_pb_NAME}: WATCH directory ${_w} holds no "
                ".pony file that pony_prereq_glob keeps. Check the path; "
                "cmake/PonyGlob.cmake says which paths it drops.")
        endif()
        list(APPEND _inputs ${_found})
    endforeach()
    list(APPEND _inputs
        ${TOOLS_LIB_SOURCES}
        ${CMAKE_SOURCE_DIR}/cmake/BuildPonyBinary.cmake
        $<TARGET_FILE:ponyc>
        $<TARGET_FILE:ponyc-compiler>
        $<TARGET_FILE:ponylink>
        ${_argsfile}
        ${_inputs_file})
    # A WATCH directory can lie under tools/lib.
    list(REMOVE_DUPLICATES _inputs)
    list(JOIN _inputs "\n" _inputs_content)
    file(GENERATE OUTPUT ${_inputs_file}
        CONTENT "${_exe}\n${_inputs_content}\n")
    set_property(GLOBAL PROPERTY PONY_BINARY_INPUTS_FILE_${_pb_NAME} ${_inputs_file})

    add_custom_command(OUTPUT ${_exe}
        COMMAND echo "Building ${_pb_NAME}..."
        COMMAND ${CMAKE_COMMAND}
            -DPONYC=$<TARGET_FILE:ponyc>
            -DARGSFILE=${_argsfile}
            -DASAN_DEFAULT_OPTIONS=${PONY_ASAN_DEFAULT_OPTIONS}
            -P ${CMAKE_SOURCE_DIR}/cmake/BuildPonyBinary.cmake
        DEPENDS ${_inputs}
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    )
    if(_pb_ALL)
        add_custom_target(${_target} ALL DEPENDS ${_exe})
    else()
        add_custom_target(${_target} DEPENDS ${_exe})
    endif()
    add_dependencies(${_target} libponyc-standalone ponylink)
endfunction()
