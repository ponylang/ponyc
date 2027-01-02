cmake_minimum_required(VERSION 3.25 FATAL_ERROR)

project(libponyc VERSION ${PONYC_PROJECT_VERSION} LANGUAGES C CXX)

add_library(libponyc STATIC
    ponyc.c
    ponydoc.c
    ast/ast.c
    ast/bnfprint.c
    ast/error.c
    ast/frame.c
    ast/id.c
    ast/lexer.c
    ast/lexint.c
    ast/parser.c
    ast/parserapi.c
    ast/printbuf.c
    ast/source.c
    ast/stringtab.c
    ast/symtab.c
    ast/token.c
    ast/treecheck.c
    codegen/codegen.c
    codegen/genbox.c
    codegen/gcroots.cc
    codegen/gencall.c
    codegen/gengc.c
    codegen/gencontrol.c
    codegen/gendesc.c
    codegen/gencshim.cc
    codegen/genexe.cc
    codegen/genexport.c
    codegen/genexpr.c
    codegen/genfun.c
    codegen/genident.c
    codegen/genmatch.c
    codegen/genmutate.c
    codegen/genname.c
    codegen/gentagged.c
    codegen/genobj.c
    codegen/genoperator.c
    codegen/gensplit.cc
    codegen/genprim.c
    codegen/genreference.c
    codegen/gentrace.c
    codegen/tracemode.c
    codegen/gentype.c
    codegen/gendebug.cc
    codegen/genopt.cc
    codegen/host.cc
    expr/array.c
    expr/call.c
    expr/control.c
    expr/ffi.c
    expr/infer.c
    expr/lambda.c
    expr/literal.c
    expr/match.c
    expr/matchfallthrough.c
    expr/operator.c
    expr/postfix.c
    expr/reference.c
    options/options.c
    pass/flow.c
    pass/expr.c
    pass/finalisers.c
    pass/flatten.c
    pass/import.c
    pass/names.c
    pass/mutation.c
    pass/pass.c
    pass/refer.c
    pass/scope.c
    pass/sugar.c
    pass/syntax.c
    pass/timing.cc
    pass/traits.c
    pass/typealias_recursion.c
    pass/verify.c
    pkg/buildflagset.c
    pkg/ifdef.c
    pkg/package.c
    pkg/platformfuns.c
    pkg/program.cc
    pkg/use.c
    platform/compiler_stack.c
    platform/nixenv.c
    platform/paths.c
    $<$<PLATFORM_ID:Windows>:platform/vcvars.c>
    plugin/plugin.c
    reach/paint.c
    reach/reach.c
    reach/reach_subtype.c
    reach/type_identity.c
    type/alias.c
    type/assemble.c
    type/cap.c
    type/compattype.c
    type/guard.c
    type/implements.c
    type/intersect.c
    type/isect.c
    type/lookup.c
    type/matchtype.c
    type/member_graph.c
    type/overlap.c
    type/pair_table.c
    type/reify.c
    type/safeto.c
    type/sanitise.c
    type/subtype.c
    type/subtype_cache.c
    type/subtype_ffi.c
    type/type_assume.c
    type/type_growth.c
    type/type_pairs.c
    type/typealias.c
    type/typeparam.c
    type/union_fold.c
    type/viewpoint.c
    type/written_type.c
    verify/consumed_field.c
    verify/exits.c
    verify/verify_call.c
    verify/verify_control.c
    verify/fun.c
    verify/shortcircuit.c
    verify/type.c
)

# On macOS, dsymutil identifies an archive member by its file name alone, and
# leaves out the debug information of the second member with a name.
get_target_property(_sources libponyc SOURCES)
set(_names "")
foreach(_source IN LISTS _sources)
    get_filename_component(_name "${_source}" NAME)
    if(_name IN_LIST _names)
        message(FATAL_ERROR
            "libponyc has two source files named ${_name}. Rename one.")
    endif()
    list(APPEND _names "${_name}")
endforeach()

target_compile_definitions(libponyc PRIVATE
    PONY_ALWAYS_ASSERT
    PONY_COMPILER_STACK_SIZE=${PONY_COMPILER_STACK_SIZE}
)

if(PONY_RUNTIME_TRIPLE)
    target_compile_definitions(libponyc PRIVATE
        PONY_OWN_RUNTIME_TRIPLE="${PONY_RUNTIME_TRIPLE}"
    )
endif()

target_include_directories(libponyc
    PUBLIC ../common
    PRIVATE ../../build/libs/include
    PRIVATE ${CMAKE_BINARY_DIR}/pony_generated
)

add_dependencies(libponyc pony_version)

if("address" IN_LIST PONY_SANITIZERS_ENABLED)
    # gencshim.cc uses LLVM's allocator, a template in LLVM's headers. Compiled
    # with AddressSanitizer, the allocator poisons the memory that it hasn't
    # handed out yet, and takes the poison off when it hands some out. The code
    # in LLVM's libraries is compiled without AddressSanitizer and does neither.
    # The linker can use gencshim.cc's copy of a function together with LLVM's
    # copy of another, and AddressSanitizer then reports valid writes in LLVM.
    # Any other file that allocates with it needs this option too.
    set_source_files_properties(codegen/gencshim.cc PROPERTIES
        COMPILE_OPTIONS -fno-sanitize=address)
endif()

if (MSVC)
    file(GLOB_RECURSE CFILES "${PROJECT_SOURCE_DIR}/*.c")
    set_source_files_properties(${CFILES} PROPERTIES LANGUAGE CXX)

    # Without this, clang's headers import some of its classes from a DLL.
    # ponyc links clang's static libraries.
    target_compile_definitions(libponyc PRIVATE CLANG_BUILD_STATIC)
endif (MSVC)

if (NOT MSVC)
    add_custom_command(TARGET libponyc POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy ${libponyc_BINARY_DIR}/libponyc.a ${PONY_OUTPUT_DIR}/
    )
endif (NOT MSVC)

# build a standalone version of libponyc.a with all needed dependencies linked statically
if (MSVC)
    # this will not include LLVM-C.lib as it contains lots of duplicated definitions
    file(GLOB_RECURSE LLVM_OBJS "${PROJECT_SOURCE_DIR}/../../build/libs/lib/LLVM[!-]*.lib")
    file(GLOB_RECURSE LLD_OBJS "${PROJECT_SOURCE_DIR}/../../build/libs/lib/lld*.lib")
    file(GLOB_RECURSE CLANG_OBJS "${PROJECT_SOURCE_DIR}/../../build/libs/lib/clang*.lib")

    set(libponyc_standalone_file "${CMAKE_STATIC_LIBRARY_PREFIX}ponyc-standalone${CMAKE_STATIC_LIBRARY_SUFFIX}")
    set(libponyc_standalone_path "${CMAKE_BINARY_DIR}/${libponyc_standalone_file}")
    add_custom_target(libponyc-standalone ALL
        # CMAKE_AR finds the appropriate version of lib.exe according to desired target and host architecture
        COMMAND ${CMAKE_AR} /NOLOGO /VERBOSE /OUT:${libponyc_standalone_path} "$<TARGET_FILE:libponyc>" "$<TARGET_FILE:libponylto>" ${LLVM_OBJS} ${LLD_OBJS} ${CLANG_OBJS}
        DEPENDS libponyc libponylto)
    add_custom_command(TARGET libponyc-standalone POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy ${libponyc_standalone_path} ${PONY_OUTPUT_DIR}/${libponyc_standalone_file}
    )
elseif(${CMAKE_HOST_SYSTEM_NAME} MATCHES "Darwin")
    # on macos we dont have no static libc++
    # so when we want to use this lib
    # we need to additionally link libc++ and libz (for llvm)
    file(GLOB_RECURSE LLVM_OBJS "${PROJECT_SOURCE_DIR}/../../build/libs/lib/libLLVM*.a")
    file(GLOB_RECURSE LLD_OBJS "${PROJECT_SOURCE_DIR}/../../build/libs/lib/liblld*.a")
    file(GLOB_RECURSE CLANG_OBJS "${PROJECT_SOURCE_DIR}/../../build/libs/lib/libclang*.a")
    add_custom_target(libponyc-standalone ALL
        COMMAND libtool -static -o libponyc-standalone.a $<TARGET_FILE:libponyc> $<TARGET_FILE:libponylto> ${LLVM_OBJS} ${LLD_OBJS} ${CLANG_OBJS}
        DEPENDS $<TARGET_FILE:libponyc> $<TARGET_FILE:libponylto> ${STANDALONE_ARCHIVES}
    )
    # copy the generated file after it is built
    add_custom_command(TARGET libponyc-standalone POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy libponyc-standalone.a ${PONY_OUTPUT_DIR}/
    )
elseif(${CMAKE_HOST_SYSTEM_NAME} MATCHES "FreeBSD")
    # add a rule to generate the standalone library if needed
    add_custom_command(OUTPUT libponyc-standalone.a
        COMMAND cp -f `${CMAKE_CXX_COMPILER} --print-file-name='libc++.a'` libcpp.a
        COMMAND echo "create libponyc-standalone.a" > standalone.mri
        COMMAND echo "addlib libcpp.a" >> standalone.mri
        COMMAND find ${PROJECT_SOURCE_DIR}/../../build/libs/ -name "libLLVM*.a" | xargs -I % -n 1 echo 'addlib %' >> standalone.mri
        COMMAND find ${PROJECT_SOURCE_DIR}/../../build/libs/ -name "liblld*.a" | xargs -I % -n 1 echo 'addlib %' >> standalone.mri
        COMMAND find ${PROJECT_SOURCE_DIR}/../../build/libs/ -name "libclang*.a" | xargs -I % -n 1 echo 'addlib %' >> standalone.mri
        COMMAND echo "addlib $<TARGET_FILE:libponyc>" >> standalone.mri
        COMMAND echo "addlib $<TARGET_FILE:libponylto>" >> standalone.mri
        COMMAND echo "save" >> standalone.mri
        COMMAND echo "end" >> standalone.mri
        COMMAND ${CMAKE_AR} -M < standalone.mri
        DEPENDS $<TARGET_FILE:libponyc> $<TARGET_FILE:libponylto> ${STANDALONE_ARCHIVES}
    )
    # add a separate target that depends on the standalone library file
    add_custom_target(libponyc-standalone ALL
        DEPENDS libponyc libponylto
        SOURCES libponyc-standalone.a
    )
    # copy the generated file after it is built
    add_custom_command(TARGET libponyc-standalone POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy libponyc-standalone.a ${PONY_OUTPUT_DIR}/
    )
elseif(${CMAKE_HOST_SYSTEM_NAME} MATCHES "OpenBSD")
    # add a rule to generate the standalone library if needed
    add_custom_command(OUTPUT libponyc-standalone.a
        COMMAND cp -f `${CMAKE_CXX_COMPILER} --print-file-name='libc++.a'` libcpp.a
        COMMAND echo "create libponyc-standalone.a" > standalone.mri
        COMMAND echo "addlib libcpp.a" >> standalone.mri
        COMMAND find ${PROJECT_SOURCE_DIR}/../../build/libs/ -name "libLLVM*.a" | xargs -I % -n 1 echo 'addlib %' >> standalone.mri
        COMMAND find ${PROJECT_SOURCE_DIR}/../../build/libs/ -name "liblld*.a" | xargs -I % -n 1 echo 'addlib %' >> standalone.mri
        COMMAND find ${PROJECT_SOURCE_DIR}/../../build/libs/ -name "libclang*.a" | xargs -I % -n 1 echo 'addlib %' >> standalone.mri
        COMMAND echo "addlib $<TARGET_FILE:libponyc>" >> standalone.mri
        COMMAND echo "addlib $<TARGET_FILE:libponylto>" >> standalone.mri
        COMMAND echo "save" >> standalone.mri
        COMMAND echo "end" >> standalone.mri
        COMMAND ${CMAKE_AR} -M < standalone.mri
        DEPENDS $<TARGET_FILE:libponyc> $<TARGET_FILE:libponylto> ${STANDALONE_ARCHIVES}
    )
    # add a separate target that depends on the standalone library file
    add_custom_target(libponyc-standalone ALL
        DEPENDS libponyc libponylto
        SOURCES libponyc-standalone.a
    )
    # copy the generated file after it is built
    add_custom_command(TARGET libponyc-standalone POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy libponyc-standalone.a ${PONY_OUTPUT_DIR}/
    )
elseif(${CMAKE_HOST_SYSTEM_NAME} MATCHES "DragonFly")
    # add a rule to generate the standalone library if needed
    add_custom_command(OUTPUT libponyc-standalone.a
        COMMAND cp -f `${CMAKE_CXX_COMPILER} --print-file-name='libstdc++.a'` libstdcpp.a
        COMMAND echo "create libponyc-standalone.a" > standalone.mri
        COMMAND echo "addlib libstdcpp.a" >> standalone.mri
        COMMAND find ${PROJECT_SOURCE_DIR}/../../build/libs/ -name "libLLVM*.a" | xargs -I % -n 1 echo 'addlib %' >> standalone.mri
        COMMAND find ${PROJECT_SOURCE_DIR}/../../build/libs/ -name "liblld*.a" | xargs -I % -n 1 echo 'addlib %' >> standalone.mri
        COMMAND find ${PROJECT_SOURCE_DIR}/../../build/libs/ -name "libclang*.a" | xargs -I % -n 1 echo 'addlib %' >> standalone.mri
        COMMAND echo "addlib $<TARGET_FILE:libponyc>" >> standalone.mri
        COMMAND echo "addlib $<TARGET_FILE:libponylto>" >> standalone.mri
        COMMAND echo "save" >> standalone.mri
        COMMAND echo "end" >> standalone.mri
        COMMAND ${CMAKE_AR} -M < standalone.mri
        DEPENDS $<TARGET_FILE:libponyc> $<TARGET_FILE:libponylto> ${STANDALONE_ARCHIVES}
    )
    # add a separate target that depends on the standalone library file
    add_custom_target(libponyc-standalone ALL
        DEPENDS libponyc libponylto
        SOURCES libponyc-standalone.a
    )
    # copy the generated file after it is built
    add_custom_command(TARGET libponyc-standalone POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy libponyc-standalone.a ${PONY_OUTPUT_DIR}/
    )
else()
    execute_process(COMMAND ${CMAKE_CXX_COMPILER} --print-file-name=libstdc++.a
        OUTPUT_VARIABLE LIBSTDCXX_PATH
        OUTPUT_STRIP_TRAILING_WHITESPACE)

    if(LIBSTDCXX_PATH STREQUAL "libstdc++.a")
        execute_process(COMMAND ${CMAKE_CXX_COMPILER} --print-file-name=libc++.a
            OUTPUT_VARIABLE LIBCXX_PATH
            OUTPUT_STRIP_TRAILING_WHITESPACE)

        if(LIBCXX_PATH STREQUAL "libc++.a")
            message(FATAL_ERROR "Cannot find C++ implementation, looked for libstdc++ and libc++")
        else()
            set(CXX_STDLIB_PATH ${LIBCXX_PATH})
        endif()
    else()
        set(CXX_STDLIB_PATH ${LIBSTDCXX_PATH})
    endif()

    # add a rule to generate the standalone library if needed
    add_custom_command(OUTPUT libponyc-standalone.a
        COMMAND cp -f ${CXX_STDLIB_PATH} libstdcpp.a
        COMMAND echo "create libponyc-standalone.a" > standalone.mri
        COMMAND echo "addlib libstdcpp.a" >> standalone.mri
        COMMAND find ${PROJECT_SOURCE_DIR}/../../build/libs/ -name "libLLVM*.a" | xargs -I % -n 1 echo 'addlib %' >> standalone.mri
        COMMAND find ${PROJECT_SOURCE_DIR}/../../build/libs/ -name "liblld*.a" | xargs -I % -n 1 echo 'addlib %' >> standalone.mri
        COMMAND find ${PROJECT_SOURCE_DIR}/../../build/libs/ -name "libclang*.a" | xargs -I % -n 1 echo 'addlib %' >> standalone.mri
        COMMAND echo "addlib $<TARGET_FILE:libponyc>" >> standalone.mri
        COMMAND echo "addlib $<TARGET_FILE:libponylto>" >> standalone.mri
        COMMAND echo "save" >> standalone.mri
        COMMAND echo "end" >> standalone.mri
        COMMAND ${CMAKE_AR} -M < standalone.mri
        DEPENDS $<TARGET_FILE:libponyc> $<TARGET_FILE:libponylto> ${STANDALONE_ARCHIVES}
    )
    # add a separate target that depends on the standalone library file
    add_custom_target(libponyc-standalone ALL
        DEPENDS libponyc libponylto
        SOURCES libponyc-standalone.a
    )
    # copy the generated file after it is built
    add_custom_command(TARGET libponyc-standalone POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy libponyc-standalone.a ${PONY_OUTPUT_DIR}/
    )
endif (MSVC)
