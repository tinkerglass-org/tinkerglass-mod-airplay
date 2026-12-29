// SPDX-License-Identifier: AGPL-3.0-or-later
/* The instruction card that stays on the goggles' screen while the receiver waits for a client: what to do on the
 * Apple device. It is core.display's overlay card (tg_popup.h frames in display/overlay, shown while this process
 * holds display/overlay.lock): it takes no key, it goes while the UI is hidden (a session's lease) or a menu is
 * open, and it is withdrawn here as soon as a client connects. */
#ifndef AP_GUIDE_H
#define AP_GUIDE_H

/* The receiver's name, which the card tells the user to choose. Call once before guide_update. */
void guide_name(const char *name);
/* Shows (show 1) or withdraws (0) the card; call it often (every 200 ms): it redraws once a second, only what
 * changed is published. A card that cannot be shown (the overlay is taken by another mod, no fonts) is logged once. */
void guide_update(int show);
/* Withdraws the card and gives the overlay back. */
void guide_stop(void);

/* The drawing, for the host test: the card into the canvas of ui at (x, y), w x h. network: 1 when Wi-Fi is
 * active, 0 when it is not (the card then says to switch on the Network link). */
struct tg_ui;
void guide_draw(struct tg_ui *ui, int x, int y, int w, int h, const char *name, int network);

#define GUIDE_W 1040
#define GUIDE_H 420

#endif
