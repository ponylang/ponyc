// Before LTO, the call in Each.fold could run each of the lambdas in Folds, and
// one of them allocates. LTO finds out that the \noalloc\ methods in main.pony
// only run their own lambdas.
type Combine is {(U64, U64): U64} val

primitive Each
  fun fold(n: U64, f: Combine): U64 =>
    var sum: U64 = 0
    var i: U64 = 0
    while i < n do
      sum = f(sum, i = i + 1)
    end
    sum

primitive Folds
  fun allocating(): Array[Combine] =>
    [ as Combine:
      {(s, x) => s + (x * 2) }
      {(s, x) => (s * 2) + x }
      {(s, x) => s.max(x) }
      {(s, x) => s.min(x) }
      {(s, x) => s + Array[U64].init(x, x.usize() + 9).size().u64() } ]
