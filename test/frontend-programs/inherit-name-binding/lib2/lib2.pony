use u = "collections"
use l1 = "../lib1"

trait B12T2 is l1.B12T1
  fun other(): USize => u.Map[String, U8].size()
