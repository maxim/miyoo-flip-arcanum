#ifndef ARCANUM_FLIP_LOG_H_
#define ARCANUM_FLIP_LOG_H_

#include <stdbool.h>
#include <stdint.h>

// The last things that were said, and the last messages the game wrote, to read
// again in large type.

// `who` may be empty. A stranger is called by their name once it's known, also
// for what they said before.
void flip_log_speech(int64_t speaker_obj, const char* who, const char* text);
void flip_log_message(const char* text);
void flip_log_clear(void);

// Whether anything was said before the last thing.
bool flip_log_has_earlier(void);

// Both open a panel that starts at the end.
void flip_log_open_speech(void);
void flip_log_open_messages(void);

#endif /* ARCANUM_FLIP_LOG_H_ */
