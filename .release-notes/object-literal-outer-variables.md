## Fix valid object literals rejected when they use an outer variable or field

The field initialisers of an object literal can use variables from outside the literal. The compiler rejected some literals that do this correctly.

The first is a literal in the body of a lambda or in a method of another object literal. Its field initialisers couldn't read a variable from outside both, and the error was `can't find declaration of 'n'`:

```pony
actor Main
  new create(env: Env) =>
    let n: U64 = 3
    let outer = object
      fun inner(): Any ref =>
        object
          let m: U64 = n
        end
    end
```

The second is an object literal with a behaviour, which is an actor, with an initialiser that consumes a field of an `iso` or `trn` object. The error was `consuming a field is only allowed if it is reassigned in the same expression`, although the field gets a new value in the assignment around the literal:

```pony
class Keys
  var data: Array[U8] ref = [1]

primitive Fresh
  fun apply(old: Any tag): Array[U8] iso^ => recover [2] end

actor Main
  new create(env: Env) =>
    let k: Keys iso = recover Keys end
    k.data = Fresh(object
      let old: Array[U8] tag = consume k.data
      be go() => None
    end)
```

The consumed value still has to be sendable. A `ref` field of an `iso` object is consumed as a `tag`, so it is. A `ref` field of a `trn` object is consumed as a `box`, so it isn't.

The third is an object literal with an overloaded method. When a method written between the overloads had a lambda that captured a variable by name, and the later overload used that variable too, the error was `declaration of 'n' appears after use`:

```pony
actor Main
  new create(env: Env) =>
    let n: U64 = 3
    let counter = object
      fun f[B: Any val](x: B): U64 => 1
      fun k(): U64 => {()(n): U64 => n}()
      fun f[B: Any val](x: B): U64 iftype B <: U64 => n
    end
```

All three now compile.
