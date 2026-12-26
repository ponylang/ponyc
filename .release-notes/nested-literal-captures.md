## Let nested lambdas and object literals use variables from further out

A lambda or an object literal can use a variable from the code around it. If it was itself inside another lambda or object literal, it could only use what the outer one had. This didn't compile:

```pony
actor Main
  new create(env: Env) =>
    let say = {() =>
      let twice = {() => env.out.print("Hello"); env.out.print("Hello") }
      twice()
    }
    say()
```

`ponyc` said "cannot capture "env", variable not defined". You had to name the variable in the capture list of the outer lambda, as in `{()(env) => ... }`, and an object literal needed a field for it. Now the outer one captures the variable too, at every level.

This doesn't change what can capture at all. A bare lambda, a bare method, a default argument and a constructor that you write in an object literal still can't use a variable from outside.
