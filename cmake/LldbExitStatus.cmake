include_guard(GLOBAL)

# Set rc_var to the test binary's exit status from lldb's
# "Process N exited with status = S" line in output. Leave rc_var unchanged
# when output has no such line: the binary never ran, or lldb stopped it on a
# crash. When output holds more than one such line, use the last: lldb prints
# its line after anything the binary printed to the same stream.
#
# S can be negative. Windows lldb prints a PonyTest failure, which exits with
# -1, as "status = -1 (0xffffffff)".
function(pony_lldb_exit_status output rc_var)
    string(REGEX MATCHALL "Process [0-9]+ exited with status = -?[0-9]+"
        _lines "${output}")
    if(_lines)
        list(GET _lines -1 _last)
        string(REGEX MATCH "-?[0-9]+$" _status "${_last}")
        set(${rc_var} "${_status}" PARENT_SCOPE)
    endif()
endfunction()
