## Reject structs and bare types as members of union and intersection types

A struct value and a bare lambda have no object header that identifies their type at runtime. When one of them was a member of a union or intersection type, some programs that compiled crashed or gave wrong results. Taking the `digestof` of a value that an `if` or `iftype` formed from a struct or a bare lambda and another type could segfault, and comparing such a value with `is` could give the wrong answer. A field whose type was a union or intersection with a `NullablePointer` member made a debug build of the compiler abort. In other cases, the compiler reported an error that didn't say what was wrong, such as "right side must be a subtype of left side".

The compiler now rejects a struct or a bare type as a member of a union or intersection type. That covers the types a program writes, including through a type alias or on the right side of `->`, and the types the compiler forms from values:

- the value of an `if`, `ifdef`, `iftype`, `match`, `while`, `for`, `repeat` or `try` whose branches have a struct or a bare type together with a type that isn't bare, when the program uses the value
- the element type of an array literal without a type annotation
- the type of a local that destructures a union of tuples

```pony
struct S

primitive P
  fun f(x: (S | None)) => None
  // Error: S ref is a struct, so it can't be a member of a union type

  fun g(c: Bool, s: S) =>
    let x = if c then s else None end
    // Error: this expression's value would have the type (S ref | None val^),
    // and a struct can't be a member of a union type
```

A struct on the right side of `->` can't be a type argument now either, the same as a struct written directly. For example, `Cell[this->S]` was accepted, and taking the `digestof` of a `Cell[this->S]` field whose type was `(A | U64)` could segfault.

`Pointer` and `NullablePointer` are structs, so this applies to them too. To hold an optional struct, use `NullablePointer[S]` instead of `(S | None)`:

```pony
// Before
var _s: (S | None) = None

// After
var _s: NullablePointer[S] = NullablePointer[S].none()
```

These programs are still valid:

- a tuple with a struct or bare element in a union, such as `((S, U8) | None)`
- an `iftype` that narrows a type parameter to a struct or a bare type
- a control-flow expression whose value the program discards

This release doesn't change a control-flow expression whose branches are all bare lambdas.

A control-flow expression whose branches have one struct type with two capabilities, neither a subtype of the other, is rejected too, even when each branch fits the declared type:

```pony
fun f(c: Bool, r: S ref, v: S val): S box =>
  if c then r else v end
  // Error: this expression's value would have the type (S ref^ | S val^),
  // and a struct can't be a member of a union type
```
