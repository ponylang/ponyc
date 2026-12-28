use "../nested"

// ThinLTO imports NestedRun into this package. LTO can inline what it calls only
// if that is in this package too.
primitive ImportOp is NestedOp
  fun run(b: NestedBox): U64 => b.n + 6

primitive ImportJob is NestedJob
  fun job(n: U64): U64 => NestedRun(ImportOp, NestedBox(n))
