## Fix a large count making `Count` stop the program or write outside of its memory

`Count` in `binary_codec` made an array for as many elements as the count in the data said, before it looked at the data for them. With a very large count, that stopped the program with "out of memory". If the elements are larger than a byte, such as with `Count[U64, U64]`, some counts got the array too little memory, and `Count` then wrote the elements outside of it. If you decode data from someone that you don't trust, they could do that on purpose.

`Count` now makes room for only as many elements as the data has bytes, and the array grows if there are more. If the data runs out, you get `InsufficientData`.

`VariableSize` could return `MalformedData` for a very large size that the data is too short for. It now returns `InsufficientData`, as it does for smaller ones.
