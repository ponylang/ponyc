## Fix checking an intersection against an interface

An intersection is a subtype of an interface when its members provide the interface's methods between them. That worked only when every member providing a method was written as a class, actor, primitive, trait or interface. A member written as a type alias, a type parameter, an arrow type or a union provided no methods, so programs like this one were rejected with "right side must be a subtype of left side":

```pony
interface I
  fun f(): U8
  fun o(): None

trait A
  fun f(): U8 => 0

trait B
  fun o(): None => None

type BB is B

class C is (A & B)

actor Main
  new create(env: Env) =>
    let x: (A & BB) = C
    let i: I = x
```

Such a member now provides the methods of the type it stands for: an alias its body, a type parameter its constraint, and an arrow its upper bound. A member that's a union, written out or through an alias, provides a method when every type in the union does.

An intersection with two members whose capabilities are unrelated, where neither is a subcapability of the other, could match an interface in one member order and not the other. Now it matches in neither order. This compiled before and is now rejected with "type argument is outside its constraint":

```pony
interface I
  fun f(): U8
  fun o(): None

trait Other
  fun o(): None => None

trait M
  fun f(): U8 => 0

primitive P
  fun z[T: I val]() => None

actor Main
  new create(env: Env) =>
    P.z[(Other val & M ref)]()
```

Give the members the same capability, as in `(Other val & M val)`, and it compiles.

An intersection also didn't match an interface whose method has `iftype` specializations when the first member with that method lacked the specializations and a later member had them. Now a later member provides them, whatever the order of the members.
