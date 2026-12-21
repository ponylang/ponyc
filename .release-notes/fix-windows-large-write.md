## Fix writing a buffer of 2 GiB or more to a `File` on Windows

On 64-bit Windows, writing or queuing a single buffer of 2 GiB or more to a `File` passed a wrong byte count to the C runtime. Depending on the size, the write could fail, write only part of the data, or end the program. `File` now writes such a buffer in chunks of less than 2 GiB.
