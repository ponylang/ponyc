## Fix compiler crash on `this->` written in a bare lambda

A bare lambda has no receiver, so `this->` in it has nothing to refer to. When you wrote `this->` in the parameters, result or body of a bare lambda, `ponyc` could crash:

```pony
actor Main
  new create(env: Env) =>
    let size = @{(s: this->String ref): USize => s.size()}
    env.out.print(size("abc".clone()).string())
```

Now it's an error: "can't use 'this' for a viewpoint in a bare lambda". Write the type that the bare lambda takes, such as `String box`, in place of `this->String ref`. If you assign the bare lambda to something with a bare lambda type, use the same type there.

Some bare lambdas with `this->` compiled before, because the viewpoint didn't change the type or because the program never used the method they were in. They get the same error now. For example, `@{(s: this->String val): USize => s.size()}` needs to be `@{(s: String val): USize => s.size()}`.

In a `fun box` method, you can still use `this->` in a bare lambda type that isn't inside a bare lambda, such as `fun f(g: @{(this->String ref): USize})`. It refers to the receiver of that method. Inside a bare lambda, you can still use `this->` in a `fun box` method of an object literal. You can also use it in a regular lambda, if the bare lambda is in a `fun box` method. Both have a receiver.
