## Fix `--immerr` dropping `Info:` lines, and a `^` line read from past the source line shown

With `--immerr`, `ponyc` prints each error when it finds it. For many errors, it printed the error and dropped the `Info:` lines that follow it. For this program:

```pony
actor Main
  new create(env: Env) =>
    let x: U8 = 1
    let x: U8 = 2
```

`ponyc` without `--immerr` prints:

```
Error:
main.pony:4:9: can't reuse name 'x'
    let x: U8 = 2
        ^
    Info:
    main.pony:3:5: previous use of 'x'
        let x: U8 = 1
        ^
```

`ponyc --immerr` printed only the first four lines. It now prints all of them.

One kind of `Info:` line is still missing with `--immerr`: the note that names an inherited method, `in method 'f' inherited by S from T`.

This change also fixes the `^` line of an error, with or without `--immerr`. An error shows its source line with a `^` under the position. `ponyc` shows at most the first 1023 bytes of a line, and it stops at a NUL byte. When the position was more than one column past the text that it showed, `ponyc` read memory past the end of that text to place the `^`. It now prints no `^` line for such an error. The `file:line:column` of the error is unchanged.
