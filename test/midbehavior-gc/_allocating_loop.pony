actor \nodoc\ _AllocatingLoop
  let _kept: _Triple = _Triple(0)

  new create() => _run(100_000)

  be _run(n: U64) =>
    // The heap is under the collection threshold when the loop starts, and
    // the loop calls the runtime only to allocate. The loop allocates far past
    // that threshold, so the behavior has to collect before it ends. The
    // identity comparison with `_kept` uses each new object. Without it, the
    // compiler can remove the allocation, and the mode then tests nothing.
    var matches: U64 = 0
    var i: U64 = 0
    while i < n do
      i = i + 1
      let triple = _Triple(i)
      if triple is _kept then matches = matches + 1 end
    end
    if matches != 0 then @pony_exitcode(46) end

class \nodoc\ val _Triple
  let a: U64
  let b: U64
  let c: U64

  new val create(a': U64) =>
    a = a'
    b = a' + 1
    c = a' + 2
