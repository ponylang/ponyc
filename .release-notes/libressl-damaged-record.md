## Fix DTLS sessions ending after a damaged record with LibreSSL

If `net` was built with LibreSSL, one damaged record could end a `DTLS` session. That happened if the record arrived before the first message from the other side, or at the end of the handshake. After that, each `read()` returned `SSLError`, or the handshake failed.

DTLS runs over UDP, so a datagram can be damaged on its way. The session now ignores such a record, and the next message arrives.

With LibreSSL, someone who can send datagrams with your peer's address can still make a session useless, for example with a forged record that has a very high sequence number. OpenSSL ignores such a record.
