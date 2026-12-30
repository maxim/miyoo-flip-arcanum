#include "flip/subtitles.h"

#include <stdio.h>
#include <string.h>

#include <tig/tig.h>

#include "flip/flip.h"
#include "flip/font.h"
#include "flip/layer.h"
#include "flip/paint.h"
#include "flip/view.h"
#include "game/gamelib.h"
#include "game/settings.h"

// Text files beside the films, one for each voice, are Vsevolod Lahutin's idea, from
// Renaissance f8a75d7f (https://github.com/adraenor/arcanum-modern).

#define CUE_MAX 256
#define FILE_MAX (64 * 1024)

#define LINE_WIDTH 600
#define LINE_MAX 16

// More would cover too much, so a longer part is shown in turns.
#define LINES_SHOWN 2

#define MARGIN 10
#define PADDING 10

#define AT_TOP "{\\an8}"

// Something that's said, in milliseconds from the start.
typedef struct Cue {
    int start;
    int end;
    bool top;
    const char* text;
} Cue;

// Everything that's said in this film. The cues point into it.
static char* words;
static Cue cues[CUE_MAX];
static int cue_count;

// What's on the screen now, if anything, and the first line of it.
static const Cue* shown;
static int first_line;
static FlipLine lines[LINE_MAX];
static int line_count;

// ----- Reading them -----

// The files are in UTF-8, and our letters are in Windows-1252, which never takes more
// room. Line ends become the same everywhere, and there's never more than one space.
static void convert(char* text, size_t size)
{
    const char* from = text;
    char* to = text;

    while (size > 0 && *from != '\0') {
        Uint32 codepoint = SDL_StepUTF8(&from, &size);

        // The last one is an invisible mark at the start of some files.
        if (codepoint == '\n') {
            *to++ = '\n';
        } else if (codepoint == ' ' || codepoint == '\t') {
            if (to == text || to[-1] != ' ') {
                *to++ = ' ';
            }
        } else if (codepoint != '\r' && codepoint != 0xFEFF) {
            *to++ = (char)flip_font_letter(codepoint);
        }
    }
    *to = '\0';
}

static bool read_times(const char* line, Cue* cue)
{
    int from[4];
    int to[4];

    if (sscanf(line,
            "%2d:%2d:%2d,%3d --> %2d:%2d:%2d,%3d",
            &(from[0]), &(from[1]), &(from[2]), &(from[3]),
            &(to[0]), &(to[1]), &(to[2]), &(to[3]))
        != 8) {
        return false;
    }

    cue->start = ((from[0] * 60 + from[1]) * 60 + from[2]) * 1000 + from[3];
    cue->end = ((to[0] * 60 + to[1]) * 60 + to[2]) * 1000 + to[3];
    return cue->start >= 0 && cue->end > cue->start;
}

static void forget(void)
{
    SDL_free(words);
    words = NULL;
    cue_count = 0;
    shown = NULL;
    line_count = 0;
}

// Each part is a number, its times, and lines of text up to an empty one.
int flip_subtitles_read(char* text, size_t size)
{
    Cue* cue = NULL;
    char* line = text;

    forget();
    words = text;
    convert(text, size);

    while (line != NULL) {
        char* next = strchr(line, '\n');

        if (next != NULL) {
            *next++ = '\0';
        }

        if (line[0] == '\0') {
            cue = NULL;
        } else if (cue == NULL) {
            if (cue_count < CUE_MAX && read_times(line, &(cues[cue_count]))) {
                cue = &(cues[cue_count]);
                cue->text = NULL;
            }
        } else if (cue->text == NULL) {
            cue->top = strncmp(line, AT_TOP, strlen(AT_TOP)) == 0;
            cue->text = cue->top ? line + strlen(AT_TOP) : line;
            cue_count++;
        } else {
            // We break the lines ourselves, so this one goes on.
            line[-1] = ' ';
        }
        line = next;
    }

    return cue_count;
}

static char* load(const char* path, size_t* size)
{
    TigFile* stream = tig_file_fopen(path, "rb");
    char* text = NULL;
    int length;

    if (stream == NULL) {
        return NULL;
    }

    length = tig_file_filelength(stream);
    if (length > 0 && length <= FILE_MAX) {
        text = SDL_calloc(1, (size_t)length + 1);
        if (text != NULL && tig_file_fread(text, 1, (size_t)length, stream) != (size_t)length) {
            SDL_free(text);
            text = NULL;
        }
    }
    tig_file_fclose(stream);
    *size = (size_t)length;
    return text;
}

static bool has_files(const char* pattern)
{
    TigFileList files;
    bool found;

    tig_file_list_create(&files, pattern);
    found = files.count > 0;
    tig_file_list_destroy(&files);
    return found;
}

bool flip_subtitles_exist(void)
{
    return flip_enabled() && (has_files("movies\\*.srt") || has_files("sound\\speech\\slide\\*.srt"));
}

bool flip_subtitles_open(const char* media_path, int voice)
{
    const char* dot = strrchr(media_path, '.');
    int length = dot != NULL ? (int)(dot - media_path) : (int)strlen(media_path);
    char path[TIG_MAX_PATH];
    char* text;
    size_t size;

    forget();
    if (!flip_enabled() || settings_get_value(&settings, SUBTITLES_KEY) == 0) {
        return false;
    }

    // Better no words than those of another voice.
    if (voice > 0) {
        snprintf(path, sizeof(path), "%.*s.%d.srt", length, media_path, voice);
    } else {
        snprintf(path, sizeof(path), "%.*s.srt", length, media_path);
    }

    text = load(path, &size);
    return text != NULL && flip_subtitles_read(text, size) > 0;
}

void flip_subtitles_close(void)
{
    if (words != NULL) {
        forget();
        flip_redraw();
    }
}

// ----- Showing them -----

static void break_into_lines(const char* text)
{
    int width = LINE_WIDTH;

    line_count = flip_text_wrap(FLIP_TEXT_TITLE, width, text, NULL, 0);

    // Two lines of the same length are easier to read than a long and a short one.
    if (line_count == 2) {
        while (width > LINE_WIDTH / 2 && flip_text_wrap(FLIP_TEXT_TITLE, width - 10, text, NULL, 0) == 2) {
            width -= 10;
        }
    }

    line_count = SDL_min(line_count, LINE_MAX);
    flip_text_wrap(FLIP_TEXT_TITLE, width, text, lines, LINE_MAX);
}

void flip_subtitles_show(int ms)
{
    const Cue* cue = NULL;
    int line = 0;
    int index;

    for (index = 0; index < cue_count; index++) {
        if (ms >= cues[index].start && ms < cues[index].end) {
            cue = &(cues[index]);
        }
    }

    if (cue != shown) {
        line_count = 0;
        if (cue != NULL) {
            break_into_lines(cue->text);
        }
    }
    if (line_count > LINES_SHOWN) {
        int turns = (line_count + LINES_SHOWN - 1) / LINES_SHOWN;

        line = (int)((int64_t)(ms - cue->start) * turns / (cue->end - cue->start)) * LINES_SHOWN;
    }

    if (cue != shown || line != first_line) {
        shown = cue;
        first_line = line;
        flip_redraw();
    }
}

void flip_subtitles_draw(int picture_bottom)
{
    int count = SDL_min(line_count - first_line, LINES_SHOWN);
    int line_height = flip_text_line_height(FLIP_TEXT_TITLE);
    int space = FLIP_SCREEN_HEIGHT - picture_bottom - LINES_SHOWN * line_height;
    SDL_Rect rect = { 0, 0, 0, count * line_height };
    int index;

    if (shown == NULL || count <= 0) {
        return;
    }

    for (index = 0; index < count; index++) {
        rect.w = SDL_max(rect.w, flip_text_line_width(FLIP_TEXT_TITLE, &(lines[first_line + index])));
    }
    rect.x = (FLIP_SCREEN_WIDTH - rect.w) / 2;

    if (space >= 0) {
        // The first line is always at the same height, so the eyes know where to go.
        rect.y = picture_bottom + space / 2;
    } else {
        SDL_Rect backdrop;

        rect.y = shown->top ? MARGIN : FLIP_SCREEN_HEIGHT - MARGIN - rect.h;
        backdrop = (SDL_Rect) { rect.x - PADDING, rect.y - PADDING / 2, rect.w + 2 * PADDING, rect.h + PADDING };
        flip_backdrop(&backdrop);
    }

    for (index = 0; index < count; index++) {
        const FlipLine* line = &(lines[first_line + index]);

        flip_text_line((FLIP_SCREEN_WIDTH - flip_text_line_width(FLIP_TEXT_TITLE, line)) / 2,
            rect.y + index * line_height,
            FLIP_TEXT_TITLE,
            flip_color_text,
            line);
    }
}

// The film player draws by itself, not through our layers.
static void draw_over_movie(SDL_Renderer* renderer, const SDL_FRect* picture, double ms)
{
    flip_subtitles_show((int)ms);
    if (shown != NULL) {
        flip_paint_begin(renderer);
        flip_subtitles_draw((int)SDL_ceilf(picture->y + picture->h));
        flip_paint_end();
    }
}

void flip_subtitles_init(void)
{
#ifdef BINK_FFMPEG
    tig_movie_draw_over = draw_over_movie;
#endif
}

void flip_subtitles_describe(char* text, size_t size)
{
    int count = SDL_min(line_count - first_line, LINES_SHOWN);

    if (shown == NULL || count <= 0) {
        SDL_snprintf(text, size, "words=");
        return;
    }

    SDL_snprintf(text,
        size,
        "top=%d words=%.*s",
        shown->top,
        (int)(lines[first_line + count - 1].start + lines[first_line + count - 1].length - lines[first_line].start),
        lines[first_line].start);
}
