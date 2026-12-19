// Secure input for password fields: the Linux counterpart of macOS Secure
// Event Input (Sources/Search/SecureInput.swift).
//
// On macOS WebKit calls EnableSecureEventInput() while a secure field has
// focus, which keeps other processes from reading the keyboard through event
// taps. Linux has no process-wide equivalent that a normal application can
// switch on:
//
//  - Wayland: the compositor only delivers keyboard events to the focused
//    client, so other clients cannot listen in by design.
//  - X11: while a password field in the active, visible window has focus the
//    app takes a keyboard grab (XGrabKeyboard, the same mechanism xterm's
//    "Secure Keyboard" uses), so other X11 clients no longer receive key
//    events through the core protocol. XRecord/XInput2 raw-event listeners
//    still see input: that limit cannot be closed from a client.
//
// This module holds the window/holder state machine (and the leak draining of
// macOS SecureInput.releaseIfUnfocused): a holder is a tab whose page reported
// a focused password field; the hold is only active while that holder is the
// active tab of a visible, active window. Everything hidden, detached, closed
// or unfocused releases the hold, so a background tab can never keep the
// keyboard grabbed.
#ifndef SEARCH_SECUREINPUT_H
#define SEARCH_SECUREINPUT_H

#include <glib.h>

typedef enum {
    SECURE_INPUT_OS_NONE = 0,   // no OS-level mechanism on this display
    SECURE_INPUT_OS_X11_GRAB,   // X11 keyboard grab while a password field has focus
    SECURE_INPUT_OS_COMPOSITOR, // Wayland: input is isolated by the compositor
} SecureInputOsKind;

typedef struct SecureInput SecureInput;

// OS hooks for SECURE_INPUT_OS_X11_GRAB. `window` is the opaque window token
// passed to secure_input_set_window(). acquire returns TRUE and sets *handle
// when the keyboard grab is in place.
typedef gboolean (*SecureInputGrabFn)(gpointer os, gpointer window, gpointer *handle);
typedef void (*SecureInputReleaseFn)(gpointer os, gpointer handle);

SecureInput *secure_input_new(SecureInputOsKind kind, SecureInputGrabFn acquire,
                              SecureInputReleaseFn release, gpointer os);
void secure_input_free(SecureInput *si);

// Window state: the platform window token, whether the window is visible (not
// minimized) and whether the app window is the active window.
void secure_input_set_window(SecureInput *si, gpointer window, gboolean visible, gboolean app_active);
// The holder shown in the active tab (a Tab*), NULL when none.
void secure_input_set_active_holder(SecureInput *si, gpointer holder);
// A password field in `holder` gained (focus) or lost (blur) keyboard focus.
void secure_input_focus(SecureInput *si, gpointer holder);
void secure_input_blur(SecureInput *si, gpointer holder);
// The holder was hidden, detached, slept or closed (SecureInput.resign): its
// claim is dropped and the OS protection is released if it was the active one.
void secure_input_detach(SecureInput *si, gpointer holder);
// Drops every claim (window hidden or closing).
void secure_input_detach_all(SecureInput *si);

// TRUE when an active, visible window holds a focused password field in the
// active holder.
gboolean secure_input_wants(const SecureInput *si);
// TRUE while the OS protection is actually in place.
gboolean secure_input_active(const SecureInput *si);
// Number of recorded focus claims (for tests and leak diagnostics).
guint secure_input_claim_count(const SecureInput *si);
// Number of times the OS acquire hook was invoked successfully (tests).
guint secure_input_acquire_count(const SecureInput *si);
SecureInputOsKind secure_input_os_kind(const SecureInput *si);
// "X11 keyboard grab", "Wayland compositor", "none" (status pages and logs).
const char *secure_input_os_name(SecureInputOsKind kind);
// Drains a hold that is no longer wanted (macOS releaseIfUnfocused). Returns
// TRUE when this call released an active hold, FALSE when nothing was held.
gboolean secure_input_release_if_unfocused(SecureInput *si);

#endif
