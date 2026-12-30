#ifndef COMMON_OBJECT_TAG_H
#define COMMON_OBJECT_TAG_H

// On a 64-bit target, an object reference with this bit set holds a tagged
// number instead of an address. An object's address must never have it
// set, or a call on the object can run the wrong method.
#define TAGGED_TAG_BIT 63

#endif
