## Fix DTLS sessions ending after a damaged record with LibreSSL

If `net` was built with LibreSSL, one damaged record could end a `DTLS` session. That happened if the record arrived before the first message from the other side, or at the end of the handshake. After that, each `read()` returned `SSLError`, or the handshake failed.

DTLS runs over UDP, so datagrams can be damaged on their way, and anyone can send one with a false sender address. These records are ignored now, as they were with OpenSSL. LibreSSL itself can still end a session in rare cases, for example if a record of the handshake arrives again and a damaged one comes after it.
