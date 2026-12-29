use "../nested"

primitive ThirdPkgOp is NestedOp
  fun run(b: NestedBox): U64 => b.n + 9

primitive ImportMidOp is MidOp
  fun mid(n: U64): U64 => NestedRun(NestedOp1, NestedBox(n))
