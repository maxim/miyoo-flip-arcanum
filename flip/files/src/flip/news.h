#ifndef ARCANUM_FLIP_NEWS_H_
#define ARCANUM_FLIP_NEWS_H_

#include <stdbool.h>

// What happens to the hero, said when it happens. The original only lit up a
// button of its bar, and that bar is gone.

// What's new since that page was last open, for a mark in Quick panels. The
// engine keeps these with its buttons, and saves them.
typedef enum FlipNews {
    FLIP_NEWS_CHARACTER,
    FLIP_NEWS_LOGBOOK,
    FLIP_NEWS_MAP,
} FlipNews;

bool flip_news_has(FlipNews news);

// Called every frame. Notices what changes hands in a conversation.
void flip_news_tick(float seconds);

// Another game starts.
void flip_news_reset(void);

#endif /* ARCANUM_FLIP_NEWS_H_ */
