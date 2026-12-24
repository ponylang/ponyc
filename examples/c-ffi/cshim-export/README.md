# cshim-export

This program's C code calls Pony methods. `ponyc` compiles `report.c` as part of the program, as in the [cshim](../cshim/) example. `Tally` and `geo.Square` are marked with `\c_api\`, so C can call their public functions. Constructors, behaviours, and generic, partial or bare functions aren't exported. Neither are functions with a tuple or a bare lambda in their signature, or functions that the compiler implements itself with `compile_intrinsic`. For a primitive, `fun iso`, `fun trn` and `fun ref` aren't exported. For an actor, `fun iso`, `fun trn` and `fun val` aren't exported. On Windows and on 32-bit platforms, it's an error if a function that would be exported takes or returns an `I128` or a `U128`.

`ponyc` writes the headers that `report.c` includes:

- `export.h` is for the `\c_api\` types of the package that the C file is in. A function's name is the type and the method, such as `Tally_add`.
- `p_geo_export.h` is for the package that `use geo = "geometry"` imports. The names of its functions start with `p_geo_`, such as `p_geo_Square_area`. Without `geo =`, the name would come from the last part of the path, and they would start with `p_geometry_`.

The first parameter of each function is the object, because these types are classes. The function for a method of a primitive has no such parameter.

## How to Compile

With a minimal Pony installation, in the same directory as this README file, run `ponyc`.

## How to Run

Once `cshim-export` has been compiled, in the same directory as this README file, run `./cshim-export`.

```console
$ ./cshim-export
area from C: 25
total after C: 42
```

## Program Modifications

Add a C file to `geometry` that calls `area`. It includes `export.h` too, but gets the header for `geometry`, where the function is called `Square_area`.
