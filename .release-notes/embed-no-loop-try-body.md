## Reject constructing an `embed` field in a loop body or a `try`

An `embed` field is stored inline and constructed in place, so it can be constructed only once. Earlier versions of `ponyc` let a loop body or a `try` expression construct one, including a `break` value inside a `try` in a loop body. A loop body that ran twice constructed the field twice at the same address, and a `try` body could construct it and then raise an error, so the `else` clause constructed it again. The second construction overwrote an object that code could already hold, which changed its `let` fields and skipped its `_final`:

```pony
class Holder
  embed item: Item
  new create(saved: Array[Item box]) =>
    var i: U64 = 0
    item = while i < 2 do
      i = i + 1
      Item(i, saved) // both runs construct item at the same address
    else
      Item(99, saved)
    end
```

Each of these is now a compile error, `an embedded field must be assigned using a constructor`, with one of these reasons: `a loop body can run more than once, so it can't construct an embedded field`, `a try expression can't construct an embedded field`, or `a break value inside a try can't construct an embedded field`. A loop can still construct an `embed` field in a `break` value outside a `try`, or in its `else` clause, because each of those runs at most once:

```pony
    item = while i < 2 do
      i = i + 1
      if i == 2 then break Item(i, saved) end
      continue
    else
      Item(99, saved)
    end
```

To construct one from a value that can fail, compute the value first and then construct the field with a direct constructor call, such as `let n = try foo()? else 0 end` followed by `item = Item(n)`. You can also make the field a `let` instead of an `embed`.
