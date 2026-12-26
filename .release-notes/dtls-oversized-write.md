## Fix a `DTLS` session being unusable after a write of more than 16 KiB

A DTLS message can have at most 16,384 bytes, so `write()` on a `DTLS` session in `net` raises an error for a longer one. After that, the session couldn't be used any more, not even for short messages. Now only the message that is too long fails.
