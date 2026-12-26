primitive _DTLSRecord
  fun size(data: Array[U8] val, from: USize): USize =>
    """
    The size of the DTLS record that starts at `from`, with its header. If its
    end isn't known, or isn't in `data`, this is the size of the rest of `data`.
    """
    let rest = data.size() - from
    try
      let kind = data(from)?
      let length_at =
        if ((kind >= 20) and (kind <= 24)) or (kind == 26) then
          // RFC 6347 section 4.1: the type, the version, the epoch, the
          // sequence number, and the length.
          from + 11
        elseif (kind and 0b11110100) == 0b00100100 then
          // RFC 9147 section 4: a DTLS 1.3 record that has a length and no
          // connection ID. Its sequence number has one byte or two.
          from + if (kind and 0b1000) != 0 then 3 else 2 end
        else
          return rest
        end
      let length =
        (data(length_at)?.usize() << 8) + data(length_at + 1)?.usize()
      return ((length_at + 2 + length) - from).min(rest)
    end
    rest
