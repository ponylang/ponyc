## Fix slow compilation of calls on type parameters when type aliases repeat

A type alias can use another alias more than once, and that alias can do the same with the next one:

```pony
type X0 is (C ref | D ref)
type X1 is (X0 & (X0 | E ref))
type X2 is (X1 & (X1 | E ref))
// and so on

primitive P
  fun f[A: X2](x: A) => x.g()
```

The time to compile a method call on a type parameter with a constraint like that used to double with each alias. With `X22` as the constraint, one call could take about a minute. Now it takes a second or two. The same happened when the constraint of a type parameter named another type parameter more than once, as in `[A: I1 ref, B: (A & (I2 ref & A))]`, and that's fixed too. Some other code that uses types like these can still be slow to compile: a long list of type parameters that each name the one before more than once, a method call on a value whose type is such an alias and not a type parameter, some calls with named arguments, `==`, and partial application.

A call to a method that doesn't exist could print the same errors thousands of times when the constraint of each type parameter was a union of other type parameters. Now it prints far fewer.
