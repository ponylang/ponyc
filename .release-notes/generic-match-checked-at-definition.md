## Check a generic `match` or `as` where it's written

A capability doesn't exist at run time, so a `match` can't tell a `String ref` from a `String val`. In a generic method, a case can be fine for one type argument and unsafe for another. `ponyc` used to leave out a case that was unsafe for the type argument without telling you, so a value that you expected it to take went somewhere else, or the program crashed. `ponyc` now checks each `match` and `as` in a generic method for every type argument that its type parameters allow, and gives the error where you write the case. `ponyc --pass=expr` and `pony-lsp` show it too, and so does `pony-lint` if the package has a `match` in it. The same goes for a pattern type that depends on the receiver, such as `this->A`.

A type parameter without a constraint can have any capability. So some common code is an error now, even if your program never uses it with an unsafe type:

```pony
primitive Before
  // A can be a Stringable ref. None is a Stringable, so this could take a
  // None val as a Stringable ref.
  fun or_else[A](x: (A | None), other: A): A^ =>
    match consume x
    | let a: A => consume a
    | None => consume other
    end
```

The best change depends on the types that you want to allow.

If `A` is always a `val`, say so. Nothing else has to change:

```pony
  fun or_else[A: Any val](x: (A | None), other: A): A^ =>
    match consume x
    | let a: A => consume a
    | None => consume other
    end
```

If `A` can also be a `tag`, the pattern `None` doesn't fit, because it takes only a `None val`. Use `let _: None tag`:

```pony
  fun or_else[A: Any #share](x: (A | None), other: A): A =>
    match x
    | let _: None tag => other
    | let a: A => a
    end
```

If `A` can be any type, put the value in a tuple. A tuple is never a `None`:

```pony
  fun or_else[A](x: ((A, None) | None), other: A): A^ =>
    match consume x
    | (let a: A, _) => consume a
    else
      consume other
    end
```

You can also use your own primitive in place of `None`. Annotate it with `\nosupertype\`, and constrain the type parameter to `Any`, so that no `A` can be that primitive:

```pony
primitive \nosupertype\ Missing

primitive After
  fun or_else[A: Any #any](x: (A | Missing), other: A): A^ =>
    match consume x
    | let a: A => consume a
    else
      consume other
    end
```

When a property test fails for a sample whose type can be an `iso` or a `tag`, such as `(String | Array[U8] iso)` or `(String | Env tag)`, `pony_test` now prints the identity of the sample and not its text.
