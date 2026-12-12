## Fix an empty option value being left in the program's arguments

A runtime or ponyc long option given an empty value as a separate argument, such as `--ponytracingoutput ""`, took the empty value but also left `""` in the arguments. A Pony program saw an extra empty argument in `env.args`, and ponyc treated it as an extra package path. Now the empty value is removed with its option, as it already was with `--ponytracingoutput=`.
