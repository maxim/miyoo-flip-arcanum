#ifndef ARCANUM_FLIP_KEYBOARD_H_
#define ARCANUM_FLIP_KEYBOARD_H_

// Our keyboard on the screen, for names, saves and notes. The same board and
// buttons as in our Baldur's Gate and Fallout.

typedef enum FlipKeyboardKind {
    // Every word starts with a capital.
    FLIP_KEYBOARD_NAME,
    // The same, but only with letters that a file's name can have.
    FLIP_KEYBOARD_FILE,
    // Several lines, and every sentence starts with a capital.
    FLIP_KEYBOARD_NOTE,
} FlipKeyboardKind;

// Starts with this text and takes up to `length` letters. `done` gets what was
// typed, and isn't called if the player cancels.
void flip_keyboard_open(FlipKeyboardKind kind,
    const char* title,
    const char* text,
    int length,
    void (*done)(const char* text));

#endif /* ARCANUM_FLIP_KEYBOARD_H_ */
