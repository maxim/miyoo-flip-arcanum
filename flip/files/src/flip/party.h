#ifndef ARCANUM_FLIP_PARTY_H_
#define ARCANUM_FLIP_PARTY_H_

#include <stdbool.h>
#include <stdint.h>

// The followers who are here, as many as fit. One who waits on another map
// belongs to the party, but can't be asked for anything. Returns how many.
#define FLIP_MAX_FOLLOWERS 32
int flip_followers(int64_t* followers);

#define FLIP_PARTY_MAX (FLIP_MAX_FOLLOWERS + 1)

// The hero first, then the followers who are here. Returns how many they are.
// `members` has room for FLIP_PARTY_MAX.
int flip_party(int64_t* members);

// Whether they're in it now. Safe for somebody who may be gone.
bool flip_party_has(int64_t obj);

// The next or previous one, round and round.
int64_t flip_party_next(int64_t obj, int by);

#endif /* ARCANUM_FLIP_PARTY_H_ */
