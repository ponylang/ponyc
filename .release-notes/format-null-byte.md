## Fix `Format` cutting a string off at a null byte

`Format` returned only the part of a string before its first null byte. `Format("a\0b")` returned `"a"`. A fill character of 0 had the same effect: with `AlignRight`, the result was empty as soon as it had any padding. A null byte no longer ends the result.
