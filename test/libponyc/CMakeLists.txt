cmake_minimum_required(VERSION 3.25 FATAL_ERROR)

project(libponyc.tests VERSION ${PONYC_PROJECT_VERSION} LANGUAGES C CXX)

add_executable(libponyc.tests
    addressof.cc
    alias.cc
    align_stack_objects.cc
    annotations.cc
    array.cc
    badpony.cc
    bare.cc
    bool_value.cc
    break_result.cc
    buildflagset.cc
    cap.cc
    cap_series.cc
    bare_cap_set.cc
    cap_star.cc
    capset.cc
    cap_safety.cc
    chain.cc
    codegen.cc
    codegen_sections.cc
    codegen_embed.cc
    codegen_ffi.cc
    codegen_debug_info.cc
    codegen_local_storage.cc
    codegen_match_errors.cc
    codegen_match_narrow.cc
    codegen_optimisation.cc
    codegen_trace_errors.cc
    constructable.cc
    copy_stack_roots.cc
    create_file.cc
    cshim.cc
    default_args.cc
    default_literal.cc
    dontcare.cc
    enclosing_this.cc
    error.cc
    ephemeral_typeargs.cc
    export_names.cc
    expr_fatal_errors.cc
    ffi.cc
    field_init.cc
    final_this.cc
    finalisers.cc
    gc_actor.cc
    gc_calls.cc
    genmutate.cc
    genname.cc
    flatten.cc
    host.cc
    id.cc
    idle_polls.cc
    guard_bounds.cc
    guard_oracle.cc
    iftype.cc
    inherited_literal.cc
    inherited_literal_compile.cc
    implements.cc
    inline_remaining_alloc.cc
    isect.cc
    isect_call.cc
    joined_signature.cc
    lambda.cc
    later_code_alias.cc
    lexer.cc
    lexint.cc
    literal_inference.cc
    literal_limits.cc
    local_inference.cc
    local_no_value.cc
    match_fallthrough.cc
    match_left.cc
    match_shared_body.cc
    matchtype.cc
    member_graph.cc
    named_args.cc
    nixenv.cc
    noalloc.cc
    object.cc
    overlap.cc
    paint.cc
    pair_table.cc
    partial_application.cc
    parse_entity.cc
    parse_expr.cc
    pass.cc
    polled_loops.cc
    program.cc
    provided_method.cc
    provided_method_errors.cc
    reach.cc
    recover.cc
    recursive_type_alias.cc
    refer.cc
    remove_covered_polls.cc
    remove_tree.cc
    scope.cc
    shift_count.cc
    source.cc
    stable_type.cc
    subexpr_scope.cc
    subtype_cache.cc
    sugar.cc
    sugar_expr.cc
    sugar_traits.cc
    suggest_alt_name.cc
    symtab.cc
    timing.cc
    token.cc
    traits.cc
    tracemode.cc
    type_check_bind.cc
    type_check_subtype.cc
    type_growth.cc
    typearg_inference.cc
    type_params.cc
    undecided_view.cc
    union_fold.cc
    union_member.cc
    union_receiver.cc
    unswitch_polled_loops.cc
    use.cc
    userflags.cc
    util.cc
    value_fits.cc
    verify.cc
    viewpoint_context.cc
    viewpoint_downgrade.cc
    viewpoint_instances.cc
    viewpoint_origin.cc
    viewpoint_whole_type.cc
    with.cc
    written_type.cc
)

target_compile_definitions(libponyc.tests PRIVATE
    PONY_ALWAYS_ASSERT
)

target_include_directories(libponyc.tests
    PRIVATE ../../src/common
    PRIVATE ../../src/libponyc
    PRIVATE ../../src/libponylto
    PRIVATE ../../build/libs/include
)

set(PONY_PACKAGES_DIR "${CMAKE_SOURCE_DIR}/packages")

if (MSVC)
    string(REPLACE "/" "\\\\" PONY_PACKAGES_DIR ${PONY_PACKAGES_DIR})
endif (MSVC)

set(PONY_TEST_FIXTURES_DIR "${CMAKE_CURRENT_SOURCE_DIR}/fixtures")

if (MSVC)
    string(REPLACE "/" "\\\\" PONY_TEST_FIXTURES_DIR ${PONY_TEST_FIXTURES_DIR})
endif (MSVC)

target_compile_definitions(libponyc.tests
    PRIVATE PONY_PACKAGES_DIR="${PONY_PACKAGES_DIR}"
    PRIVATE PONY_TEST_FIXTURES_DIR="${PONY_TEST_FIXTURES_DIR}"
    PRIVATE PONY_SOURCE_DIR="${CMAKE_SOURCE_DIR}"
)

target_compile_definitions(libponyc.tests
    PRIVATE PONY_RUNTIME_BITCODE=$<BOOL:${PONY_RUNTIME_BITCODE}>
)

if(PONY_RUNTIME_BITCODE)
    target_compile_definitions(libponyc.tests
        PRIVATE PONY_RUNTIME_BITCODE_PATH="${PONY_OUTPUT_DIR}/libponyrt.bc"
    )
    add_dependencies(libponyc.tests libponyrt_bc)
endif()

target_link_directories(libponyc.tests
    PRIVATE ../../build/libs/lib
)

if (MSVC)
    target_link_libraries(libponyc.tests
        PRIVATE libponyc
        PRIVATE libponyrt
        PRIVATE GTest::gtest
        PRIVATE dbghelp
        PRIVATE ucrt
        PRIVATE Ws2_32
        PRIVATE Shlwapi
        PRIVATE ntdll
    )

    set_source_files_properties(main.c PROPERTIES LANGUAGE CXX)
    set_property(TARGET libponyc.tests PROPERTY LINK_OPTIONS "/WHOLEARCHIVE:$<TARGET_FILE:libponyrt>")

    # The type checks recurse too deeply for the default of 1 MB.
    target_link_options(libponyc.tests PRIVATE "/STACK:${PONY_COMPILER_STACK_SIZE}")
else()
    if(${CMAKE_HOST_SYSTEM_NAME} MATCHES "Darwin")
        target_link_libraries(libponyc.tests PRIVATE
            -Wl,-force_load,../../src/libponyrt/libponyrt.a
            libponyc
            GTest::gtest
        )
    else()
        target_link_libraries(libponyc.tests PRIVATE
            -Wl,--whole-archive
            libponyrt
            -Wl,--no-whole-archive
            libponyc
            GTest::gtest
        )
    endif()

    if(${CMAKE_HOST_SYSTEM_NAME} MATCHES "Darwin")
        target_link_libraries(libponyc.tests PRIVATE dl)
    elseif(${CMAKE_HOST_SYSTEM_NAME} MATCHES "BSD")
        target_link_libraries(libponyc.tests PRIVATE execinfo)
    elseif(${CMAKE_HOST_SYSTEM_NAME} MATCHES "DragonFly")
        target_link_libraries(libponyc.tests PRIVATE execinfo atomic)
    else()
        target_link_libraries(libponyc.tests PRIVATE atomic dl)
        target_link_options(libponyc.tests PRIVATE "-static-libstdc++")
    endif()

    if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        target_link_options(libponyc.tests PRIVATE "-static-libgcc")
    endif()

    # libstdc++ before 9.1 keeps std::filesystem in a separate library.
    include(CheckCXXSourceCompiles)
    set(PONY_FILESYSTEM_PROBE
        "#include <filesystem>\nint main() { return std::filesystem::exists(\".\") ? 0 : 1; }")
    check_cxx_source_compiles("${PONY_FILESYSTEM_PROBE}" PONY_FILESYSTEM_LINKS)
    if (NOT PONY_FILESYSTEM_LINKS)
        target_link_libraries(libponyc.tests PRIVATE stdc++fs)
    endif()

endif (MSVC)

if(NOT PONY_CROSS_LIBPONYRT)
    target_link_libraries(libponyc.tests PRIVATE ${PONYC_CLANG_LIBS} ${PONYC_LLVM_LIBS} ${PONYC_EXTRA_LIBS} "$<LINK_LIBRARY:WHOLE_ARCHIVE,libponylto>")
endif()
