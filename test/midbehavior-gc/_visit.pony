// Reading the array keeps the call from being the last thing that a visit does.
// An optimized build has to make a jump of a call like that, so that deep
// recursion doesn't overflow the stack. If the arguments don't fit in
// registers, it can't, and it calls the copy of the method that doesn't
// collect. This test would fail then. How many arguments fit depends on the
// platform.
interface \nodoc\ val _Visit
  fun apply(main: Main ref, depth: U64, seed: U64, collecting: Bool)

primitive \nodoc\ _First is _Visit
  fun \noinline\ apply(
    main: Main ref, depth: U64, seed: U64, collecting: Bool)
  =>
    let saved = Array[U64].init(seed, 1)
    main._descend(depth, seed, collecting)
    try
      if saved(0)? != seed then @pony_exitcode(104) end
    else
      @pony_exitcode(105)
    end

primitive \nodoc\ _Second is _Visit
  fun \noinline\ apply(
    main: Main ref, depth: U64, seed: U64, collecting: Bool)
  =>
    let saved = Array[U64].init(seed, 1)
    main._descend(depth, seed, collecting)
    try
      if saved(0)? != seed then @pony_exitcode(104) end
    else
      @pony_exitcode(105)
    end
