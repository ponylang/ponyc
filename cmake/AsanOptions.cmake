# Put the build's AddressSanitizer defaults in front of the caller's
# ASAN_OPTIONS. AddressSanitizer uses the last value of an option, so a value
# the caller sets overrides a default. The tests get the same order from the
# ENVIRONMENT_MODIFICATION property in CMakeLists.txt.
function(pony_prepend_asan_options _defaults)
    if("$ENV{ASAN_OPTIONS}" STREQUAL "")
        set(ENV{ASAN_OPTIONS} "${_defaults}")
    else()
        set(ENV{ASAN_OPTIONS} "${_defaults}:$ENV{ASAN_OPTIONS}")
    endif()
endfunction()
