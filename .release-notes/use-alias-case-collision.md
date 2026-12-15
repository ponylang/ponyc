## Reject two package aliases for the same package that match or differ only by case

Two `use` package aliases in one file can't have the same name, or names that differ only by case. When both aliases named the same package, the compiler accepted the second one without an error and ignored it. A later reference to the second alias then failed with `can't find declaration`:

```pony
use foo = "collections"
use fOo = "collections"
```

Now the second `use` is rejected:

```text
can't reuse name 'fOo'
    previous use of 'fOo' differs only by case
```

For aliases of different packages, the note now shows the location of the earlier `use`. Before, it had no location.
