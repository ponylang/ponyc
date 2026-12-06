## Fix constructor and Platform calls skipping their receiver expression

A constructor called on an expression, or a `Platform` method called on one, didn't run that expression, so its side effects never happened. Before this fix, none of these receivers ran:

```pony
(env.out.print("printed now"); C).create()
make_c(env).create() // make_c(env) runs now
(env.out.print("printed now"); Platform).linux()
```

The compiler still checked the expression as if it ran. An assignment in the receiver could make it accept a program that gives away the same object twice. The receiver now runs. A receiver that only names something, such as a field in its own initialiser (`let m: Map[String, U8] = m.create()`), is still used only for its type.

A local assigned inside its own initialiser, such as `var x: C = (x = C; C)`, crashed the compiler. It now compiles.
