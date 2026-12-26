## Fix release builds rejecting `\noalloc\` methods that don't allocate

A release build checks that a `\noalloc\` method doesn't allocate, and neither does what it calls. If a call went through a trait, an interface, a union or an intersection, `ponyc` decided before optimization which methods could allocate, and it was often wrong. In this program, the number in the call has to be put in a box, but the optimizer removes the box:

```pony
trait val V1
trait val V2
primitive K2 is V2

trait A
  fun \noalloc\ @m[Z: V1](a: U128): U32

trait B
  fun @m[Z: V2](a: U128): U32

class C is (A & B)
  new create() => None
  fun \noalloc\ @m[Z: Any val](a: (U128 | None)): U32 =>
    match a | let n: U128 => n.u32() else 0 end

class D is (A & B)
  new create() => None
  fun \noalloc\ @m[Z: Any val](a: (U128 | None)): U32 =>
    match a | let n: U128 => n.u32() else 1 end

primitive P
  fun \noalloc\ f(x: (A & B), n: U128): U32 => g[(A & B)](x, n)
  fun g[X: B ref](x: X, n: U128): U32 => x.m[K2](n)

actor Main
  new create(env: Env) =>
    env.out.print(P.f(C, 1).string())
    env.out.print(P.f(D, 1).string())
```

The check now looks into each method that such a call can run, after optimization. These also compile now:

- A call that leaves out an argument, if the default arguments that can run don't allocate. Before, a method that isn't `\noalloc\` itself could only use some simple ones.
- A call that takes a tuple out of an object, if none of its elements needs a box.
- A method that isn't `\noalloc\` and calls a method of a `\noalloc\` trait, although the call has to put a number in a box.

If a method that the call can run does allocate, the error names it, as in `performs a heap allocation in 'C$box_m_Qo', which a virtual call can run`.

With `--thin-lto`, the check looks into each method that the call could run before LTO. So it can report a method that a call never runs, if only LTO can find that out ([#8988](https://github.com/ponylang/ponyc/issues/8988)).
