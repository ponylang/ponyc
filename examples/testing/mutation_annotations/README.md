# Mutation category annotations

Ledger uses type-level `nomutate` to disable instrumentation by default. Its `affordable` method opts into arithmetic operator replacement (`aor`) and relational operator replacement (`ror`).

Run these commands from this directory to compile the example and inspect its mutant categories.

```sh
ponyc --mutate --mutate-scope=main.pony .
jq -r '.mutants[].category' mutation_annotations.mutants.json | sort -u
```

The manifest lists `aor` and `ror`. Adding `--mutate-operators=ror,rvr` to the compile command leaves only `ror`.

Use `mutate_only(...)` to select categories and `mutate_except(...)` to exclude categories. Both accept a comma-separated list on concrete types and methods, including trait and interface methods without a body. See `--mutate-operators` in `ponyc --help` for the category names. A selector must be the declaration's only mutation annotation.

A type-level `mutate_only(...)` or `mutate_except(...)` sets a hard limit for its methods. The compiler rejects a method's `mutate_only(...)` if it requests a category outside that limit, including in builds without `--mutate`. A method-level `mutate_except(...)` removes categories from the type's selection.

A method-level `nomutate` suppresses its body, including nested lambdas. With type-level `nomutate`, a method can opt in with `mutate_only(...)`. A method declared inside an anonymous object inherits the enclosing method's category restrictions.

When a trait or interface supplies a default body, the body's mutations, and those of its parameter defaults, follow the annotations where the body is written. Annotations on a type that inherits the body don't change them. If a type inherits one method from several traits or interfaces, they must all give it the same mutation annotations, unless the type declares the method itself. A method-level annotation also applies to the method's parameter defaults. A call runs the default argument of the object's own method. So the defaults of a trait or interface method without a body get no mutations from calls through the trait or interface type, whatever annotation the method has. The same goes for a partial application through the trait or interface type. The command-line filters can narrow the selection further.
