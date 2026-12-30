## Fix viewpoint-simplified default type arguments

`ponyc` now accepts default type arguments that name their own or a later type parameter on the left side of a viewpoint (`->`) when viewpoint simplification removes that reference after substituting earlier type arguments. Previously, `ponyc` rejected defaults such as `B: String #read = B->A` on generic type references and on calls with partial explicit type arguments. It also rejected self-recursive generic calls with viewpoint-simplified default type arguments when an earlier explicit or inferred type argument referenced the enclosing generic's own type parameter. This change also rejects invalid intersection types that were previously hidden when default type argument substitution simplified a viewpoint or collapsed duplicate intersection members.

For example, generic type references and self-recursive generic calls now compile when viewpoint simplification removes the self-reference:

```pony
interface CtorIfc
  new create()

class Box[T: Any #any] is CtorIfc
  new create() => None

class C[A: Any val, B: String #read = B->A]

primitive P
  fun use_type(c: C[String val]): C[String val, String val] => c

  fun explicit_rec[A: Any val, B: CtorIfc #read = B->A](x: A, go: Bool) =>
    if go then
      explicit_rec[Box[B] val](recover val Box[B] end, false)
    end

  fun inferred_rec[A: Any val, B: CtorIfc #read = B->A](x: A, go: Bool) =>
    if go then
      inferred_rec(recover val Box[B] end, false)
    end
```
