# ctest wrapper: check that ponyc links a macOS program from inputs built for
# the macOS version it targets.
#
# The fixture program prints "linked". The cases:
#   - For the default target, ponyc builds a program that runs and prints, the
#     link command includes -syslibroot, and lld gives no warning that an input
#     is built for a newer macOS (_version_warning).
#   - For a target one major version older than PONY_OSX_PLATFORM, lld gives
#     that warning, because the runtime is built for PONY_OSX_PLATFORM. This
#     shows _version_warning still matches lld's wording
#     (lld/MachO/InputFiles.cpp). With runtime bitcode (RUNTIME_BITCODE),
#     ponyc doesn't merge the bitcode, which is built for a newer macOS, and
#     the warning comes from libponyrt.a.
#   - For a darwin triple, ponyc links for the macOS version it maps to, not
#     for the Darwin version, and merging the runtime bitcode, which names
#     the same macOS in macosx form, gives no triple warning.
#   - With --sysroot naming an SDK at another path than the default one, the
#     link uses that SDK for -syslibroot and its usr/lib, and the program runs.
#   - The link records the SDK version from the SDK's SDKSettings.json. With
#     an SDK whose SDKSettings.json is missing or can't be parsed, it records
#     the deployment target.
#   - With --sysroot naming a directory that is not an SDK, ponyc fails and
#     names the missing directory. The fixture has no C shims, so the error
#     comes from the link.
#
# Args (passed with -D): PONYC (the ponyc driver), WORKDIR (a scratch dir the
# fixture is generated under), PONY_OSX_PLATFORM, RUNTIME_BITCODE (ON or OFF).

# A PONYPATH from the environment could put another libponyrt.bc on the
# search path.
unset(ENV{PONYPATH})

set(_fixture "${WORKDIR}/macos-link-warnings")
file(REMOVE_RECURSE "${_fixture}")
file(MAKE_DIRECTORY "${_fixture}/prog")
file(WRITE "${_fixture}/prog/main.pony"
    "actor Main\n  new create(env: Env) => env.out.print(\"linked\")\n")

set(_version_warning "which is newer than target minimum")
set(_merging "Merging runtime")
set(_failures "")

function(fail _case _text)
    set(_failures "${_failures}\n--- ${_case}: ${_text}" PARENT_SCOPE)
endfunction()

# Build the fixture as _name with the extra ponyc arguments in ARGN. Sets _rc
# and _text in the caller.
macro(build _name)
    execute_process(
        COMMAND "${PONYC}" ${ARGN} -b ${_name} -o "${_fixture}/out" .
        WORKING_DIRECTORY "${_fixture}/prog"
        RESULT_VARIABLE _rc
        OUTPUT_VARIABLE _stdout
        ERROR_VARIABLE _stderr)
    set(_text "${_stdout}${_stderr}")
endmacro()

# At verbosity 3, ponyc prints the lld command, which names the architecture.
build(default_target -V 3)
string(REGEX MATCH " -arch ([^ ]+) " _arch_match "${_text}")
set(_arch "${CMAKE_MATCH_1}")
string(REGEX MATCH " -syslibroot ([^ ]+) " _sdk_match "${_text}")
set(_default_sdk "${CMAKE_MATCH_1}")
string(REGEX MATCH " -platform_version macos ([^ ]+) ([^ ]+) " _pv_match
    "${_text}")
set(_min_version "${CMAKE_MATCH_1}")
set(_sdk_version "${CMAKE_MATCH_2}")
set(_default_text "${_text}")

if(NOT _rc EQUAL 0)
    fail(default_target "ponyc exited with ${_rc}:\n${_text}")
elseif(_text MATCHES "${_version_warning}")
    fail(default_target "linker version warning:\n${_text}")
elseif(NOT _text MATCHES " -syslibroot [^ ]+")
    fail(default_target "the link command has no -syslibroot:\n${_text}")
elseif(_arch STREQUAL "")
    fail(default_target "the link command has no -arch:\n${_text}")
elseif(RUNTIME_BITCODE AND (NOT _text MATCHES "${_merging}"))
    fail(default_target "the runtime bitcode wasn't merged:\n${_text}")
else()
    execute_process(
        COMMAND "${_fixture}/out/default_target"
        RESULT_VARIABLE _run_rc
        OUTPUT_VARIABLE _run_out
        ERROR_VARIABLE _run_err)

    if((NOT _run_rc EQUAL 0) OR (NOT _run_out STREQUAL "linked\n"))
        fail(default_target
            "the program exited with ${_run_rc} and printed '${_run_out}${_run_err}'")
    endif()
endif()

if(NOT _arch STREQUAL "")
    string(REGEX MATCH "^[0-9]+" _major "${PONY_OSX_PLATFORM}")
    math(EXPR _older_major "${_major} - 1")
    build(older_target --triple ${_arch}-apple-macosx${_older_major}.0.0)

    if(NOT _rc EQUAL 0)
        fail(older_target "ponyc exited with ${_rc}:\n${_text}")
    elseif(NOT _text MATCHES "${_version_warning}")
        fail(older_target "expected a linker version warning, got:\n${_text}")
    elseif(RUNTIME_BITCODE AND (_text MATCHES "${_merging}"))
        fail(older_target
            "merged runtime bitcode built for a newer macOS:\n${_text}")
    endif()

    # The Darwin version that llvm::Triple::getMacOSXVersion maps to this
    # macOS version: macOS 11 to 15 are Darwin 20 to 24, macOS 26 and 27 are
    # Darwin 25 and 26, and from 28 on the two numbers are the same.
    if(_major LESS 26)
        math(EXPR _darwin_major "${_major} + 9")
    elseif(_major LESS 28)
        math(EXPR _darwin_major "${_major} - 1")
    else()
        set(_darwin_major ${_major})
    endif()
    build(darwin_target -V 3 --triple ${_arch}-apple-darwin${_darwin_major}.0.0)

    if(NOT _rc EQUAL 0)
        fail(darwin_target "ponyc exited with ${_rc}:\n${_text}")
    elseif(NOT _text MATCHES " -platform_version macos ${_major}\\.")
        fail(darwin_target
            "expected -platform_version macos ${_major}.x:\n${_text}")
    elseif(_text MATCHES "${_version_warning}")
        fail(darwin_target "linker version warning:\n${_text}")
    elseif(RUNTIME_BITCODE AND (NOT _text MATCHES "${_merging}"))
        fail(darwin_target "the runtime bitcode wasn't merged:\n${_text}")
    elseif(_text MATCHES "different target triples")
        fail(darwin_target "triple warning from the runtime merge:\n${_text}")
    endif()
endif()

if(NOT _default_sdk STREQUAL "")
    # A link to the default SDK gives it a path that differs from the default,
    # so the check works on a machine with only one SDK.
    set(_sdk "${_fixture}/sdk")
    file(CREATE_LINK "${_default_sdk}" "${_sdk}" SYMBOLIC)
    build(sysroot_target -V 3 --sysroot=${_sdk})

    if(NOT _rc EQUAL 0)
        fail(sysroot_target "ponyc exited with ${_rc}:\n${_text}")
    elseif(NOT _text MATCHES " -syslibroot ${_sdk} ")
        fail(sysroot_target "expected -syslibroot ${_sdk}:\n${_text}")
    elseif(NOT _text MATCHES " -L${_sdk}/usr/lib ")
        fail(sysroot_target "expected -L${_sdk}/usr/lib:\n${_text}")
    else()
        execute_process(
            COMMAND "${_fixture}/out/sysroot_target"
            RESULT_VARIABLE _run_rc
            OUTPUT_VARIABLE _run_out
            ERROR_VARIABLE _run_err)

        if((NOT _run_rc EQUAL 0) OR (NOT _run_out STREQUAL "linked\n"))
            fail(sysroot_target
                "the program exited with ${_run_rc} and printed '${_run_out}${_run_err}'")
        endif()
    endif()
endif()

if(NOT _default_sdk STREQUAL "")
    # The version SDKSettings.json names, padded to three components the way
    # ponyc passes it. The program's LC_BUILD_VERSION shows the same version.
    set(_settings_version "")
    if(NOT EXISTS "${_default_sdk}/SDKSettings.json")
        fail(sdk_version "${_default_sdk} has no SDKSettings.json")
    else()
        file(READ "${_default_sdk}/SDKSettings.json" _settings)
        string(JSON _settings_version ERROR_VARIABLE _json_error
            GET "${_settings}" Version)
        if(_json_error)
            fail(sdk_version
                "${_default_sdk}/SDKSettings.json has no Version: ${_json_error}")
            set(_settings_version "")
        endif()
    endif()

    if(NOT _settings_version STREQUAL "")
        string(REPLACE "." ";" _parts "${_settings_version}")
        list(APPEND _parts 0 0)
        list(SUBLIST _parts 0 3 _parts)
        list(JOIN _parts "." _expected_sdk_version)
        list(GET _parts 0 _sdk_major)
        list(GET _parts 1 _sdk_minor)

        execute_process(
            COMMAND otool -l "${_fixture}/out/default_target"
            OUTPUT_VARIABLE _load_commands
            ERROR_VARIABLE _otool_err)

        if(NOT _sdk_version STREQUAL _expected_sdk_version)
            fail(sdk_version "expected SDK version ${_expected_sdk_version} "
                "from ${_default_sdk}/SDKSettings.json, got "
                "'${_sdk_version}':\n${_default_text}")
        elseif(NOT _load_commands MATCHES " sdk ${_sdk_major}\\.${_sdk_minor}")
            fail(sdk_version "expected LC_BUILD_VERSION sdk "
                "${_sdk_major}.${_sdk_minor}:\n${_load_commands}${_otool_err}")
        endif()
    endif()

    # An SDK with the default SDK's contents and settings that name a version
    # no installed SDK has, so the link must take it from this SDK's file.
    set(_versioned_sdk "${_fixture}/versioned_sdk")
    file(MAKE_DIRECTORY "${_versioned_sdk}")
    file(CREATE_LINK "${_default_sdk}/usr" "${_versioned_sdk}/usr" SYMBOLIC)
    file(CREATE_LINK "${_default_sdk}/System" "${_versioned_sdk}/System"
        SYMBOLIC)
    file(WRITE "${_versioned_sdk}/SDKSettings.json"
        "{\"Version\":\"99.1.2\",\"MaximumDeploymentTarget\":\"99.1.99\","
        "\"CanonicalName\":\"macosx99.1\"}")
    build(versioned_sdk -V 3 --sysroot=${_versioned_sdk})

    if(NOT _rc EQUAL 0)
        fail(versioned_sdk "ponyc exited with ${_rc}:\n${_text}")
    elseif(NOT _text MATCHES " -platform_version macos [^ ]+ 99\\.1\\.2 ")
        fail(versioned_sdk "expected SDK version 99.1.2:\n${_text}")
    endif()

    # SDKs with the default SDK's contents and no usable SDKSettings.json:
    # one without the file, and one whose file doesn't parse as SDK settings.
    string(REPLACE "." "\\." _min_version_re "${_min_version}")
    foreach(_case bare_sdk bad_settings_sdk)
        set(_case_sdk "${_fixture}/${_case}")
        file(MAKE_DIRECTORY "${_case_sdk}")
        file(CREATE_LINK "${_default_sdk}/usr" "${_case_sdk}/usr" SYMBOLIC)
        file(CREATE_LINK "${_default_sdk}/System" "${_case_sdk}/System"
            SYMBOLIC)

        if(_case STREQUAL "bad_settings_sdk")
            file(WRITE "${_case_sdk}/SDKSettings.json" "{}")
        endif()

        build(${_case} -V 3 --sysroot=${_case_sdk})

        # Only a file that doesn't parse gets a warning; a missing file is
        # an ordinary SDK layout.
        string(FIND "${_text}" "SDKSettings.json is not valid" _warned)

        if(NOT _rc EQUAL 0)
            fail(${_case} "ponyc exited with ${_rc}:\n${_text}")
        elseif(NOT _text MATCHES
            " -platform_version macos ${_min_version_re} ${_min_version_re} ")
            fail(${_case}
                "expected the SDK version to be ${_min_version}:\n${_text}")
        elseif((_case STREQUAL "bad_settings_sdk") AND (_warned EQUAL -1))
            fail(${_case} "expected an invalid-settings warning:\n${_text}")
        elseif((_case STREQUAL "bare_sdk") AND (NOT _warned EQUAL -1))
            fail(${_case} "unexpected invalid-settings warning:\n${_text}")
        endif()
    endforeach()
endif()

file(MAKE_DIRECTORY "${_fixture}/notsdk")
build(not_sdk_sysroot --sysroot=${_fixture}/notsdk)

if(_rc EQUAL 0)
    fail(not_sdk_sysroot "ponyc accepted a sysroot that is not an SDK:\n${_text}")
elseif(NOT _text MATCHES "is not a macOS SDK: it has no usr/lib directory")
    fail(not_sdk_sysroot "expected the not-an-SDK error:\n${_text}")
endif()

if(NOT _failures STREQUAL "")
    message(FATAL_ERROR "macOS link checks failed:${_failures}")
endif()
