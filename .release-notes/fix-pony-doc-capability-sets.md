## Fix pony-doc leaving out #any and #alias

pony-doc documented the constraint in `class Pub[A: Any #any]` as `Any`, which means `Any tag`. It did the same for `Any #alias`. It now shows both, like it already did for `#read`, `#send` and `#share`.
