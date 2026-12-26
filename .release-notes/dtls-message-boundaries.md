## Fix `DTLS` sessions splitting long messages and losing some

A `DTLS` session in `net` returned a message of more than 1,024 bytes from `read()` in two parts. If more than about 16 KiB of data arrived in one `receive()`, or before the next `read()`, it lost some of the messages.

With `read()`, you now get one whole message at a time, whatever its size, and all messages that arrive.

A session also failed for good after some records that it should have ignored. With LibreSSL, one of them was a damaged record that arrived after the first message. With DTLS 1.3, messages that were on their way when you called `close()` could be lost. A session now ignores these records.
