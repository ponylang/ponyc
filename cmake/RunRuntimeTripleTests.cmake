# ctest wrapper: check the corrections that make the recorded runtime triple
# name its C library (cmake/RuntimeTriple.cmake). The functions take the
# results of the compiler probes as arguments, so the cases for every kind of
# host run on any host.
#
# Args (passed with -D): MODULE (the path of RuntimeTriple.cmake).

include("${MODULE}")

function(expect_libc triple has_features_h is_glibc expected)
    pony_linux_triple_with_libc(_got "${triple}" "${has_features_h}"
        "${is_glibc}")
    if(NOT _got STREQUAL expected)
        message(SEND_ERROR
            "'${triple}' (features.h ${has_features_h}, glibc ${is_glibc}): "
            "expected '${expected}', got '${_got}'")
    endif()
endfunction()

# A glibc host: a triple with no environment gets one, and others stay.
expect_libc("x86_64-redhat-linux" TRUE TRUE "x86_64-redhat-linux-gnu")
expect_libc("aarch64-suse-linux" TRUE TRUE "aarch64-suse-linux-gnu")
expect_libc("x86_64-linux" TRUE TRUE "x86_64-linux-gnu")
expect_libc("x86_64-linux-gnu" TRUE TRUE "x86_64-linux-gnu")
expect_libc("x86_64-unknown-linux-gnu" TRUE TRUE "x86_64-unknown-linux-gnu")
expect_libc("armv7hl-redhat-linux-gnueabi" TRUE TRUE
    "armv7hl-redhat-linux-gnueabi")
# uClibc defines __GLIBC__ and names itself.
expect_libc("x86_64-buildroot-linux-uclibc" TRUE TRUE
    "x86_64-buildroot-linux-uclibc")

# A musl host: a glibc name becomes the musl one, and a triple with no
# environment gets musl.
expect_libc("x86_64-unknown-linux-gnu" TRUE FALSE "x86_64-unknown-linux-musl")
expect_libc("armv7l-unknown-linux-gnueabihf" TRUE FALSE
    "armv7l-unknown-linux-musleabihf")
expect_libc("x86_64-redhat-linux" TRUE FALSE "x86_64-redhat-linux-musl")
expect_libc("x86_64-alpine-linux-musl" TRUE FALSE "x86_64-alpine-linux-musl")

# No features.h: nothing says which C library it is.
expect_libc("x86_64-redhat-linux" FALSE FALSE "x86_64-redhat-linux")
expect_libc("x86_64-unknown-linux-gnu" FALSE FALSE "x86_64-unknown-linux-gnu")

function(expect_hard_float_check triple expected)
    pony_triple_may_hide_hard_float(_got "${triple}")
    if((_got AND NOT expected) OR (expected AND NOT _got))
        message(SEND_ERROR
            "'${triple}': expected a hard-float check ${expected}, got ${_got}")
    endif()
endfunction()

expect_hard_float_check("armv7hl-redhat-linux-gnueabi" TRUE)
expect_hard_float_check("arm-linux-musleabi" TRUE)
expect_hard_float_check("armv7l-unknown-linux-gnueabihf" FALSE)
expect_hard_float_check("x86_64-redhat-linux-gnu" FALSE)
