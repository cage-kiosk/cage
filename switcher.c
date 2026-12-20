/*
 * Cage: A Wayland kiosk.
 *
 * See switcher.h for what this is and why it exists.
 */

#include <stdlib.h>
#include <string.h>

#include <wayland-server-core.h>
#include <wlr/util/log.h>
#include <xkbcommon/xkbcommon.h>

#include "seat.h"
#include "server.h"
#include "switcher.h"
#include "view.h"

static int
switcher_index(struct cg_switcher *sw, struct cg_view *view)
{
	for (int i = 0; i < sw->len; i++) {
		if (sw->mru[i] == view) {
			return i;
		}
	}
	return -1;
}

void
switcher_note_focus(struct cg_switcher *sw, struct cg_view *view)
{
	if (view == NULL) {
		return;
	}

	int idx = switcher_index(sw, view);

	if (sw->cycling && idx >= 0) {
		/* Mid-chord the committed order is frozen (the chord reads `ord`),
		 * so reordering it now would only corrupt the next one. */
		return;
	}

	if (idx == 0) {
		return;
	}

	if (idx < 0) {
		/* A view we have not seen: shift the list down to make room. */
		if (sw->len == CAGE_SWITCHER_MAX) {
			sw->len--;
		}
		memmove(&sw->mru[1], &sw->mru[0], sw->len * sizeof(sw->mru[0]));
		sw->len++;
	} else {
		memmove(&sw->mru[1], &sw->mru[0], idx * sizeof(sw->mru[0]));
	}
	sw->mru[0] = view;
}

void
switcher_forget(struct cg_switcher *sw, struct cg_view *view)
{
	int idx = switcher_index(sw, view);
	if (idx >= 0) {
		memmove(&sw->mru[idx], &sw->mru[idx + 1], (sw->len - idx - 1) * sizeof(sw->mru[0]));
		sw->len--;
	}

	for (int i = 0; i < sw->ord_len;) {
		if (sw->ord[i] == view) {
			memmove(&sw->ord[i], &sw->ord[i + 1], (sw->ord_len - i - 1) * sizeof(sw->ord[0]));
			sw->ord_len--;
			if (sw->depth > i) {
				sw->depth--;
			}
		} else {
			i++;
		}
	}
}

/* Freeze the current order and start a chord. */
static void
switcher_begin(struct cg_switcher *sw, struct cg_view *focus)
{
	/* Whatever is showing is where the chord starts from. */
	switcher_note_focus(sw, focus);

	memcpy(sw->ord, sw->mru, sw->len * sizeof(sw->mru[0]));
	sw->ord_len = sw->len;
	sw->depth = 0;
	sw->cycling = true;
}

/* Step `depth` one place through the frozen order and return the view to
 * focus. Wraps, so a long Tab, Tab, ... walks the ring and comes back. */
static struct cg_view *
switcher_advance(struct cg_switcher *sw, int dir)
{
	if (sw->ord_len < 2) {
		return NULL;
	}

	sw->depth += dir;
	if (sw->depth >= sw->ord_len) {
		sw->depth = 0;
	} else if (sw->depth < 0) {
		sw->depth = sw->ord_len - 1;
	}
	return sw->ord[sw->depth];
}

/* Alt went up: keep the view the cycling ended on, as the new most recent. */
static void
switcher_finish(struct cg_switcher *sw)
{
	struct cg_view *final = (sw->ord_len > 0) ? sw->ord[sw->depth] : NULL;

	sw->cycling = false;
	sw->depth = 0;
	sw->ord_len = 0;

	switcher_note_focus(sw, final);
}

/* Alt and Shift are tracked by their own presses rather than read out of the
 * modifiers mask: a virtual keyboard hands us keys without ever updating the
 * keyboard's xkb state, so the mask is not to be trusted here. */
static void
switcher_set_modifier(struct cg_switcher *sw, xkb_keysym_t sym, bool pressed)
{
	switch (sym) {
	case XKB_KEY_Alt_L:
	case XKB_KEY_Alt_R:
		sw->alt_down = pressed;
		break;
	case XKB_KEY_Shift_L:
	case XKB_KEY_Shift_R:
		sw->shift_down = pressed;
		break;
	}
}

bool
switcher_handle_key(struct cg_seat *seat, xkb_keysym_t sym, uint32_t modifiers, bool pressed)
{
	struct cg_server *server = seat->server;
	struct cg_switcher *sw = &server->sw;

	switcher_set_modifier(sw, sym, pressed);

	/* Alt, on its own, ends a switch in progress. It is *not* consumed:
	 * the client has seen Alt go down and must see it come up. */
	if (sym == XKB_KEY_Alt_L || sym == XKB_KEY_Alt_R) {
		if (!pressed && sw->cycling) {
			switcher_finish(sw);
		}
		return false;
	}

	/* Shift+Tab is ISO_Left_Tab, not Tab. */
	if (sym != XKB_KEY_Tab && sym != XKB_KEY_ISO_Left_Tab) {
		return false;
	}

	if (!pressed) {
		/* Tab went up: keep the switch open until Alt does. */
		return sw->cycling;
	}

	if (!sw->alt_down || (modifiers & (WLR_MODIFIER_LOGO | WLR_MODIFIER_CTRL))) {
		return false;
	}

	if (!sw->cycling) {
		switcher_begin(sw, seat_get_focus(seat));
	}

	struct cg_view *view = switcher_advance(sw, sw->shift_down ? -1 : 1);
	if (view == NULL) {
		return true;
	}

	char *title = view_get_title(view);
	wlr_log(WLR_DEBUG, "switching to \"%s\"", title ? title : "<untitled>");
	free(title);
	/* Focus alone is not a switch: without the raise the new view keeps the
	 * keyboard while the old one stays on screen, which reads as "nothing
	 * happened" and then eats the user's typing. */
	view_raise_to_top(view);
	seat_set_focus(seat, view);
	return true;
}
