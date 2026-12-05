## Fix `--ponygcfactor` accepting NaN, infinity, and malformed numbers

`--ponygcfactor nan`, `--ponygcfactor inf`, and values with trailing characters such as `--ponygcfactor 1.0x` were accepted. With `nan` or `inf`, the next collection threshold was undefined; on x86-64 an actor stopped collecting garbage after its first collection, so a program that allocates steadily could grow without bound. A non-number such as `abc` was reported as "can't be less than 1.0".

The runtime now rejects all of these, and values too large to represent such as `1e400`, with "--ponygcfactor must be a finite number of at least 1.0". Values below 1.0 are still rejected, with the same new message. Setting `ponygcfactor` to NaN in `runtime_override_defaults` now has the same effect as a value below 1.0: the factor is 1.0.

Very large finite factors, such as `1e300`, are still accepted. With such a factor, an actor effectively never collects garbage again after its first collection, as before.
