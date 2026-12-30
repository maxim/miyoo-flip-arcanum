// Flip: plays the movies with FFmpeg, in place of movie.c. They fill the screen
// in their own shape and leave the game's picture as it was.
#ifdef BINK_FFMPEG
#include "tig/movie.h"

#include <bink_ffmpeg.h>
#include <SDL3/SDL.h>

#include "tig/video.h"
#include "tig/window.h"

bool (*tig_movie_cancel)(void); // Flip: power off
void (*tig_movie_draw_over)(SDL_Renderer* renderer, const SDL_FRect* picture, double ms); // Flip: subtitles
static bool playing;
static bool gamepad_initialized;
static SDL_Joystick* pad;
static TigMovieFlags flags;
static SDL_Scancode skip_key;
static int skip_button;

int tig_movie_init(TigInitInfo* init_info)
{
    (void)init_info;
    gamepad_initialized = SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    return TIG_OK;
}

void tig_movie_exit(void)
{
    if (gamepad_initialized) {
        SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
    }
}

bool tig_movie_is_playing(void)
{
    return playing;
}

// The first one is the Flip's own, as in flip/pad.c.
static SDL_Joystick* open_pad(void)
{
    int count;
    SDL_JoystickID* ids = SDL_GetJoysticks(&count);
    SDL_Joystick* joystick = ids && count > 0 ? SDL_OpenJoystick(ids[0]) : NULL;
    SDL_free(ids);
    return joystick;
}

// Not just any key, because the Flip's buttons for the volume are keys too.
static bool key_skips(SDL_Scancode key)
{
    return key == SDL_SCANCODE_ESCAPE || key == SDL_SCANCODE_SPACE || key == SDL_SCANCODE_RETURN;
}

// Don't run the game input loop here: a skip must not also operate the menu.
static bool cancel_movie(void)
{
    SDL_Event event;
    bool skip = false;
    while (SDL_PollEvent(&event)) {
        if (event.type == SDL_EVENT_QUIT) {
            SDL_PushEvent(&event);
            return true;
        }

        if (event.type == SDL_EVENT_KEY_DOWN && !event.key.repeat
            && key_skips(event.key.scancode) && !(flags & TIG_MOVIE_IGNORE_KEYBOARD)) {
            skip_key = event.key.scancode;
            skip = true;
        }

        if (event.type == SDL_EVENT_JOYSTICK_BUTTON_DOWN && pad
            && event.jbutton.which == SDL_GetJoystickID(pad)) {
            enum { MIYOO_B = 0, MIYOO_A = 1, MIYOO_START = 7 };
            int button = event.jbutton.button;
            if (button == MIYOO_A || button == MIYOO_B || button == MIYOO_START) {
                skip_button = button;
                skip = true;
            }
        }
    }
    return skip || (tig_movie_cancel && tig_movie_cancel()); // Flip:
}

static bool skip_is_held(void)
{
    return (skip_key != SDL_SCANCODE_UNKNOWN && SDL_GetKeyboardState(NULL)[skip_key])
        || (skip_button != -1 && SDL_GetJoystickButton(pad, skip_button));
}

static bool show_frame(SDL_Renderer* renderer, SDL_Texture* texture, const BinkFrame* frame)
{
    int width;
    int height;

    // The SDL2 shim reports physical pixels for GetCurrentRenderOutputSize
    // even when RenderTexture takes logical coordinates.
    SDL_RendererLogicalPresentation mode;

    if (!SDL_GetRenderLogicalPresentation(renderer, &width, &height, &mode)
        || mode == SDL_LOGICAL_PRESENTATION_DISABLED) {
        if (!SDL_GetRenderOutputSize(renderer, &width, &height)) {
            return false;
        }
    }
    if (width <= 0 || height <= 0) {
        return false;
    }

    float scale = SDL_min((float)width / frame->width, (float)height / frame->height);
    float w = frame->width * scale;
    float h = frame->height * scale;
    SDL_FRect dest = { (width - w) / 2, (height - h) / 2, w, h };

    if (!SDL_UpdateYUVTexture(texture, NULL,
            frame->planes[0], frame->pitch[0],
            frame->planes[1], frame->pitch[1],
            frame->planes[2], frame->pitch[2])
        || !SDL_RenderClear(renderer)
        || !SDL_RenderTexture(renderer, texture, NULL, &dest)) {
        return false;
    }

    if (tig_movie_draw_over) {
        tig_movie_draw_over(renderer, &dest, frame->ms);
    }
    return SDL_RenderPresent(renderer);
}

int tig_movie_play(const char* path, TigMovieFlags movie_flags, int sound_track)
{
    SDL_Renderer* renderer;
    if (!path || tig_video_renderer_get(&renderer) != TIG_OK || playing) {
        return TIG_ERR_INVALID_PARAM;
    }

    BinkPlayer* player = bink_open(path, sound_track);
    if (!player) {
        return TIG_ERR_IO;
    }

    playing = true;
    flags = movie_flags;
    skip_key = SDL_SCANCODE_UNKNOWN;
    skip_button = -1;
    pad = gamepad_initialized ? open_pad() : NULL;

    // Discard old presses (including the one that started this movie).
    SDL_PumpEvents();
    SDL_FlushEvent(SDL_EVENT_KEY_DOWN);
    SDL_FlushEvent(SDL_EVENT_JOYSTICK_BUTTON_DOWN);

    // Leave the game surface, gamma, fade and software cursor untouched.
    SDL_Color color;
    SDL_GetRenderDrawColor(renderer, &color.r, &color.g, &color.b, &color.a);
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, SDL_ALPHA_OPAQUE);

    SDL_Texture* texture = NULL;
    BinkFrame frame;
    while (bink_next(player, &frame, cancel_movie)) {
        if (!texture) {
            texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_IYUV, SDL_TEXTUREACCESS_STREAMING,
                frame.width, frame.height);
        }
        if (!texture || !show_frame(renderer, texture, &frame)) {
            SDL_Log("Movie %s: %s", path, SDL_GetError());
            break;
        }
    }

    if (texture) {
        SDL_DestroyTexture(texture);
    }
    bink_close(player);

    // The menu acts on Escape *release*, and our own layer on any button that's
    // down. Consume it here like the RAD player, without spinning or eating a
    // quit request.
    while (skip_is_held() && !(tig_movie_cancel && tig_movie_cancel())) { // Flip: a held key must not block shutdown
        SDL_Event event;
        if (SDL_WaitEventTimeout(&event, 20) && event.type == SDL_EVENT_QUIT) {
            SDL_PushEvent(&event);
            break;
        }
    }
    if (pad) {
        SDL_CloseJoystick(pad);
        pad = NULL;
    }
    playing = false;

    SDL_SetRenderDrawColor(renderer, color.r, color.g, color.b, color.a);
    tig_video_invalidate_screen();
    tig_window_invalidate_rect(NULL);
    if (!(movie_flags & TIG_MOVIE_NO_FINAL_FLIP)) {
        tig_video_flip();
    }
    return TIG_OK;
}

#endif
