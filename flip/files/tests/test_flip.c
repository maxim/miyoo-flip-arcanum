#include "test_harness.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "flip/flip.h"
#include "flip/pad.h"
#include "flip/paint.h"
#include "flip/subtitles.h"
#include "flip/view.h"
#include "flip/walk.h"

// These controls and drawing helpers can be tested without loading a game.

static bool near(float a, float b)
{
    return fabsf(a - b) < 0.01f;
}

TEST(a_stick_has_a_dead_zone_and_a_soft_start)
{
    FlipStick stick;

    // A worn stick that rests off center doesn't push.
    stick = flip_stick_from_raw(6000, -3000);
    CHECK(stick.x == 0.0f && stick.y == 0.0f);

    // It starts gently past the dead zone, instead of jumping.
    stick = flip_stick_from_raw(7500, 0);
    CHECK(stick.x > 0.0f && stick.x < 0.05f);

    stick = flip_stick_from_raw(-32768, 0);
    CHECK(near(stick.x, -1.0f) && stick.y == 0.0f);

    // A corner is no faster than a side.
    stick = flip_stick_from_raw(32767, 32767);
    CHECK(near(sqrtf(stick.x * stick.x + stick.y * stick.y), 1.0f));
    CHECK(near(stick.x, stick.y));
}

TEST(the_view_maps_positions_both_ways)
{
    SDL_FRect whole = { 0.0f, 0.0f, 800.0f, 600.0f };
    SDL_FRect close = { 80.0f, 60.0f, 640.0f, 480.0f };
    SDL_FRect corner = { 0.0f, 0.0f, 50.0f, 50.0f };
    SDL_FPoint point;
    SDL_FRect view;
    int frames;

    flip_view_jump(&close);
    point = flip_view_to_game(0.0f, 0.0f);
    CHECK(point.x == 80.0f && point.y == 60.0f);
    point = flip_view_to_screen(400.0f, 300.0f);
    CHECK(point.x == 320.0f && point.y == 240.0f);

    // Positions stay right on the way to another view, and it ends exactly
    // there.
    flip_view_go(&whole);
    for (frames = 0; flip_view_update(1.0f / 60.0f); frames++) {
        point = flip_view_to_game(100.0f, 200.0f);
        point = flip_view_to_screen(point.x, point.y);
        CHECK(near(point.x, 100.0f) && near(point.y, 200.0f));
    }
    CHECK(frames > 5 && frames < 15);
    CHECK(SDL_RectsEqualFloat(&flip_view, &whole));

    // Looking at a corner doesn't show what's outside of the picture.
    flip_view_look_at(&corner);
    view = flip_view_wanted(false);
    flip_view_look_at(NULL);
    CHECK(view.x == 0.0f && view.y == 0.0f && view.w == 640.0f);
}

TEST(long_texts_break_into_lines)
{
    FlipLine lines[8];
    const char* text = "The quick brown fox\njumps over the lazy dog.";
    int width = flip_text_width(FLIP_TEXT_READ, "The quick brown");
    int count;
    int index;

    count = flip_text_wrap(FLIP_TEXT_READ, width, text, lines, 8);
    CHECK(count >= 4 && count <= 8);
    CHECK(strncmp(lines[0].start, "The quick brown", 15) == 0 && lines[0].length == 15);
    CHECK(strncmp(lines[1].start, "fox", 3) == 0 && lines[1].length == 3);
    CHECK(strncmp(lines[2].start, "jumps", 5) == 0);

    for (index = 0; index < count; index++) {
        char line[64] = "";

        memcpy(line, lines[index].start, (size_t)lines[index].length);
        CHECK(flip_text_width(FLIP_TEXT_READ, line) <= width + 1);
    }

    // A word that's too long for a line still ends up on the screen.
    CHECK(flip_text_wrap(FLIP_TEXT_READ, 40, "Donaudampfschiffahrt", lines, 8) > 1);
    CHECK(flip_text_wrap(FLIP_TEXT_READ, 1, "abc", lines, 8) == 3);

    CHECK(flip_text_wrap(FLIP_TEXT_READ, 100, "", lines, 8) == 0);
    CHECK(flip_text_wrap(FLIP_TEXT_READ, 100, "a\n\nb", lines, 8) == 3);
}

TEST(texts_are_windows_1252)
{
    // Windows-1252, not Latin-1 and not UTF-8: a long dash, a quote, an umlaut.
    CHECK(flip_text_width(FLIP_TEXT_READ, "\x97") > flip_text_width(FLIP_TEXT_READ, "\x96"));
    CHECK(flip_text_width(FLIP_TEXT_READ, "\x93") > 0);
    CHECK(flip_text_width(FLIP_TEXT_READ, "\xC4") == flip_text_width(FLIP_TEXT_READ, "A"));

    CHECK(flip_text_width(FLIP_TEXT_LABEL, "Arcanum") < flip_text_width(FLIP_TEXT_READ, "Arcanum"));
    CHECK(flip_text_width(FLIP_TEXT_READ, "Arcanum") < flip_text_width(FLIP_TEXT_TITLE, "Arcanum"));
}

// The direction for a push of the stick, in degrees from up and clockwise.
static int direction_at(float degrees, int last)
{
    float radians = degrees * SDL_PI_F / 180.0f;
    FlipStick stick = { sinf(radians), -cosf(radians) };

    return flip_direction_of(stick, last);
}

static const char* words_at(int ms)
{
    static char text[512];

    flip_subtitles_show(ms);
    flip_subtitles_describe(text, sizeof(text));
    return text;
}

static int read_words(const char* text)
{
    return flip_subtitles_read(SDL_strdup(text), strlen(text));
}

TEST(subtitles_follow_the_voice)
{
    CHECK_INT(read_words("\xEF\xBB\xBF" // some editors start a file with this
                               "1\r\n00:00:01,000 --> 00:00:02,500\r\nHello there,\r\nstranger.\r\n\r\n"
                               "2\r\n00:00:02,500 --> 00:00:04,000\r\n{\\an8}It\xE2\x80\x99s caf\xC3\xA9 time\xE2\x80\xA6\r\n\r\n"
                               "3\r\n01:00:05,000 --> 01:00:06,000\r\nBye"),
        3);

    CHECK_STR(words_at(999), "words=");
    CHECK_STR(words_at(1000), "top=0 words=Hello there, stranger.");
    CHECK_STR(words_at(2500), "top=1 words=It\x92s caf\xE9 time\x85");
    CHECK_STR(words_at(4000), "words=");
    CHECK_STR(words_at(3605500), "top=0 words=Bye");

    // Back to an earlier part, in case the sound ever jumps.
    CHECK_STR(words_at(2499), "top=0 words=Hello there, stranger.");

    flip_subtitles_close();
    CHECK_STR(words_at(1000), "words=");
}

TEST(long_subtitles_take_turns)
{
    char text[600] = "1\n00:00:00,000 --> 00:00:09,000\n";
    char first[512];
    int word;

    for (word = 1; word <= 40; word++) {
        snprintf(text + strlen(text), sizeof(text) - strlen(text), "word%d ", word);
    }
    CHECK_INT(read_words(text), 1);

    // Two lines at a time, and in the end everything was there.
    snprintf(first, sizeof(first), "%s", words_at(0));
    CHECK(strlen(first) > 60 && strlen(first) < 160);
    CHECK(strstr(first, "word1 ") != NULL && strstr(first, "word40") == NULL);
    CHECK(strcmp(first, words_at(4500)) != 0);
    CHECK(strstr(words_at(8999), "word40") != NULL);
    flip_subtitles_close();
}

TEST(broken_subtitles_do_no_harm)
{
    static const char* const broken[] = {
        "",
        "\n\n\n",
        "no times at all",
        "1\n00:00:01,000 --> 00:00:02,000",
        "1\n00:00:01,000 --> 00:00:02,000\n\nToo late",
        "1\n00:00:03,000 --> 00:00:02,000\nBackwards",
        "1\n-1:00:00,000 --> 00:00:02,000\nNegative",
        "1\n00:00:99999999999,000 --> 00:00:02,000\nHuge",
        "00:00 --> \xFF\xFE\xC3",
    };
    char many[16000] = "";
    int index;

    for (index = 0; index < (int)SDL_arraysize(broken); index++) {
        CHECK_INT(read_words(broken[index]), 0);
        CHECK_STR(words_at(1500), "words=");
    }

    // Two short words with a gap wider than the screen.
    snprintf(many, sizeof(many), "00:00:01,000 --> 00:00:02,000\nA%1000sB", "");
    CHECK_INT(read_words(many), 1);
    CHECK_STR(words_at(1500), "top=0 words=A B");
    many[0] = '\0';

    // One long word can't be broken into equal lines.
    snprintf(many, sizeof(many), "00:00:01,000 --> 99:00:00,000\n");
    memset(many + strlen(many), 'W', 1000);
    CHECK_INT(read_words(many), 1);
    CHECK(strlen(words_at(1500)) > 20);
    CHECK(strlen(words_at(350000000)) > 20);
    memset(many, 0, sizeof(many));

    // Cut off in the middle of a letter.
    CHECK_INT(read_words("00:00:01,000 --> 00:00:02,000\nCaf\xC3"), 1);
    CHECK_STR(words_at(1500), "top=0 words=Caf?");

    // More than there's room for.
    for (index = 0; index < 400; index++) {
        strcat(many, "00:00:01,000 --> 00:00:02,000\nA\n\n");
    }
    CHECK_INT(read_words(many), 256);
    flip_subtitles_close();
}

TEST(the_stick_walks_the_way_the_screen_shows)
{
    int degrees;

    CHECK(direction_at(0.0f, -1) == 0);
    CHECK(direction_at(90.0f, -1) == 2);
    CHECK(direction_at(180.0f, -1) == 4);
    CHECK(direction_at(270.0f, -1) == 6);

    // Along a wall, which runs at 27 degrees on the screen, and the corners of
    // the D-pad.
    CHECK(direction_at(63.4f, -1) == 1 && direction_at(45.0f, -1) == 1);
    CHECK(direction_at(116.6f, -1) == 3 && direction_at(135.0f, -1) == 3);
    CHECK(direction_at(243.4f, -1) == 5 && direction_at(225.0f, -1) == 5);
    CHECK(direction_at(296.6f, -1) == 7 && direction_at(315.0f, -1) == 7);

    // All around, without a gap: each direction comes once, in order.
    for (degrees = 1; degrees < 360; degrees++) {
        int change = direction_at((float)degrees, -1) - direction_at((float)degrees - 1.0f, -1);

        CHECK(change == 0 || change == 1 || change == -7);
    }

    // A thumb that trembles at a border doesn't change it.
    CHECK(direction_at(30.0f, 0) == 0 && direction_at(24.0f, 1) == 1);
    CHECK(direction_at(45.0f, 0) == 1);
}

void test_flip_suite(void)
{
    RUN(a_stick_has_a_dead_zone_and_a_soft_start);
    RUN(the_view_maps_positions_both_ways);
    RUN(long_texts_break_into_lines);
    RUN(texts_are_windows_1252);
    RUN(subtitles_follow_the_voice);
    RUN(long_subtitles_take_turns);
    RUN(broken_subtitles_do_no_harm);
    RUN(the_stick_walks_the_way_the_screen_shows);
}
