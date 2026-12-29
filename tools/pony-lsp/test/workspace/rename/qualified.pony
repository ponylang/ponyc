actor Worker
  be process[A: Any val](data: A) => None
  fun run(worker: Worker) =>
    worker.>process[U32](where data = 1)
    Pair(U32(1) where count = 2)

class Pair[A]
  new create(item: A, count: U32) => None
