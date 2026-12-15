## Fix `--triple` builds failing for short target triples such as `x86_64-linux-musl`

ponyc read the parts of a `--triple` value by position. A short triple such as `x86_64-linux-musl` leaves out the vendor, so ponyc took `linux` for the vendor and `musl` for the operating system, and treated the target as not Linux. When ponyc found a Pony runtime for the target in a `--path` or `PONYPATH` directory, the build stopped at the link step:

```
ponyc has no linker support for target x86_64-linux-musl
```

ponyc now normalizes the triple first, so `x86_64-linux-musl` means the same as `x86_64-unknown-linux-musl`. Messages that name the target show the normalized triple.
