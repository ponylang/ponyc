use @pony_exitcode[None](code: I32)
use @char_is_as_in_c_libraries[I32]()
use @math_sets_errno[I32](x: F64)
use @branch_tracking_is_the_systems[I32]()
use @stack_protector_is_the_systems[I32]()
use @has_target_macros[I32]() if osx
use @runs_blocks[I32]() if osx

actor Main
  new create(env: Env) =>
    if @char_is_as_in_c_libraries() == 0 then @pony_exitcode(1) end
    ifdef osx then
      if @has_target_macros() == 0 then @pony_exitcode(2) end
      if @runs_blocks() == 0 then @pony_exitcode(3) end
    end
    if @math_sets_errno(-1) == 0 then @pony_exitcode(4) end
    if @branch_tracking_is_the_systems() == 0 then @pony_exitcode(5) end
    if @stack_protector_is_the_systems() == 0 then @pony_exitcode(6) end
