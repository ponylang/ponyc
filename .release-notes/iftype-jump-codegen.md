## Fix compiler crash when a generic iftype branch jumps away

Previously, the compiler could crash with a segmentation fault or fail LLVM IR verification when instantiating a generic method or type whose `iftype` expression jumped away (with `return`, `break`, `continue`, or `error`) on the selected branch while another branch produced a value. That crash affected `if`, `while`, and `repeat` conditions and branches; `match` scrutinees, patterns, and guards; `try` `then` clauses and `with` blocks; `return` and `break` operands; unary operators (`not`, `-`), identity comparisons (`is`, `isnt`), and `digestof`; field, tuple, and `addressof` targets; method and FFI call receivers and arguments; and constructors and actor behaviors.

For example, the following program now compiles and runs instead of crashing the compiler:

```pony
actor Main
  fun f[A](): USize =>
    if (iftype A <: U32 then return USize(2) else true end) then
      USize(0)
    else
      USize(1)
    end

  new create(env: Env) =>
    f[U32]()
```
