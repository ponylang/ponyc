## Fix `\noalloc\` methods that allocate after LTO inlines them into another package

With `--thin-lto`, a `\noalloc\` method could allocate memory in the finished program, and no error said so. That happened if LTO inlined the method into code of another package that isn't `\noalloc\`. The check looked at the version of the method in its own package. There, LTO knew more about the methods that it calls, and had removed the allocation.

LTO doesn't inline such a method into code of another package anymore, unless that code is checked too. A `\noalloc\` method that has nothing to allocate even before optimization can still be inlined everywhere. Without `--thin-lto`, nothing changes.
