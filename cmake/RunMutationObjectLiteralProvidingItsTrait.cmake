# Compiles test/mutation-object-literal-providing-its-trait with --mutate and
# checks the mutants listed for its own files: get's operators and return, once,
# for _Donor, where get is written, and the print call in Main. _Holder and the
# object literal's class, which takes get's body after _Donor's check, both run
# that one get. _Signature marks its declaration of get \nomutate\, but that
# declaration has no code, so a copy of the program without the mark must list
# the same mutants.
#
# Inputs: COMPILER, OUTPUT, TEST_SRC.

file(REMOVE_RECURSE "${OUTPUT}")
file(MAKE_DIRECTORY "${OUTPUT}")

execute_process(
    COMMAND "${COMPILER}" --mutate -b literal --output "${OUTPUT}" "${TEST_SRC}"
    RESULT_VARIABLE _rc
    OUTPUT_VARIABLE _out
    ERROR_VARIABLE _err
    TIMEOUT 120
)
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "failed to compile: ${_rc}\n${_out}\n${_err}")
endif()

file(READ "${OUTPUT}/literal.mutants.json" _json)
string(JSON _count LENGTH "${_json}" mutants)
math(EXPR _last "${_count} - 1")

file(TO_CMAKE_PATH "${TEST_SRC}" _src)
set(_actual "")
foreach(_index RANGE 0 ${_last})
    string(JSON _file GET "${_json}" mutants ${_index} file)
    file(TO_CMAKE_PATH "${_file}" _file)
    string(FIND "${_file}" "${_src}/" _at)
    if(NOT _at EQUAL 0)
        continue()
    endif()
    get_filename_component(_name "${_file}" NAME)
    foreach(_key line column category original replacement type)
        string(JSON _${_key} GET "${_json}" mutants ${_index} ${_key})
    endforeach()
    list(APPEND _actual
        "${_name}:${_line}:${_column} ${_category} ${_original}->${_replacement} ${_type}")
endforeach()
list(SORT _actual)

set(_expected
    "_donor.pony:5:28 aor add->mul _Donor"
    "_donor.pony:5:28 aor add->sub _Donor"
    "_donor.pony:5:28 cr rhs->n->n+1 _Donor"
    "_donor.pony:5:28 cr rhs->n->n-1 _Donor"
    "_donor.pony:5:28 rvr return->0 _Donor"
    "_donor.pony:5:28 rvr return->1 _Donor"
    "_donor.pony:5:28 uoi result->complement _Donor"
    "_donor.pony:5:28 uoi result->neg _Donor"
    "main.pony:3:13 vcr call->remove Main")
list(SORT _expected)

if(NOT _actual STREQUAL _expected)
    string(REPLACE ";" "\n  " _a "${_actual}")
    string(REPLACE ";" "\n  " _e "${_expected}")
    message(FATAL_ERROR "mutants differ\nexpected:\n  ${_e}\nactual:\n  ${_a}")
endif()

# The same program with get's signature unmarked lists the same mutants.
set(_variant "${OUTPUT}/unmarked-src")
file(MAKE_DIRECTORY "${_variant}")
file(GLOB _sources "${TEST_SRC}/*.pony")
foreach(_source ${_sources})
    get_filename_component(_name "${_source}" NAME)
    file(READ "${_source}" _text)
    string(REPLACE "fun \\nomutate\\ get" "fun get" _text "${_text}")
    file(WRITE "${_variant}/${_name}" "${_text}")
endforeach()

execute_process(
    COMMAND "${COMPILER}" --mutate -b unmarked --output "${OUTPUT}" "${_variant}"
    RESULT_VARIABLE _rc
    OUTPUT_VARIABLE _out
    ERROR_VARIABLE _err
    TIMEOUT 120
)
if(NOT _rc EQUAL 0)
    message(FATAL_ERROR "failed to compile the unmarked copy: ${_rc}\n${_out}\n${_err}")
endif()

file(READ "${OUTPUT}/unmarked.mutants.json" _json)
string(JSON _count LENGTH "${_json}" mutants)
math(EXPR _last "${_count} - 1")
set(_unmarked "")
foreach(_index RANGE 0 ${_last})
    string(JSON _file GET "${_json}" mutants ${_index} file)
    get_filename_component(_name "${_file}" NAME)
    if(NOT _name STREQUAL "_donor.pony")
        continue()
    endif()
    foreach(_key line column category original replacement type)
        string(JSON _${_key} GET "${_json}" mutants ${_index} ${_key})
    endforeach()
    list(APPEND _unmarked
        "${_name}:${_line}:${_column} ${_category} ${_original}->${_replacement} ${_type}")
endforeach()
list(SORT _unmarked)
list(FILTER _expected INCLUDE REGEX "^_donor.pony")

if(NOT _unmarked STREQUAL _expected)
    string(REPLACE ";" "\n  " _a "${_unmarked}")
    string(REPLACE ";" "\n  " _e "${_expected}")
    message(FATAL_ERROR "unmarked copy differs\nexpected:\n  ${_e}\nactual:\n  ${_a}")
endif()
