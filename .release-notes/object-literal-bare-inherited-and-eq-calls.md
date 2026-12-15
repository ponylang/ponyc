## Fix bare calls to an object literal's inherited methods and synthesized `eq` and `ne`

A method in an object literal can call another method of the literal by its bare name. When the literal inherited that method from a trait or interface, the compiler treated the name as a variable to capture from the enclosing scope, and rejected the program:

```pony
trait T
  fun t_method(): U64 => 7

actor Main
  new create(env: Env) =>
    let o = object is T
      fun f(): U64 => t_method()
    end
    env.out.print(o.f().string())
```

```text
main.pony:7:23: cannot capture "t_method", variable not defined
```

If the enclosing scope had a variable with the same name, the compiler captured it, and then reported that the inherited method clashed with the captured field. If the literal was in a lambda in a constructor, and a field with the same name was not set yet, the compiler reported "can't use an undefined variable in an expression".

A fieldless object literal with no behaviours and no `ref`, `trn` or `iso` capability is a primitive, and it gets `eq` and `ne` methods. A bare `eq` or `ne` call in such a literal failed in the same way:

```pony
actor Main
  new create(env: Env) =>
    let o = object val
      fun f(): Bool => eq(this)
    end
    env.out.print(o.f().string())
```

```text
main.pony:4:24: cannot capture "eq", variable not defined
```

Both programs now compile. A bare call to an inherited method calls the literal's method, and so does a bare `eq` or `ne` in a literal that is a primitive. A bare `eq` or `ne` still captures a variable with that name from the enclosing scope. A literal that has fields or behaviours, or a `ref`, `trn` or `iso` capability, gets no synthesized `eq` or `ne`. A literal that captures a variable has a field for it. In a literal that gets no synthesized `eq` or `ne`, a bare `eq` or `ne` that names no method of the literal and no variable in the enclosing scope is still an error.
