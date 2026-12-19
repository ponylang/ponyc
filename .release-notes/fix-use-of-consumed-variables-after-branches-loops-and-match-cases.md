## Fix use of consumed variables after branches, loops, and `match` guards and patterns

The compiler accepted some programs that use a variable after consuming it. If code consumed a variable inside a branch and then reassigned it on only some paths, code after the branch could still use it. If a loop body consumed a variable and reassigned it on only some paths, the next pass through the loop could use the consumed value. A `match` guard or value pattern could consume a variable, and a later case or the `else` clause could still use it. In each case, a program could keep two `iso` references to one object, or change a `String val`.

```pony
if a then
  if a then keep = consume x end
  if b then x = recover String end end
end
x.append("more")
```

```pony
while n < 2 do
  n = n + 1
  keep = consume y
  if d then y = recover String end end
end
```

```pony
match U8(1)
| let q: U8 if (sink.take(consume x); false) => recover String end
else
  consume x
end
```

These programs are now rejected, with `can't use a consumed local or field in an expression` or `identifier 'y' is consumed when the loop exits`.

The same change fixes some false errors about constructors. A constructor no longer gets `field left undefined in constructor` when it assigns a field in a `repeat` loop's condition, in a `repeat` loop's body before a `continue`, in the body of a `try` that can't raise an error and has a `then` clause, or in every case of an exhaustive `match` that sits inside another expression, such as a branch of an `if`. The `field left undefined in constructor` error now has a note that points at the constructor. Before, the compiler reported a separate error at the constructor.
