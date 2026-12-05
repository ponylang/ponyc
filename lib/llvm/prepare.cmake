# Return the llvm-project source root used for this configure.
function(ponyc_llvm_source result)
    if(PONYC_LLVM_SOURCE_DIR)
        if(PONYC_LLVM_ARCHIVE)
            message(FATAL_ERROR "Set only one of PONYC_LLVM_SOURCE_DIR and PONYC_LLVM_ARCHIVE.")
        endif()
        file(REAL_PATH "${PONYC_LLVM_SOURCE_DIR}" source)
        if(NOT EXISTS "${source}/llvm/CMakeLists.txt")
            message(FATAL_ERROR "PONYC_LLVM_SOURCE_DIR must name the llvm-project root: ${source}")
        endif()
        set(${result} "${source}" PARENT_SCOPE)
        return()
    endif()

    set(inputs "${CMAKE_CURRENT_FUNCTION_LIST_DIR}")
    file(READ "${inputs}/source.json" pin)
    string(JSON url GET "${pin}" url)
    string(JSON sha256 GET "${pin}" sha256)
    string(JSON revision GET "${pin}" revision)
    # Clang and LLD would otherwise record the enclosing ponyc checkout.
    set(LLVM_FORCE_VC_REVISION "${revision}" CACHE STRING "Upstream LLVM commit" FORCE)
    set(LLVM_FORCE_VC_REPOSITORY "https://github.com/llvm/llvm-project" CACHE STRING "Upstream LLVM repository" FORCE)
    file(GLOB patches CONFIGURE_DEPENDS "${inputs}/patches/*.diff")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${inputs}/source.json" ${patches})

    set(identity "${sha256}")
    foreach(patch IN LISTS patches)
        file(SHA256 "${patch}" digest)
        string(APPEND identity " ${digest}")
    endforeach()

    set(work "${CMAKE_CURRENT_BINARY_DIR}/llvm-source")
    set(source "${work}/src")
    set(stamp "${work}/prepared")
    if(PONYC_LLVM_ARCHIVE)
        file(REAL_PATH "${PONYC_LLVM_ARCHIVE}" archive)
        file(SHA256 "${archive}" actual)
        if(NOT actual STREQUAL sha256)
            message(FATAL_ERROR "LLVM archive ${archive} has SHA256 ${actual}, expected ${sha256}")
        endif()
    endif()

    if(EXISTS "${stamp}" AND EXISTS "${source}/llvm/CMakeLists.txt")
        file(READ "${stamp}" prepared)
        if(prepared STREQUAL identity)
            set(${result} "${source}" PARENT_SCOPE)
            return()
        endif()
    endif()

    file(MAKE_DIRECTORY "${work}")
    if(NOT PONYC_LLVM_ARCHIVE)
        set(archive "${work}/archive")
        message(STATUS "Fetching LLVM from ${url}")
        file(DOWNLOAD "${url}" "${archive}" EXPECTED_HASH "SHA256=${sha256}" TLS_VERIFY ON)
    endif()

    # An interrupted extraction or patch must restart from the verified archive.
    file(REMOVE "${stamp}")
    set(unpack "${work}/unpack")
    file(REMOVE_RECURSE "${unpack}")
    file(ARCHIVE_EXTRACT INPUT "${archive}" DESTINATION "${unpack}" TOUCH)
    file(GLOB roots "${unpack}/*")
    list(LENGTH roots count)
    if(NOT count EQUAL 1 OR NOT EXISTS "${roots}/llvm/CMakeLists.txt")
        message(FATAL_ERROR "Expected one llvm-project source tree in ${archive}")
    endif()

    if(patches)
        find_package(Git REQUIRED)
        # Inside a ponyc checkout, git apply would discover the enclosing
        # repository and skip paths outside the current subdirectory.
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E env "GIT_CEILING_DIRECTORIES=${unpack}"
                "${GIT_EXECUTABLE}" apply --ignore-whitespace --whitespace=nowarn ${patches}
            WORKING_DIRECTORY "${roots}"
            COMMAND_ERROR_IS_FATAL ANY)
    endif()

    file(REMOVE_RECURSE "${source}")
    file(RENAME "${roots}" "${source}")
    file(WRITE "${stamp}" "${identity}")
    set(${result} "${source}" PARENT_SCOPE)
endfunction()
