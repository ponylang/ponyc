# Compiles test/mutation-object-literal-providing-its-trait with --mutate and
# checks the mutants listed for its own files: get's operators and return, once,
# for _Donor, where get is written, and the print call in Main. _Holder and the
# object literal's class, which takes get's body after _Donor's check, both run
# that one get.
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
