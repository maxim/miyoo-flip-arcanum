#include "flip/flip.h"
#include "flip/grounds.h"
#include "flip/guide.h"
#include "flip/paint.h"
#include "flip/since.h"
#include "flip/view.h"

// The game's box with a question or a message, drawn by us in large type. The
// game's own box is left out (flip.c).

#define PANEL_WIDTH 440
#define PADDING 24
#define GAP 18

static TigWindowModalDialogInfo info;

static bool is_open(void)
{
    tig_window_handle_t window_handle;

    return tig_window_modal_dialog_get(&info, &window_handle);
}

// More about it, below what the game asks. Usually empty.
static char more[160];

void flip_question_quit(bool asks, bool in_game)
{
    more[0] = '\0';
    if (asks && in_game) {
        flip_since_text(more, sizeof(more));
    }
}

static bool has_choice(void)
{
    return info.type == TIG_WINDOW_MODAL_DIALOG_TYPE_OK_CANCEL;
}

static bool press(FlipButton button)
{
    if (button != FLIP_A && button != FLIP_B) {
        return true;
    }

    if (has_choice()) {
        tig_window_modal_dialog_answer(button == FLIP_A
                ? TIG_WINDOW_MODAL_DIALOG_CHOICE_OK
                : TIG_WINDOW_MODAL_DIALOG_CHOICE_CANCEL);
    } else {
        // Only one answer is possible.
        tig_window_modal_dialog_answer(info.type == TIG_WINDOW_MODAL_DIALOG_TYPE_OK
                ? TIG_WINDOW_MODAL_DIALOG_CHOICE_OK
                : TIG_WINDOW_MODAL_DIALOG_CHOICE_CANCEL);
    }

    return true;
}

static void draw_answers(int y)
{
    int x;

    if (!has_choice()) {
        x = (FLIP_SCREEN_WIDTH - flip_hint_width(FLIP_TEXT_READ, FLIP_A, "OK")) / 2;
        flip_hint(x, y, FLIP_TEXT_READ, FLIP_A, "OK");
        return;
    }

    x = (FLIP_SCREEN_WIDTH - PANEL_WIDTH) / 2 + PADDING;
    flip_hint(x, y, FLIP_TEXT_READ, FLIP_A, "Yes");

    x += PANEL_WIDTH - 2 * PADDING - flip_hint_width(FLIP_TEXT_READ, FLIP_B, "No");
    flip_hint(x, y, FLIP_TEXT_READ, FLIP_B, "No");
}

static void draw(void)
{
    int width = PANEL_WIDTH - 2 * PADDING;
    int text_height = flip_text_block_height(width, FLIP_TEXT_READ, info.text);
    int more_height = more[0] != '\0' ? flip_text_block_height(width, FLIP_TEXT_READ, more) + 8 : 0;
    SDL_Rect panel;

    panel.w = PANEL_WIDTH;
    panel.h = 2 * PADDING + text_height + more_height + GAP + flip_text_line_height(FLIP_TEXT_READ);
    panel.x = (FLIP_SCREEN_WIDTH - panel.w) / 2;
    panel.y = (FLIP_SCREEN_HEIGHT - panel.h) / 2;

    flip_dim();
    flip_panel(&panel);
    flip_text_block(panel.x + PADDING, panel.y + PADDING, width, FLIP_TEXT_READ, flip_color_text, info.text);
    if (more[0] != '\0') {
        flip_text_block(panel.x + PADDING, panel.y + PADDING + text_height + 8, width, FLIP_TEXT_READ, flip_color_gold, more);
    }
    draw_answers(panel.y + PADDING + text_height + more_height + GAP);
}

static void guide(void)
{
    if (has_choice()) {
        flip_guide_button(FLIP_A, "Yes", NULL);
        flip_guide_button(FLIP_B, "No", NULL);
    } else {
        flip_guide_button(FLIP_A, "OK", NULL);
    }
}

static void describe(char* text, size_t size)
{
    SDL_snprintf(text, size, "%s %s", info.text, more);
}

const FlipLayer flip_question_layer = {
    .name = "question",
    .still = FLIP_STILL_IN_FIGHT,
    .active = is_open,
    .view = FLIP_VIEW_SAME,
    .press = press,
    .draw = draw,
    .guide = guide,
    .describe = describe,
};
