#ifndef ARCANUM_FLIP_SUBTITLES_H_
#define ARCANUM_FLIP_SUBTITLES_H_

#include <stdbool.h>
#include <stddef.h>

// The words of a film, or of the voice over a slide, in large letters below the
// picture. flip.h has what the engine calls. They're read from text files in the usual
// SubRip form, beside the film or the voice and with its name: movies\NAME.srt. The
// second voice of a film has movies\NAME.1.srt. We don't have the words to give away,
// and without such files nothing shows, not even the option.
//
// A part that starts with {\an8} is shown at the top.

// Draws what's said now. The picture ends at this height on the screen: if there's
// enough room below it, the words don't cover any of it.
void flip_subtitles_draw(int picture_bottom);

// Lets the film player show them.
void flip_subtitles_init(void);

// For play-tests.
void flip_subtitles_describe(char* text, size_t size);

// For flip_subtitles_open, and for unit tests: takes over the text of such a file, which
// ends with a zero. Returns how many parts it has.
int flip_subtitles_read(char* text, size_t size);

#endif /* ARCANUM_FLIP_SUBTITLES_H_ */
