#ifndef ARCANUM_FLIP_PICTURE_H_
#define ARCANUM_FLIP_PICTURE_H_

#include <SDL3/SDL.h>
#include <tig/tig.h>

// The game's pictures as textures. Only paint.c needs this. The last ones used
// are kept. Returns NULL if there's no such picture. `width` and `height` say
// into how much room it goes: if that's much less than the picture's own size,
// the texture is smaller too.
SDL_Texture* flip_picture_texture(SDL_Renderer* renderer, tig_art_id_t art_id, int width, int height);

// The same for a portrait, by its number. The large version, if there is one.
SDL_Texture* flip_picture_portrait(SDL_Renderer* renderer, int portrait);

void flip_picture_forget_textures(void);

#endif /* ARCANUM_FLIP_PICTURE_H_ */
