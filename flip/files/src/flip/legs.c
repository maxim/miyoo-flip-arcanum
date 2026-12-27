#include "flip/legs.h"

#include "flip/step.h"

// All of them once, and from the feet side by side to the next time.
#define PICTURES 10
#define SIDE_BY_SIDE (PICTURES / 2)

static int first;
static float whole;

static tig_art_id_t walking(tig_art_id_t art_id, int frame)
{
    return tig_art_id_frame_set(tig_art_id_anim_set(art_id, TIG_ART_ANIM_WALK), frame % PICTURES);
}

static float way_of(tig_art_id_t picture)
{
    TigArtFrameData data;

    return tig_art_frame_data(picture, &data) == TIG_OK ? flip_ground_distance(data.offset_x, data.offset_y) : 0.0f;
}

float flip_legs_whole_way(tig_art_id_t art_id)
{
    TigArtAnimData data;
    float way = 0.0f;
    int frame;

    if (tig_art_anim_data(art_id, &data) != TIG_OK) {
        return 0.0f;
    }

    for (frame = 0; frame < data.num_frames; frame++) {
        way += way_of(tig_art_id_frame_set(art_id, frame));
    }
    return way;
}

bool flip_legs_are_known(tig_art_id_t art_id)
{
    TigArtAnimData data;

    return tig_art_type(art_id) == TIG_ART_TYPE_CRITTER
        && tig_art_anim_data(walking(art_id, 0), &data) == TIG_OK
        && data.num_frames == PICTURES;
}

void flip_legs_go(tig_art_id_t art_id, int frame, float way)
{
    float so_far = 0.0f;
    int count;

    first = frame;
    whole = 0.0f;

    // Of all the times when the feet are side by side, the one that's nearest to the end.
    for (count = 1; count <= 2 * PICTURES; count++) {
        so_far += way_of(walking(art_id, frame + count));
        if ((frame + count) % SIDE_BY_SIDE == 0 && SDL_fabsf(so_far - way) < SDL_fabsf(whole - way)) {
            whole = so_far;
        }
    }
}

int flip_legs_at(tig_art_id_t art_id, float part)
{
    // A bit more, or the last picture might not come.
    float left = whole * part + 0.01f;
    int count;

    for (count = 0; count < 2 * PICTURES; count++) {
        left -= way_of(walking(art_id, first + count + 1));
        if (left < 0.0f) {
            break;
        }
    }

    return (first + count) % PICTURES;
}

// The engine's own choice, in `AGupdateAnimMove`.
bool flip_legs_are_heard(int frame)
{
    return frame == 3 || frame == 8;
}
