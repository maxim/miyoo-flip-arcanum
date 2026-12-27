#include "flip/paint.h"

#include <math.h>
#include <string.h>

#include "flip/font.h"
#include "flip/picture.h"
#include "flip/view.h"

#define MAX_QUADS 1024

#define HINT_SPACING 20

// Within the frame of a panel.
#define HINTS_WIDTH (FLIP_SCREEN_WIDTH - 36)

#define ELLIPSIS '\x85'

const SDL_Color flip_color_text = { 238, 228, 204, 255 };
const SDL_Color flip_color_muted = { 172, 157, 128, 255 };
const SDL_Color flip_color_gold = { 226, 184, 94, 255 };
const SDL_Color flip_color_ink = { 36, 24, 12, 255 };
const SDL_Color flip_color_good = { 112, 200, 92, 255 };
const SDL_Color flip_color_fair = { 238, 190, 62, 255 };
const SDL_Color flip_color_poor = { 230, 74, 52, 255 };

static const SDL_Color color_dim = { 8, 6, 4, 140 };
static const SDL_Color color_backdrop = { 14, 10, 6, 190 };
static const SDL_Color color_edge = { 14, 10, 6, 215 };
static const SDL_Color color_panel = { 32, 22, 14, 242 };
static const SDL_Color color_brass = { 158, 118, 58, 255 };
static const SDL_Color color_brass_dark = { 92, 66, 34, 255 };
static const SDL_Color color_focus = { 112, 76, 30, 255 };
static const SDL_Color color_button = { 232, 222, 196, 255 };
static const SDL_Color color_button_off = { 118, 106, 84, 255 };

static SDL_Renderer* renderer;

// Everything is drawn from one texture, so it can go out in one go.
static SDL_Vertex vertices[MAX_QUADS * 4];
static int indices[MAX_QUADS * 6];
static int quad_count;

static void flush(void)
{
    if (quad_count > 0) {
        SDL_RenderGeometry(renderer, flip_font_texture(renderer), vertices, quad_count * 4, indices, quad_count * 6);
        quad_count = 0;
    }
}

static SDL_FColor to_float(SDL_Color color)
{
    return (SDL_FColor) { color.r / 255.0f, color.g / 255.0f, color.b / 255.0f, color.a / 255.0f };
}

static void set_vertex(int index, float x, float y, float u, float v, SDL_FColor color)
{
    SDL_Point size = flip_font_texture_size();

    vertices[index].position = (SDL_FPoint) { x, y };
    vertices[index].color = color;
    vertices[index].tex_coord = (SDL_FPoint) { u / (float)size.x, v / (float)size.y };
}

// Makes room for one more and says where its four corners go.
static int next_quad(void)
{
    static const int corners[6] = { 0, 1, 2, 2, 1, 3 };
    int first;
    int index;

    if (quad_count == MAX_QUADS) {
        flush();
    }

    first = quad_count * 4;
    for (index = 0; index < 6; index++) {
        indices[quad_count * 6 + index] = first + corners[index];
    }
    quad_count++;
    return first;
}

static void add_quad(const SDL_FRect* from, const SDL_FRect* to, SDL_Color color)
{
    SDL_FColor tint = to_float(color);
    int first = next_quad();

    set_vertex(first, to->x, to->y, from->x, from->y, tint);
    set_vertex(first + 1, to->x + to->w, to->y, from->x + from->w, from->y, tint);
    set_vertex(first + 2, to->x, to->y + to->h, from->x, from->y + from->h, tint);
    set_vertex(first + 3, to->x + to->w, to->y + to->h, from->x + from->w, from->y + from->h, tint);
}

void flip_paint_begin(SDL_Renderer* new_renderer)
{
    renderer = new_renderer;
}

void flip_paint_end(void)
{
    flush();
}

void flip_paint_forget_textures(void)
{
    flip_font_forget_texture();
    flip_picture_forget_textures();
}

// ----- Text -----

static float measure(int size, const char* text, int length)
{
    float width = 0.0f;
    int index;

    for (index = 0; index < length; index++) {
        unsigned char next = index + 1 < length ? (unsigned char)text[index + 1] : 0;

        width += flip_font_advance(size, (unsigned char)text[index], next);
    }

    return width;
}

static int round_up(float value)
{
    return (int)ceilf(value);
}

int flip_text_width(int size, const char* text)
{
    return round_up(measure(size, text, (int)strlen(text)));
}

int flip_text_line_height(int size)
{
    return flip_font_metrics(size).line_height;
}

static void draw_letter(float pen, int baseline, int size, SDL_Color color, unsigned char letter)
{
    // To the nearest half pixel.
    int halves = (int)floorf(pen * 2.0f + 0.5f);
    const FlipGlyph* glyph = flip_font_glyph(size, letter, (halves & 1) != 0);
    SDL_FRect from;
    SDL_FRect to;

    if (glyph->source.w == 0) {
        return;
    }

    SDL_RectToFRect(&(glyph->source), &from);
    to.x = (float)((halves >> 1) + glyph->left);
    to.y = (float)(baseline + glyph->top);
    to.w = from.w;
    to.h = from.h;
    add_quad(&from, &to, color);
}

static int draw_letters(int x, int y, int size, SDL_Color color, const char* text, int length)
{
    int baseline = y + flip_font_metrics(size).ascent;
    float pen = (float)x;
    int index;

    for (index = 0; index < length; index++) {
        unsigned char next = index + 1 < length ? (unsigned char)text[index + 1] : 0;

        draw_letter(pen, baseline, size, color, (unsigned char)text[index]);
        pen += flip_font_advance(size, (unsigned char)text[index], next);
    }

    return round_up(pen);
}

int flip_text(int x, int y, int size, SDL_Color color, const char* text)
{
    return draw_letters(x, y, size, color, text, (int)strlen(text));
}

int flip_text_outlined(int x, int y, int size, SDL_Color color, const char* text)
{
    int length = (int)strlen(text);
    int dx;
    int dy;

    for (dy = -1; dy <= 2; dy++) {
        for (dx = -1; dx <= 1; dx++) {
            if (dx != 0 || dy != 0) {
                draw_letters(x + dx, y + dy, size, color_edge, text, length);
            }
        }
    }

    return draw_letters(x, y, size, color, text, length);
}

int flip_text_fitted(int x, int y, int width, int size, SDL_Color color, const char* text)
{
    int length = (int)strlen(text);
    char ellipsis[2] = { ELLIPSIS, '\0' };
    int room;

    if (round_up(measure(size, text, length)) <= width) {
        return draw_letters(x, y, size, color, text, length);
    }

    room = width - flip_text_width(size, ellipsis);
    while (length > 0 && round_up(measure(size, text, length)) > room) {
        length--;
    }
    while (length > 0 && text[length - 1] == ' ') {
        length--;
    }

    x = draw_letters(x, y, size, color, text, length);
    return flip_text(x, y, size, color, ellipsis);
}

void flip_text_shorten(char* text, int size, int width)
{
    size_t length = strlen(text);

    while (length > 1 && flip_text_width(size, text) > width) {
        text[--length] = '\0';
        text[length - 1] = ELLIPSIS;
    }
}

// How many letters of this text go into one line. `next` is where the line
// after it starts.
static int line_length(int size, int width, const char* text, const char** next)
{
    float used = 0.0f;
    int last_space = -1;
    int index;

    for (index = 0; text[index] != '\0' && text[index] != '\n'; index++) {
        if (text[index] == ' ') {
            last_space = index;
        }

        used += flip_font_advance(size, (unsigned char)text[index], (unsigned char)text[index + 1]);
        if (used > (float)width && text[index] != ' ' && index > 0) {
            // A word that's too long for any line gets broken anywhere.
            int length = last_space > 0 ? last_space : index;

            *next = text + length;
            while (**next == ' ') {
                (*next)++;
            }
            return length;
        }
    }

    *next = text[index] == '\n' ? text + index + 1 : text + index;
    return index;
}

int flip_text_wrap(int size, int width, const char* text, FlipLine* lines, int max)
{
    int count = 0;

    while (*text != '\0') {
        const char* next;
        int length = line_length(size, width, text, &next);

        if (lines != NULL && count < max) {
            lines[count].start = text;
            lines[count].length = length;
        }

        count++;
        text = next;
    }

    return count;
}

int flip_text_line(int x, int y, int size, SDL_Color color, const FlipLine* line)
{
    return draw_letters(x, y, size, color, line->start, line->length);
}

int flip_text_line_width(int size, const FlipLine* line)
{
    return round_up(measure(size, line->start, line->length));
}

int flip_text_block_height(int width, int size, const char* text)
{
    return flip_text_wrap(size, width, text, NULL, 0) * flip_text_line_height(size);
}

int flip_text_block(int x, int y, int width, int size, SDL_Color color, const char* text)
{
    int top = y;

    while (*text != '\0') {
        const char* next;
        int length = line_length(size, width, text, &next);

        draw_letters(x, y, size, color, text, length);
        y += flip_text_line_height(size);
        text = next;
    }

    return y - top;
}

// ----- Areas -----

static void fill(float x, float y, float width, float height, SDL_Color color)
{
    SDL_FPoint solid = flip_font_solid();
    SDL_FRect from = { solid.x, solid.y, 0.0f, 0.0f };
    SDL_FRect to = { x, y, width, height };

    add_quad(&from, &to, color);
}

void flip_fill(const SDL_Rect* rect, SDL_Color color)
{
    fill((float)rect->x, (float)rect->y, (float)rect->w, (float)rect->h, color);
}

void flip_fill_shape(const SDL_FPoint corners[4], SDL_Color color)
{
    SDL_FPoint solid = flip_font_solid();
    SDL_FColor tint = to_float(color);
    int first = next_quad();
    int index;

    for (index = 0; index < 4; index++) {
        set_vertex(first + index, corners[index].x, corners[index].y, solid.x, solid.y, tint);
    }
}

void flip_line(SDL_FPoint from, SDL_FPoint to, float width, SDL_Color color)
{
    float length = hypotf(to.x - from.x, to.y - from.y);
    float dx;
    float dy;

    if (length <= 0.0f) {
        return;
    }

    // Half the width to either side.
    dx = -(to.y - from.y) / length * width / 2.0f;
    dy = (to.x - from.x) / length * width / 2.0f;
    flip_fill_shape((SDL_FPoint[4]) {
                        { from.x + dx, from.y + dy },
                        { to.x + dx, to.y + dy },
                        { from.x - dx, from.y - dy },
                        { to.x - dx, to.y - dy },
                    },
        color);
}

void flip_fill_round(const SDL_Rect* rect, int radius, SDL_Color color)
{
    SDL_Rect disc = flip_font_disc(radius);
    float r = (float)disc.w / 2.0f;
    float x = (float)rect->x;
    float y = (float)rect->y;
    float w = (float)rect->w;
    float h = (float)rect->h;
    int corner;

    // The corners are quarters of a disc.
    for (corner = 0; corner < 4; corner++) {
        float right = (float)(corner & 1);
        float bottom = (float)(corner >> 1);
        SDL_FRect from = { (float)disc.x + right * r, (float)disc.y + bottom * r, r, r };
        SDL_FRect to = { x + right * (w - r), y + bottom * (h - r), r, r };

        add_quad(&from, &to, color);
    }

    fill(x + r, y, w - 2.0f * r, r, color);
    fill(x, y + r, w, h - 2.0f * r, color);
    fill(x + r, y + h - r, w - 2.0f * r, r, color);
}

void flip_dim(void)
{
    fill(0.0f, 0.0f, FLIP_SCREEN_WIDTH, FLIP_SCREEN_HEIGHT, color_dim);
}

static SDL_Rect shrink(const SDL_Rect* rect, int by)
{
    return (SDL_Rect) { rect->x + by, rect->y + by, rect->w - 2 * by, rect->h - 2 * by };
}

void flip_panel(const SDL_Rect* rect)
{
    SDL_Color solid_panel = color_panel;
    SDL_Rect dark_edge = shrink(rect, 2);
    SDL_Rect inner_edge = shrink(rect, 4);
    SDL_Rect inside = shrink(rect, 5);

    // Two thin lines of brass, as on the game's own instruments.
    solid_panel.a = 255;
    flip_fill_round(rect, 9, color_brass);
    flip_fill_round(&dark_edge, 7, solid_panel);
    flip_fill_round(&inner_edge, 5, color_brass_dark);
    flip_fill_round(&inside, 4, solid_panel);
}

void flip_focus(const SDL_Rect* rect)
{
    SDL_Rect inside = shrink(rect, 1);

    flip_fill_round(rect, 5, color_brass);
    flip_fill_round(&inside, 4, color_focus);
}

void flip_backdrop(const SDL_Rect* rect)
{
    flip_fill_round(rect, 6, color_backdrop);
}

void flip_backdrop_faded(const SDL_Rect* rect, float strength)
{
    SDL_Color color = color_backdrop;

    color.a = (Uint8)((float)color.a * strength);
    flip_fill_round(rect, 6, color);
}

void flip_bar(const SDL_Rect* rect, float filled, SDL_Color color)
{
    SDL_Rect inside = shrink(rect, 1);

    flip_fill(rect, color_edge);
    inside.w = (int)roundf((float)inside.w * SDL_clamp(filled, 0.0f, 1.0f));
    if (inside.w > 0) {
        flip_fill(&inside, color);
    }
}

void flip_rule(int x, int y, int width)
{
    SDL_Rect line = { x, y, width, 1 };

    flip_fill(&line, color_brass_dark);
}

void flip_scrollbar(const SDL_Rect* track, int first, int shown, int total)
{
    SDL_Rect thumb = *track;

    if (shown >= total) {
        return;
    }

    thumb.h = SDL_max(track->h * shown / total, 16);
    thumb.y += (track->h - thumb.h) * SDL_min(first, total - shown) / (total - shown);

    flip_fill(track, color_edge);
    flip_fill(&thumb, color_brass);
}

// ----- Buttons -----

static const char* button_label(FlipButton button)
{
    static const char* const labels[] = {
        "A",
        "B",
        "X",
        "Y",
        "L1",
        "R1",
        "L2",
        "R2",
        "L3",
        "R3",
        "Select",
        "Start",
    };

    return button < FLIP_UP ? labels[button] : NULL;
}

// The label is a size smaller than the text around it.
static int label_size(int size)
{
    return size > FLIP_TEXT_READ ? FLIP_TEXT_READ : FLIP_TEXT_LABEL;
}

static int button_height(int size)
{
    return size + 2;
}

int flip_button_width(int size, FlipButton button)
{
    int height = button_height(size);

    if (button <= FLIP_Y || button >= FLIP_UP) {
        return height;
    }

    return flip_text_width(label_size(size), button_label(button)) + height / 2;
}

// A cross with the arm for this direction lit up.
static void draw_dpad(const SDL_Rect* rect, FlipButton button)
{
    int arm = rect->w / 3;
    int middle = (rect->w - arm) / 2;
    SDL_Rect across = { rect->x, rect->y + middle, rect->w, arm };
    SDL_Rect along = { rect->x + middle, rect->y, arm, rect->h };
    SDL_Rect lit = { rect->x + middle, rect->y + middle, arm, arm };
    SDL_Rect edge;

    edge = shrink(&across, -1);
    flip_fill_round(&edge, 2, color_edge);
    edge = shrink(&along, -1);
    flip_fill_round(&edge, 2, color_edge);
    flip_fill(&across, color_button_off);
    flip_fill(&along, color_button_off);

    lit.x += middle * ((button == FLIP_RIGHT) - (button == FLIP_LEFT));
    lit.y += middle * ((button == FLIP_DOWN) - (button == FLIP_UP));
    flip_fill(&lit, color_button);
}

int flip_button(int x, int y, int size, FlipButton button)
{
    int height = button_height(size);
    SDL_Rect rect = { x, y + (flip_text_line_height(size) - height) / 2, flip_button_width(size, button), height };
    SDL_Rect edge = shrink(&rect, -1);
    int small = label_size(size);
    const char* label = button_label(button);

    if (label == NULL) {
        draw_dpad(&rect, button);
        return rect.x + rect.w;
    }

    flip_fill_round(&edge, edge.h / 2, color_edge);
    flip_fill_round(&rect, rect.h / 2, color_button);
    flip_text(rect.x + (rect.w - flip_text_width(small, label) + 1) / 2,
        rect.y + (rect.h - flip_text_line_height(small)) / 2,
        small,
        flip_color_ink,
        label);
    return rect.x + rect.w;
}

static int hint_gap(int size)
{
    return size / 3;
}

int flip_hint(int x, int y, int size, FlipButton button, const char* label)
{
    x = flip_button(x, y, size, button);
    return flip_text_outlined(x + hint_gap(size), y, size, flip_color_text, label);
}

int flip_hint_width(int size, FlipButton button, const char* label)
{
    return flip_button_width(size, button) + hint_gap(size) + flip_text_width(size, label);
}

static bool has_label(const FlipHint* hint)
{
    return hint->label != NULL && hint->label[0] != '\0';
}

static int hints_width(int size, const FlipHint* hints, int count)
{
    int width = -HINT_SPACING;
    int index;

    for (index = 0; index < count; index++) {
        if (has_label(&(hints[index]))) {
            width += flip_hint_width(size, hints[index].button, hints[index].label) + HINT_SPACING;
        }
    }

    return width;
}

void flip_hints(int y, const FlipHint* hints, int count)
{
    int size = FLIP_TEXT_READ;
    int width = hints_width(size, hints, count);
    int x;
    int index;

    // Six of them can be too much for one line.
    if (width > HINTS_WIDTH) {
        size = FLIP_TEXT_LABEL;
        width = hints_width(size, hints, count);
        y += (flip_text_line_height(FLIP_TEXT_READ) - flip_text_line_height(size)) / 2;
    }

    x = (FLIP_SCREEN_WIDTH - width) / 2;
    for (index = 0; index < count; index++) {
        if (has_label(&(hints[index]))) {
            x = flip_hint(x, y, size, hints[index].button, hints[index].label) + HINT_SPACING;
        }
    }
}

// ----- The game's pictures -----

static bool draw_picture(const SDL_Rect* rect, tig_art_id_t art_id, Uint8 brightness)
{
    SDL_Texture* picture = flip_picture_texture(renderer, art_id, rect->w, rect->h);
    SDL_FRect to;
    float scale;

    if (picture == NULL) {
        return false;
    }

    scale = SDL_min((float)rect->w / (float)picture->w, (float)rect->h / (float)picture->h);
    scale = SDL_min(scale, 1.0f);
    to.w = roundf((float)picture->w * scale);
    to.h = roundf((float)picture->h * scale);
    to.x = (float)rect->x + floorf(((float)rect->w - to.w) / 2.0f);
    to.y = (float)rect->y + floorf(((float)rect->h - to.h) / 2.0f);

    // It has its own texture, so what's beneath has to be drawn first.
    flush();
    SDL_SetTextureColorMod(picture, brightness, brightness, brightness);
    SDL_RenderTexture(renderer, picture, NULL, &to);
    return true;
}

bool flip_picture(const SDL_Rect* rect, tig_art_id_t art_id)
{
    return draw_picture(rect, art_id, 255);
}

bool flip_picture_dimmed(const SDL_Rect* rect, tig_art_id_t art_id)
{
    return draw_picture(rect, art_id, 90);
}

bool flip_picture_buffer(const SDL_Rect* rect, TigVideoBuffer* video_buffer)
{
    TigVideoBufferData data;
    SDL_Surface* surface;
    SDL_Texture* picture = NULL;
    SDL_FRect to;
    float scale;

    if (tig_video_buffer_lock(video_buffer) != TIG_OK) {
        return false;
    }

    // Made anew every time, because nobody tells us when the buffer changes.
    // That's quick enough for the one picture a page shows.
    tig_video_buffer_data(video_buffer, &data);
    surface = SDL_CreateSurfaceFrom(data.width, data.height, SDL_PIXELFORMAT_XRGB8888, data.pixels, data.pitch);
    if (surface != NULL) {
        picture = SDL_CreateTextureFromSurface(renderer, surface);
        SDL_DestroySurface(surface);
    }
    tig_video_buffer_unlock(video_buffer);

    if (picture == NULL) {
        return false;
    }

    scale = SDL_min((float)rect->w / (float)data.width, (float)rect->h / (float)data.height);
    to.w = roundf((float)data.width * scale);
    to.h = roundf((float)data.height * scale);
    to.x = (float)rect->x + floorf(((float)rect->w - to.w) / 2.0f);
    to.y = (float)rect->y + floorf(((float)rect->h - to.h) / 2.0f);

    flush();
    SDL_RenderTexture(renderer, picture, NULL, &to);
    SDL_DestroyTexture(picture);
    return true;
}

bool flip_portrait(const SDL_Rect* rect, int portrait)
{
    SDL_Texture* picture = flip_picture_portrait(renderer, portrait);
    SDL_FRect to;

    if (picture == NULL) {
        return false;
    }

    SDL_RectToFRect(rect, &to);
    flush();
    SDL_RenderTexture(renderer, picture, NULL, &to);
    return true;
}
