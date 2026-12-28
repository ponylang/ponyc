## Use all other branches of an `iftype` to find the type of a number literal

A number literal in a branch of an `iftype` can take its type from the other branches. In a chain with `elseif`, the last `elseif` and the `else` got their types first, without looking at the branches before them. So moving a branch could change the type of the literal, or turn a valid program into an error. Now a literal takes its type from all the other branches, in any order.

In three cases your program still compiles, but the literal has another type than before. Check these first.

The first one is an operand of `is` or `isnt`. If the branches have more than one number type, the literal takes the type of the other operand:

```pony
primitive P
  fun is_one[A: Any val](n: U8): Bool =>
    n is iftype A <: U8 then U8(0) elseif A <: U16 then 1 else U16(0) end
```

The `1` was a `U16`, so `P.is_one[U16](1)` was always `false`. Now it's a `U8` and the result is `true`. Write `U16(1)` if you want the old type.

The second one is a tuple that has a literal in it. It doesn't give a type to the literals in the other branches anymore:

```pony
fun f[A: Any val](c: Bool): Any val =>
  if c then
    iftype A <: U8 then (1, U8(0))
    elseif A <: U16 then (U16(9), 2)
    else ("s", U8(7))
    end
  else
    (U32(5), U8(6))
  end
```

The `1` was a `U16`, from the `(U16(9), 2)`. Now it's a `U32`, from the `else` of the `if`. Write `U16(1)` if you want the old type. If there is no other place that the type can come from, you get an error.

The third one is a branch with a trait like `Real[U8] val`. A literal in another branch took the type `U8` from it. The trait isn't a number type, so now it gives the literal nothing. The type comes from one of the other branches, from an outer `iftype`, or from the other operand of an `is`:

```pony
fun f[A: Any val](x: Real[U8] val): Any val =>
  iftype A <: U8 then
    U16(0)
  else
    iftype A <: U32 then x else 1 end
  end
```

Here the `1` was a `U8` and now it's a `U16`. Write `U8(1)` if you want the old type. If nothing else gives it a type, you get an error and have to write the type.

A branch whose type can't be used outside of the `iftype` gives nothing either. That's the case for a union if one of its members can't be used outside. In a tuple, the other elements still give their types.

If the other branches have more than one number type and nothing else decides, you now get an error in every order, like "Multiple possible types for literal" or "could not infer literal type, no valid types found". This compiled before:

```pony
fun f[A: Any val](): Any val =>
  iftype A <: U8 then
    U8(0)
  elseif A <: U16 then
    1
  else
    U16(0)
  end
```

Now you have to write the type:

```pony
fun f[A: Any val](): Any val =>
  iftype A <: U8 then
    U8(0)
  elseif A <: U16 then
    U16(1)
  else
    U16(0)
  end
```

A type parameter and its constraint are two types here. If one branch is an `N`, with `N: U8`, and another one is a `U8`, you have to write the type of a literal in a third branch, unless something else decides. An array with such an `iftype` in it can't choose between array types, even if only one of them fits. This compiled before, and now you have to write `U8(1)`:

```pony
fun f[A: Any val, N: U8](n: N): (Array[String] | Array[U8]) =>
  [iftype A <: U8 then n elseif A <: U16 then 1 else U8(2) end]
```

A branch only counts if its value is a number. An `Any val` used to count as every number type, so a literal next to an `Any val` and a `U16` was an error in one order and a `U16` in another. Now it's always a `U16`.

Two kinds of programs that worked in 0.78.2 are errors as well. The first one has an `if` in a branch, and one side of the `if` has a type that can't be used outside of the `iftype`:

```pony
interface val Marker
interface val Tiny
  fun tiny(): U8
class val Only[T: Tiny]
  new val create() => None

primitive P
  fun f[T: Any val](c: Bool): (U8 | U16 | Marker) =>
    iftype T <: String then
      1
    elseif T <: Tiny then
      if c then Only[T] else U16(3) end
    else
      None
    end
```

Write `U16(1)` instead of `1` here. The second one is a call with a tuple, where the type of the parameter has a type parameter with a default in it:

```pony
class C[A: (U8 | String)]
  fun t[X: Any val, Y: Any val = U16](x: (X, (Y | A))) => None
  fun f(a: A) =>
    t(iftype A <: U8 then ("s", a) else ("s", 1) end)
```

The `1` takes the `U8` from the other tuple, and that doesn't fit the parameter. Write the type arguments, like `t[String, U16](...)`.
