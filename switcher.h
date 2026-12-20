#ifndef CG_SWITCHER_H
#define CG_SWITCHER_H

#include <stdbool.h>
#include <wayland-server-core.h>

struct cg_seat;
struct cg_view;

/* A switcher can only cycle through a bounded set, and a kiosk is expected
 * to hold a handful of windows, so a fixed-capacity most-recently-used list
 * is plenty. */
#define CAGE_SWITCHER_MAX 32

/* An Alt+Tab window switcher.
 *
 * A kiosk compositor has no notion of a window stack to switch through: Cage
 * takes focus on map and on click, and otherwise shows exactly one maximised
 * view. To cycle *back* to the window that was showing before the current one,
 * the order has to be remembered somewhere; Cage has nowhere, so the switcher
 * keeps a most-recently-focused list here.
 *
 * While a chord is in progress (`cycling`, i.e. Alt is held) the list is
 * frozen into `ord`: each Tab advances `depth` through *that* copy, so Tab,
 * Tab walks forward through the windows that were there when Alt went down,
 * rather than bouncing between the last two. Releasing Alt keeps whichever
 * view the cycling ended on and promotes it to the front of the committed
 * list, so the next chord starts from there.
 *
 * Alt and Shift are tracked here, by their own key events, because a virtual
 * keyboard delivers keys without updating the keyboard's xkb state -- the
 * modifiers mask cannot be relied on. */
struct cg_switcher {
	struct cg_view *mru[CAGE_SWITCHER_MAX];
	int len;

	struct cg_view *ord[CAGE_SWITCHER_MAX];
	int ord_len;
	int depth;

	bool cycling;
	bool alt_down;
	bool shift_down;
};

/* Record `view` as the most recently focused, for the next switch. */
void switcher_note_focus(struct cg_switcher *sw, struct cg_view *view);
/* Drop `view` (it is going away). */
void switcher_forget(struct cg_switcher *sw, struct cg_view *view);

/* Alt+Tab handling, driven from the seat's key handlers. Return true when the
 * key was consumed (Tab) so the seat does not pass it on to the client. */
bool switcher_handle_key(struct cg_seat *seat, xkb_keysym_t sym, uint32_t modifiers, bool pressed);

#endif
