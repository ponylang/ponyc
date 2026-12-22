use @pony_exitcode[None](code: I32)

type _Pair is (U64, U64)
type _Triple is (U64, U64, U64)
type _With[A] is (A, U64)
type _Outer is (_Pair, U8)

class _Holder[A: Any val]
  let _a: A

  new create(a: A) =>
    _a = a

  fun is_pair(p: (U64, U64)): Bool =>
    (_a is p) and (p is _a)

actor Main
  new create(env: Env) =>
    let n = env.args.size().u64()
    let alias: _Pair = (n, 2)
    let generic: _With[U64] = (n, 2)
    let plain: (U64, U64) = (n, 2)
    let other: (U64, U64) = (n, 3)

    // Equal values, with an alias on one side or a different alias on each.
    if (alias isnt plain) or (plain isnt alias) then return end
    if (generic isnt plain) or (generic isnt alias) then return end
    if not _Holder[_Pair](alias).is_pair(plain) then return end

    // Different values.
    if (alias is other) or (other is alias) then return end
    if _Holder[_Pair](alias).is_pair(other) then return end

    // The alias is an element of a tuple.
    let outer_alias: (_Pair, U8) = (alias, 1)
    let outer_plain: ((U64, U64), U8) = (plain, 1)
    let outer_other: ((U64, U64), U8) = (other, 1)

    if (outer_alias isnt outer_plain) or (outer_plain isnt outer_alias) then
      return
    end

    if (outer_alias is outer_other) or (outer_other is outer_alias) then
      return
    end

    // The larger tuple has an alias too.
    let outer: _Outer = (alias, 1)

    if (outer isnt outer_plain) or (outer_plain isnt outer) then return end
    if (outer is outer_other) or (outer_other is outer) then return end

    // Tuples of different sizes. `four` has as many elements as a type alias
    // reference has AST children (type_alias_ref in treecheckdef.h). Code that
    // counts the children of the alias takes the two for the same size.
    let triple: _Triple = (n, 2, 3)
    let four: (U64, U64, U64, U64) = (n, 2, 3, 4)

    if (alias is triple) or (triple is alias) then return end
    if (alias is four) or (four is alias) then return end
    if (triple is plain) or (plain is triple) then return end

    // The outer tuples have the same size, but their first elements are tuples
    // of different sizes.
    let outer_triple: (_Triple, U8) = (triple, 1)

    if (outer_alias is outer_triple) or (outer_triple is outer_alias) then
      return
    end

    @pony_exitcode(1)
