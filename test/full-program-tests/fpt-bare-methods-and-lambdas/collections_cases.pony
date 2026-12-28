use "collections"

interface box BM27I[R]
  fun box get_bm27(): R

class BM27S
  var v: U64
  new create(v': U64) => v = v'

class BM27V is BM27I[BM27S val]
  let s: BM27S val
  new val create(s': BM27S val) => s = s'
  fun box get_bm27(): BM27S val => s

class BM27C
  embed _l: List[BM27S] = List[BM27S]

  new create() =>
    for v in [as U64: 1; 2; 3].values() do _l.push(BM27S(v)) end

  fun box count(f: {(this->BM27S): Bool} box): USize =>
    var n: USize = 0
    for s in _l.values() do if f(s) then n = n + 1 end end
    n

  fun box inferred(): U64 =>
    let more = _l.filter({(s) => s.v > 1}).size().u64()
    let sum = _l.fold[U64]({(acc, s) => acc + s.v}, 0)
    let doubled = _l.map[U64]({(s) => s.v * 2})
    let last = try doubled(2)? else 0 end
    (more * 1000) + (sum * 100) + (last * 10) +
      count({(s) => s.v > 0}).u64()

  fun box id(): {(this->BM27S ref): this->BM27S ref} => {(s) => s}

  fun box bare(): @{(this->BM27S ref): U64} => @{(s) => s.v}

  fun box captured[X: BM27I[this->BM27S box] #read](
    x: X,
    a: Array[this->BM27S ref] ref)
    : U64
  =>
    let part = x~get_bm27()
    let size = {()(a): USize => a.size()}
    let first =
      {ref()(it = a.values()): U64 => try it.next()?.v else 0 end}
    let sum = object
      fun apply(): U64 =>
        var n = part().v
        for s in a.values() do n = n + s.v end
        n
      end
    let nested =
      {ref()(sum, first): U64 => sum() + {ref()(first): U64 => first()}()}
    let again = part~apply()
    (nested() * 100) + (again().v * 10) + size().u64()

  fun box deep(): USize =>
    let l = _l
    {()(l): USize => {()(l): USize => {()(l): USize =>
      {()(l): USize => {()(l): USize => {()(l): USize =>
        {()(l): USize => {()(l): USize => {()(l): USize =>
          {()(l): USize => {()(l): USize => {()(l): USize =>
            {()(l): USize => {()(l): USize => {()(l): USize =>
              {()(l): USize =>
                l.size()
    }()}()}()}()}()}()}()}()}()}()}()}()}()}()}()}()

class BM27Main
  new create(runner: _Runner, idx: USize) =>
    var fail: I32 = 0
    let c: BM27C ref = BM27C
    let v: BM27C val = recover BM27C end
    let x: BM27V val = BM27V(recover BM27S(5) end)

    if c.inferred() != 2663 then
      fail = 1
    elseif v.inferred() != 2663 then
      fail = 2
    end

    let s: BM27S ref = BM27S(1)
    let same: BM27S ref = c.id()(s)
    same.v = 7
    let sv: BM27S val = recover BM27S(4) end

    if s.v != 7 then
      if fail == 0 then fail = 3 end
    elseif v.id()(sv) isnt sv then
      if fail == 0 then fail = 4 end
    elseif (c.bare())(s) != 7 then
      if fail == 0 then fail = 5 end
    elseif (v.bare())(sv) != 4 then
      if fail == 0 then fail = 6 end
    end

    if c.captured[BM27V val](x, [s; s]) != 2652 then
      if fail == 0 then fail = 7 end
    elseif v.captured[BM27V val](x, [sv]) != 1351 then
      if fail == 0 then fail = 8 end
    elseif (c.deep() + v.deep()) != 6 then
      if fail == 0 then fail = 9 end
    end
    runner.done(idx, fail == 0, "failed check " + fail.string())
