## Fix `-` being rejected as the value of a long option

`--ponyhelp` says `--ponytracingoutput` takes `-` to write to stdout, but written as a separate argument, `--ponytracingoutput -` failed with "option requires an argument". Only `--ponytracingoutput=-` worked. Now a lone `-` after any runtime or ponyc long option that takes a value is that option's value, as it already was with `=`.
