use @source_file[Pointer[U8] val](source: NullablePointer[_Source] tag)
use @source_text[Pointer[U8] ref](source: NullablePointer[_Source] tag)
use @source_text_len[USize](source: NullablePointer[_Source] tag)

struct _Source
  """
  Opaque handle to libponyc's source_t.
  """
