/* The virtual gamepad: what the touch overlay (Kotlin) and a real pad report, in
   the layout the game expects (SDL's Xbox layout, see linux/window.c).

   The overlay does the hit testing and the dead zones, in its own coordinates, and
   pushes the result here with one JNI call per touch event. This file only holds
   the state, atomically, so the game's render thread can read it every frame
   without a lock. */
#ifndef ANDROID_INPUT_H
#define ANDROID_INPUT_H
#include <stdint.h>

/* the SDL_GameControllerButton numbers the game uses */
enum {
    PAD_A = 0, PAD_B = 1, PAD_X = 2, PAD_Y = 3,
    PAD_BACK = 4, PAD_GUIDE = 5, PAD_START = 6,
    PAD_LEFTSTICK = 7, PAD_RIGHTSTICK = 8,
    PAD_LEFTSHOULDER = 9, PAD_RIGHTSHOULDER = 10,
    PAD_DPAD_UP = 11, PAD_DPAD_DOWN = 12, PAD_DPAD_LEFT = 13, PAD_DPAD_RIGHT = 14
};
/* SDL_GameControllerAxis */
enum { AXIS_LEFTX = 0, AXIS_LEFTY = 1, AXIS_RIGHTX = 2, AXIS_RIGHTY = 3, AXIS_TRIGGERLEFT = 4, AXIS_TRIGGERRIGHT = 5 };

/* buttons: bits 0..14 as above; axes in thousandths of the SDL range (-32768..32767) */
void android_pad_set(unsigned buttons, int lx, int ly, int rx, int ry, int lt, int rt);
int android_pad_button(int button);
int android_pad_axis(int axis);
int android_pad_connected(void);

/* The pad replaced by a real controller while one is plugged in. */
void android_pad_external(int connected, unsigned buttons, int lx, int ly, int rx, int ry, int lt, int rt);

/* back / menu from the keyboard of the phone */
void android_input_quit_request(void);
int android_input_should_quit(void);
void android_input_clear_quit(void);

/* called from a thread that is not the game's to make a change visible */
void android_input_flush(void);

#endif
