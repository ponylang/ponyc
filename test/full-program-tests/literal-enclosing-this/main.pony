// A literal in a box method takes types with the `this` of that method, and
// also has a `this` of its own.
use "collections"

use @pony_exitcode[None](code: I32)

interface box I[R]
  fun box get(): R

class S
  var v: U64
  new create(v': U64) => v = v'

class V is I[S val]
  let s: S val
  new val create(s': S val) => s = s'
  fun box get(): S val => s

class C
  embed _l: List[S] = List[S]

  new create() =>
    for v in [as U64: 1; 2; 3].values() do _l.push(S(v)) end

  // The lambda's parameters and result are inferred from types with `this`.
  fun box count(f: {(this->S): Bool} box): USize =>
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

  fun box id(): {(this->S ref): this->S ref} => {(s) => s}

  fun box bare(): @{(this->S ref): U64} => @{(s) => s.v}

  // Each value has `this` in a type argument, or in the literal's type.
  fun box captured[X: I[this->S box] #read](x: X, a: Array[this->S ref] ref)
    : U64
  =>
    let part = x~get()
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

  // The compiler must not compile the innermost lambda once for each combination
  // of what each lambda's own `this` can be.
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

actor Main
  new create(env: Env) =>
    let c: C ref = C
    let v: C val = recover C end
    let x: V val = V(recover S(5) end)

    if c.inferred() != 2663 then
      @pony_exitcode(1)
    elseif v.inferred() != 2663 then
      @pony_exitcode(2)
    end

    let s: S ref = S(1)
    let same: S ref = c.id()(s)
    same.v = 7
    let sv: S val = recover S(4) end

    if s.v != 7 then
      @pony_exitcode(3)
    elseif v.id()(sv) isnt sv then
      @pony_exitcode(4)
    elseif (c.bare())(s) != 7 then
      @pony_exitcode(5)
    elseif (v.bare())(sv) != 4 then
      @pony_exitcode(6)
    end

    // The sum is 5 + 7 + 7, and the first is 7.
    if c.captured[V val](x, [s; s]) != 2652 then
      @pony_exitcode(7)
    // The sum is 5 + 4, and the first is 4.
    elseif v.captured[V val](x, [sv]) != 1351 then
      @pony_exitcode(8)
    elseif (c.deep() + v.deep()) != 6 then
      @pony_exitcode(9)
    end
