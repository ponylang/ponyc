# The triple recorded for the Pony runtime has to name the C library the
# runtime is built for: ponyc compares a --triple target with it to tell a
# cross build from a native one (is_cross_build in genopt.cc), and matches a
# runtime to a target by it. Compilers don't always report it.

# Makes a Linux triple name its C library. `has_features_h` and `is_glibc`
# are the results of compiling against the C library: whether features.h
# compiles, and whether it defines __GLIBC__. Without features.h there is
# nothing to go by, and the triple stays as it is.
function(pony_linux_triple_with_libc out triple has_features_h is_glibc)
    if(has_features_h AND NOT is_glibc)
        # LLVM's default triple names glibc on most musl hosts.
        if(triple MATCHES "-gnu")
            string(REGEX REPLACE
                "-gnu((eabihf|eabi|x32|abi64|abin32|f32|sf)?)$" "-musl\\1"
                triple "${triple}")
        elseif(NOT triple MATCHES "musl")
            # A triple with no environment, such as x86_64-redhat-linux.
            string(APPEND triple "-musl")
        endif()
    elseif(has_features_h AND is_glibc AND triple MATCHES "-linux$")
        # On a glibc host, some compilers report a triple with no
        # environment, such as x86_64-redhat-linux.
        string(APPEND triple "-gnu")
    endif()

    set(${out} "${triple}" PARENT_SCOPE)
endfunction()

# Whether a triple names a soft-float ARM environment that a hard-float
# compiler can report, such as Red Hat's armv7hl-redhat-linux-gnueabi. LLVM
# corrects only SUSE's.
function(pony_triple_may_hide_hard_float out triple)
    if(triple MATCHES "eabi$")
        set(${out} TRUE PARENT_SCOPE)
    else()
        set(${out} FALSE PARENT_SCOPE)
    endif()
endfunction()
