use @pony_exitcode[None](code: I32)

// A partial method in a method group can take its error from another method of
// the group. count's default calls the U8 specialization and adds 1 to its
// result. pick's U8 specialization calls the default and adds 1 to its result.
// Each callee raises an error when `fail` is true. Expects exit code 3: 1 for
// each sum that is 42, and 1 when both calls with `fail` raise an error.
primitive P
  fun count[T: Any val](fail: Bool): I32 ? => count[U8](fail)? + 1
  fun count[T: Any val](fail: Bool): I32 iftype T <: U8 ? =>
    if fail then error end
    41

  fun pick[T: Any val](fail: Bool): I32 ? =>
    if fail then error end
    41
  fun pick[T: Any val](fail: Bool): I32 iftype T <: U8 ? =>
    pick[U16](fail)? + 1

actor Main
  new create(env: Env) =>
    var code: I32 = 0
    try
      if P.count[U16](false)? == 42 then code = code + 1 end
      if P.pick[U8](false)? == 42 then code = code + 1 end
    end
    let count_failed = try P.count[U16](true)?; false else true end
    let pick_failed = try P.pick[U8](true)?; false else true end
    if count_failed and pick_failed then code = code + 1 end
    @pony_exitcode(code)
