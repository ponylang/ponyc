## Fix `Array.concat` writing outside of the array

`Array.concat` with a length could write outside of the array's memory if the iterator changed the same array, for example with `compact()`. The program could crash or change other objects. That can't happen any more.

An iterator over the same array now gets the elements that `concat` has just added, as it already did without a length. So `a.concat(a.values(), 0, 5)` adds 5 elements to an array of 3. It added 3 before. If you want each element once more, use `a.size()` as the length.
