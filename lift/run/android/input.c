/* input.c: the pad state. Plain C, no JNI and no GL, so it can be tested on the
   host (test/input_test.c). */
#include "input.h"

/* Everything is an int, accessed atomically: the overlay writes from the UI
   thread, the game reads from its render thread, and neither may tear a value. */
static int buttons_, lx_, ly_, rx_, ry_, lt_, rt_, connected_ = 1;
static int ext_connected, ext_buttons, ext_lx, ext_ly, ext_rx, ext_ry, ext_lt, ext_rt;
static int quit_;

static void store(int *p, int v) { __atomic_store_n(p, v, __ATOMIC_RELAXED); }
static int load(int *p) { return __atomic_load_n(p, __ATOMIC_RELAXED); }

void android_pad_set(unsigned buttons, int lx, int ly, int rx, int ry, int lt, int rt) {
    store(&buttons_, (int)buttons);
    store(&lx_, lx);
    store(&ly_, ly);
    store(&rx_, rx);
    store(&ry_, ry);
    store(&lt_, lt);
    store(&rt_, rt);
}

void android_pad_external(int connected, unsigned buttons, int lx, int ly, int rx, int ry, int lt, int rt) {
    store(&ext_buttons, (int)buttons);
    store(&ext_lx, lx);
    store(&ext_ly, ly);
    store(&ext_rx, rx);
    store(&ext_ry, ry);
    store(&ext_lt, lt);
    store(&ext_rt, rt);
    store(&ext_connected, connected);
}

int android_pad_button(int button) {
    if (button < 0 || button > 14) return 0;
    if (load(&ext_connected)) return (load(&ext_buttons) >> button) & 1;
    if (!load(&connected_)) return 0;
    return (load(&buttons_) >> button) & 1;
}

int android_pad_axis(int axis) {
    int v;
    if (load(&ext_connected)) {
        switch (axis) {
        case AXIS_LEFTX: v = load(&ext_lx); break;
        case AXIS_LEFTY: v = load(&ext_ly); break;
        case AXIS_RIGHTX: v = load(&ext_rx); break;
        case AXIS_RIGHTY: v = load(&ext_ry); break;
        case AXIS_TRIGGERLEFT: v = load(&ext_lt); break;
        case AXIS_TRIGGERRIGHT: v = load(&ext_rt); break;
        default: v = 0;
        }
    } else {
        switch (axis) {
        case AXIS_LEFTX: v = load(&lx_); break;
        case AXIS_LEFTY: v = load(&ly_); break;
        case AXIS_RIGHTX: v = load(&rx_); break;
        case AXIS_RIGHTY: v = load(&ry_); break;
        case AXIS_TRIGGERLEFT: v = load(&lt_); break;
        case AXIS_TRIGGERRIGHT: v = load(&rt_); break;
        default: v = 0;
        }
    }
    return v;
}

int android_pad_connected(void) { return load(&ext_connected) || load(&connected_); }

void android_input_quit_request(void) { store(&quit_, 1); }
int android_input_should_quit(void) { return load(&quit_); }
void android_input_clear_quit(void) { store(&quit_, 0); }
void android_input_flush(void) { __atomic_thread_fence(__ATOMIC_SEQ_CST); }
