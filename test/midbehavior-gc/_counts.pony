trait \nodoc\ _Counts
  fun ref count(requests: _Requests): U64

class \nodoc\ _CountsOnce is _Counts
  fun ref count(requests: _Requests): U64 => requests.count()

class \nodoc\ _CountsTwice is _Counts
  fun ref count(requests: _Requests): U64 => requests.count() + requests.count()

class \nodoc\ _CountsNothing is _Counts
  fun ref count(requests: _Requests): U64 => 0
