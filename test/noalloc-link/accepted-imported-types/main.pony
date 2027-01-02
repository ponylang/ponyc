// The matched types are from another package. In ThinLTO, LLVM drops the
// contents of their descriptors before the linker can leave out a case that
// depends on a trait. In each \noalloc\ method, the second object only goes to
// Keeper in a case that can't run, or in a method of a type that the matched
// value can't have.

use "shapes"

primitive Calls
  fun \noalloc\ by_trait(c: Bool): U64 =>
    _by_trait(if c then Box(1) else Box(2) end, Box(20))

  fun \noalloc\ by_class(c: Bool): U64 =>
    _by_trait(if c then MarkedBox(1) else MarkedBox(2) end, Box(20))

  // This one doesn't need the contents of a descriptor.
  fun \noalloc\ primitive_value(): U64 => _by_trait(NoShape, Box(20))

  fun \noalloc\ later_case(c: Bool): U64 =>
    _adds(if c then AddsField(1) else Box(2) end, Box(20))

  fun _by_trait(k: (Marked box | Box box | NoShape | AddsKept box),
    arg: Box box): U64
  =>
    match k
    | let a: Adds box => Keeper(arg)
    | let m: Marked box => m.mark() + arg.n
    | let b: Box box => b.n + arg.n
    else
      arg.n
    end

  fun _adds(k: (Adds box | Box box), arg: Box box): U64 =>
    match k
    | let a: Adds box => a.add(arg, 1)
    | let b: Box box => b.n + arg.n
    end

  fun kept(): U64 =>
    _by_trait(AddsKept, Box(1)) + _adds(AddsKept, Box(1))

actor Main
  new create(env: Env) =>
    let no = env.args.size() > 100
    env.out.print("by_trait " + Calls.by_trait(no).string() + " " +
      Calls.by_trait(not no).string())
    env.out.print("by_class " + Calls.by_class(no).string() + " " +
      Calls.by_class(not no).string())
    env.out.print("primitive_value " + Calls.primitive_value().string())
    env.out.print("later_case " + Calls.later_case(no).string() + " " +
      Calls.later_case(not no).string())
    env.out.print("kept " + Calls.kept().string())
