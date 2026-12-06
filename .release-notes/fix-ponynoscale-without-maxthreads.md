## Fix --ponynoscale having no effect and accepting ponyminthreads in RuntimeOptions

`--ponynoscale` is supposed to keep every scheduler thread active. When `--ponymaxthreads` wasn't also given, it had no effect: idle scheduler threads still suspended. Setting `ponynoscale` in `@runtime_override_defaults` without also setting `ponymaxthreads` had the same problem. Both now keep all scheduler threads active, whether the thread count is given or defaults to the number of cores.

Setting both `ponynoscale` and a nonzero `ponyminthreads` in `@runtime_override_defaults` is now rejected at startup with "ponyminthreads & ponynoscale are mutually exclusive", as `--ponynoscale` and `--ponyminthreads` already were on the command line. Before, `ponyminthreads` was silently ignored. Remove one of the two settings:

```pony
// Before: now rejected at startup
fun @runtime_override_defaults(rto: RuntimeOptions) =>
  rto.ponynoscale = true
  rto.ponyminthreads = 1

// After
fun @runtime_override_defaults(rto: RuntimeOptions) =>
  rto.ponynoscale = true
```
