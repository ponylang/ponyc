"""
Store of a reference into a new struct, by a method of another package.

Outside its constructor, a store of a reference into a struct calls
ponyint_gc_native_store, in case the struct isn't in memory that Pony
allocated. A new struct doesn't need that check, but Holder.set is in another
package. So ponyc can only see that the struct is new after the inliner has
inlined Holder.set at link time. If the check stays, it also keeps the struct on
the heap.

200M structs and 200M calls of Holder.set per run. Without the optimization,
this takes orders of magnitude longer.
"""
use "lib"

actor Main
  new create(env: Env) =>
    let odd = Payload(1)
    let even = Payload(2)
    var sum: U64 = 0
    var i: U64 = 0
    while i < 200_000_000 do
      let holder: Holder = Holder(even)
      holder.set(if (i and 1) == 0 then even else odd end)
      sum = sum + holder.payload.x
      i = i + 1
    end
    env.out.print(sum.string())
