## Fix `.>` using one member's method for a whole intersection or union

Members of an intersection or a union can have the same method with different receiver capabilities. When you called one with `.>` on an `iso` or `trn` that nothing else refers to, the compiler used one member's method to work out the type of the result and ignored the others. On an intersection, the result could depend on the order of the members:

```pony
interface I1
  fun ref m() => None
  fun box p1() => None

interface I2
  fun trn m() => None
  fun box p2() => None

primitive P
  // Compiled before
  fun f(x: (I1 iso & I2 iso)): (I1 ref & I2 ref) => (consume x).>m()
  // Didn't compile
  fun g(x: (I2 iso & I1 iso)): (I1 ref & I2 ref) => (consume x).>m()
```

Now the chain uses every member's method that the call can use. When nothing else refers to the `iso` or `trn`, the result has the strongest capability that all of those methods allow. In the example that's a `box` in both orders, so neither `f` nor `g` compiles. To fix `f`, use the result as a `box`:

```pony
  fun f(x: (I1 iso & I2 iso)): (I1 box & I2 box) => (consume x).>m()
```

A type parameter constrained by an intersection can have a capability that only one member's method accepts. In this example `A` can be a `tag`, and only the method of `Tags` accepts a `tag`. The type of the result has to be right for every capability that `A` can have, so it's now an `A tag`:

```pony
class Z

interface Tags
  fun tag m(z: Z ref) => None

interface Refs
  fun ref m(z: Z ref) => None
  fun box p() => None

primitive T[A: (Tags #any & Refs #any)]
  // Was A^, now A tag
  fun f(x: A, z: Z ref): Any tag => (consume x).>m(z)
```

To keep the `A^`, call the method and then consume the variable:

```pony
  fun f(x: A, z: Z ref): A^ =>
    x.m(z)
    consume x
```

On a union, each member's own method now decides that member's type. Some members get a stronger type than before and some get a weaker one:

```pony
class Z

class A
  fun ref m(z: Z ref) => None
  fun ref keep(z: Z ref) => None

class B
  fun box m(z: Z ref) => None
  fun ref keep(z: Z ref) => None

class C
  fun tag m(z: Z ref) => None
  fun ref keep(z: Z ref) => None

primitive Q
  // Was (A ref | B ref)
  fun f(x: (A iso | B iso), z: Z ref): (A ref | B box) => (consume x).>m(z)
  // Was (A ref | C ref)
  fun g(x: (A iso | C iso), z: Z ref): (A ref | C iso^) => (consume x).>m(z)
```

A stronger type can also stop code from compiling. In `h` below, a `y` without a written type is now an `(A ref | C iso)`. You can't call a `fun ref` method on an `iso` with a `ref` argument, so `y.keep(z)` is an error. Write the type you want to use:

```pony
  fun h(x: (A iso | C iso), z: Z ref) =>
    // Before: let y = (consume x).>m(z)
    let y: (A ref | C ref) = (consume x).>m(z)
    y.keep(z)
```

You also get an error now for `.>` on an intersection when any member's method is a bare method. Before, that depended on the order of the members.
