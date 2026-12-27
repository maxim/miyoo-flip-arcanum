#include "test_harness.h"

#include <math.h>
#include <string.h>

#include "flip/pad.h"
#include "flip/paint.h"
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
    RUN(the_stick_walks_the_way_the_screen_shows);
}
