#include "secureinput.h"

struct SecureInput {
    SecureInputOsKind kind;
    SecureInputGrabFn acquire;
    SecureInputReleaseFn release;
    gpointer os;
    GHashTable *claims;   // holder -> holder (direct hash set)
    gpointer active_holder;
    gpointer window;
    gboolean visible;
    gboolean app_active;
    gboolean held;        // OS protection currently in place
    gpointer handle;      // opaque OS handle of the active protection
    guint acquire_count;
};

static gboolean wants_locked(const SecureInput *si) {
    if (!si->visible || !si->app_active) return FALSE;
    if (si->active_holder == NULL) return FALSE;
    return g_hash_table_contains(si->claims, si->active_holder);
}

static void apply(SecureInput *si) {
    gboolean want = wants_locked(si);
    if (want && !si->held) {
        if (si->kind == SECURE_INPUT_OS_COMPOSITOR) {
            // The compositor already isolates keyboard input between clients.
            si->held = TRUE;
            si->handle = NULL;
        } else if (si->kind == SECURE_INPUT_OS_X11_GRAB) {
            gpointer handle = NULL;
            if (si->window != NULL && si->acquire != NULL && si->acquire(si->os, si->window, &handle)) {
                si->held = TRUE;
                si->handle = handle;
                si->acquire_count++;
            }
        }
    } else if (!want && si->held) {
        if (si->kind == SECURE_INPUT_OS_X11_GRAB && si->release != NULL) si->release(si->os, si->handle);
        si->held = FALSE;
        si->handle = NULL;
    }
}

SecureInput *secure_input_new(SecureInputOsKind kind, SecureInputGrabFn acquire,
                              SecureInputReleaseFn release, gpointer os) {
    SecureInput *si = g_new0(SecureInput, 1);
    si->kind = kind;
    si->acquire = acquire;
    si->release = release;
    si->os = os;
    si->claims = g_hash_table_new(g_direct_hash, g_direct_equal);
    return si;
}

void secure_input_free(SecureInput *si) {
    if (si == NULL) return;
    if (si->held) {
        if (si->kind == SECURE_INPUT_OS_X11_GRAB && si->release != NULL) si->release(si->os, si->handle);
        si->held = FALSE;
        si->handle = NULL;
    }
    g_hash_table_unref(si->claims);
    g_free(si);
}

void secure_input_set_window(SecureInput *si, gpointer window, gboolean visible, gboolean app_active) {
    if (si == NULL) return;
    si->window = window;
    si->visible = visible ? TRUE : FALSE;
    si->app_active = app_active ? TRUE : FALSE;
    apply(si);
}

void secure_input_set_active_holder(SecureInput *si, gpointer holder) {
    if (si == NULL) return;
    si->active_holder = holder;
    apply(si);
}

void secure_input_focus(SecureInput *si, gpointer holder) {
    if (si == NULL || holder == NULL) return;
    g_hash_table_add(si->claims, holder);
    apply(si);
}

void secure_input_blur(SecureInput *si, gpointer holder) {
    if (si == NULL || holder == NULL) return;
    g_hash_table_remove(si->claims, holder);
    apply(si);
}

void secure_input_detach(SecureInput *si, gpointer holder) {
    if (si == NULL || holder == NULL) return;
    g_hash_table_remove(si->claims, holder);
    if (si->active_holder == holder) si->active_holder = NULL;
    apply(si);
}

void secure_input_detach_all(SecureInput *si) {
    if (si == NULL) return;
    g_hash_table_remove_all(si->claims);
    si->active_holder = NULL;
    apply(si);
}

gboolean secure_input_wants(const SecureInput *si) {
    if (si == NULL) return FALSE;
    return wants_locked(si);
}

gboolean secure_input_active(const SecureInput *si) {
    return si != NULL && si->held;
}

guint secure_input_claim_count(const SecureInput *si) {
    return si != NULL ? g_hash_table_size(si->claims) : 0;
}

guint secure_input_acquire_count(const SecureInput *si) {
    return si != NULL ? si->acquire_count : 0;
}

SecureInputOsKind secure_input_os_kind(const SecureInput *si) {
    return si != NULL ? si->kind : SECURE_INPUT_OS_NONE;
}

const char *secure_input_os_name(SecureInputOsKind kind) {
    switch (kind) {
    case SECURE_INPUT_OS_X11_GRAB: return "X11 keyboard grab";
    case SECURE_INPUT_OS_COMPOSITOR: return "Wayland compositor";
    case SECURE_INPUT_OS_NONE:
    default: return "none";
    }
}

gboolean secure_input_release_if_unfocused(SecureInput *si) {
    if (si == NULL) return FALSE;
    gboolean had = si->held;
    // apply() also retries a grab that failed earlier once asked again.
    apply(si);
    return had && !si->held;
}
