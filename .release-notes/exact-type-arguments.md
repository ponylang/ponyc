## Require type arguments to have the same capabilities

`ponyc` let you use an `Array[U64 box]` as an `Array[(U64 | U64 box)]`, because every `U64` is a `U64 box`. In memory they're different: one holds numbers and the other holds pointers. This program printed an address, when it should print `5`:

```pony
actor Main
  new create(env: Env) =>
    let a = Array[U64 box]
    let b: Array[(U64 | U64 box)] = a
    b.push(5)
    try env.out.print(a(0)?.string()) end
```

The same mistake could make a `match` run the wrong case, let you change a `val`, or call a specialization that the compiler had ruled out.

A class, actor, struct, primitive or trait with type arguments is now the same type as another one only if the capabilities in those type arguments are the same too, `^` included. Interfaces are still compared by their methods. `Array[(C ref | C box)]` and `Array[C box]` are two different types, and using one as the other is an error. That includes programs that worked before, such as this one:

```pony
class Account
  var balance: U64 = 0

primitive Report
  fun total(accounts: Array[Account box] box): U64 =>
    var sum: U64 = 0
    for account in accounts.values() do
      sum = sum + account.balance
    end
    sum

actor Main
  new create(env: Env) =>
    let accounts: Array[(Account ref | Account box)] = [Account; Account]
    env.out.print(Report.total(accounts).string())
```

Before:

```pony
let accounts: Array[(Account ref | Account box)] = [Account; Account]
```

After:

```pony
let accounts: Array[Account box] = [Account; Account]
```

`(Account ref | Account box)` and `Account box` are still the same thing for a value. You can pass one where the other is expected.

`ponyc` used to shorten a type argument like `(C ref | C box)` to `C box`, but not everywhere. It now keeps both members, and so does a type alias of `(C ref | C box)`. If you mean `C box`, write `C box`. Here's where you can notice it:

- **Constraints.** `(C ref | C box)` doesn't fit a constraint of `C box` or `C #read` anymore. An alias of `(C ref | C box)` used as a constraint now accepts `C ref`.
- **Constructors.** With `type R is (C ref | C box)`, you can't write `R` to create a `C`.
- **Traits.** A class can't get the same trait from two places as `T[C box]` and as `T[(C ref | C box)]`.
- **Inferred type arguments.** When a type argument is inferred from a value with a type like `(C ref | C box)`, it's `C box`. If you need the longer type, write it. `Box(c)` becomes `Box[(C ref | C box)](c)`, and the array `[c]` becomes `[as (C ref | C box): c]`. Two arguments that give `C box` and `(C ref | C box)` for the same type parameter are an error.
- **`iftype`, specializations and `match`.** They can give another answer. This printed `a C box` and now prints `something else`, because a type that allows `C ref` isn't limited to `C box`:

```pony
class C

class Box[A]
  fun kind(): String => "something else"
  fun kind(): String iftype A <: C box => "a C box"

actor Main
  new create(env: Env) =>
    env.out.print(Box[(C ref | C box)].kind())
```

This also fixes a crash. When a type argument was a union with the same tuple twice, such as `((U64, U64) | (U64, U64))`, a program could use two memory layouts for one type.
