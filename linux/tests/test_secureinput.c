#include "secureinput.h"

#include <stdio.h>
#include <string.h>

static int failures = 0;
#define EXPECT(cond, what)                                                       \
    do {                                                                         \
        if (!(cond)) {                                                           \
            fprintf(stderr, "FAIL %s (line %d)\n", what, __LINE__);              \
            failures++;                                                          \
        }                                                                        \
    } while (0)

// Fake OS hooks: record grab/release calls and optionally fail the next grab.
typedef struct {
    int grabs;
    int releases;
    int fail_next;
    gpointer handle;
} FakeOs;

static gboolean fake_grab(gpointer os, gpointer window, gpointer *handle) {
    FakeOs *f = os;
    if (window == NULL) return FALSE;
    if (f->fail_next > 0) {
        f->fail_next--;
        return FALSE;
    }
    f->grabs++;
    f->handle = (gpointer)(guintptr)(0x1000 + (guint)f->grabs);
    *handle = f->handle;
    return TRUE;
}

static void fake_release(gpointer os, gpointer handle) {
    FakeOs *f = os;
    if (handle != f->handle) return; // balanced release only
    f->releases++;
}

int main(void) {
    int a = 1, b = 2, c = 3;
    gpointer ha = &a, hb = &b, hc = &c;
    gpointer win = GINT_TO_POINTER(0x42);

    // ── X11 grab lifecycle ─────────────────────────────────────────────────
    FakeOs os = {0};
    SecureInput *si = secure_input_new(SECURE_INPUT_OS_X11_GRAB, fake_grab, fake_release, &os);
    EXPECT(secure_input_os_kind(si) == SECURE_INPUT_OS_X11_GRAB, "kind x11");
    EXPECT(!secure_input_wants(si), "nothing wanted initially");
    EXPECT(!secure_input_active(si), "nothing held initially");
    EXPECT(secure_input_claim_count(si) == 0, "no claims initially");

    // A password field focused in the active holder of a visible, active
    // window takes the keyboard grab exactly once.
    secure_input_set_window(si, win, TRUE, TRUE);
    secure_input_set_active_holder(si, ha);
    secure_input_focus(si, ha);
    EXPECT(secure_input_wants(si), "focused password field wants secure input");
    EXPECT(secure_input_active(si), "grab active");
    EXPECT(os.grabs == 1 && os.releases == 0, "one grab, no release");
    EXPECT(secure_input_claim_count(si) == 1, "one claim");

    // Repeated focus reports for the same holder are idempotent.
    secure_input_focus(si, ha);
    EXPECT(os.grabs == 1, "repeat focus does not grab again");
    EXPECT(secure_input_claim_count(si) == 1, "repeat focus keeps one claim");

    // Blur releases the grab.
    secure_input_blur(si, ha);
    EXPECT(!secure_input_wants(si), "blur no longer wants");
    EXPECT(!secure_input_active(si), "blur releases grab");
    EXPECT(os.releases == 1, "release hook called");
    EXPECT(!secure_input_release_if_unfocused(si), "nothing left to drain");

    // ── macOS SecureInputReleaseTests#1911 cases ───────────────────────────
    // A password field focused in the hidden/background tab never grabs.
    secure_input_focus(si, hb); // background tab reports focus
    EXPECT(!secure_input_wants(si), "focus in non-active holder does not want");
    EXPECT(!secure_input_active(si), "no grab for background tab");
    EXPECT(os.grabs == 1, "still one grab");
    secure_input_blur(si, hb);
    EXPECT(secure_input_claim_count(si) == 0, "blur cleared background claim");

    // Focused password in the active tab, then the app becomes inactive: the
    // grab is released but the claim survives; coming back re-acquires.
    secure_input_focus(si, ha);
    EXPECT(secure_input_active(si), "grab again on focus");
    EXPECT(os.grabs == 2 && os.releases == 1, "second grab, one release so far");
    secure_input_set_window(si, win, TRUE, FALSE);
    EXPECT(!secure_input_wants(si), "inactive app does not want");
    EXPECT(!secure_input_active(si), "inactive app releases grab");
    EXPECT(os.releases == 2, "release on deactivate");
    EXPECT(secure_input_claim_count(si) == 1, "claim kept while switching away");
    EXPECT(!secure_input_release_if_unfocused(si), "releaseIfUnfocused drains nothing twice");
    secure_input_set_window(si, win, TRUE, TRUE);
    EXPECT(secure_input_active(si), "reactivating re-acquires");
    EXPECT(os.grabs == 3, "third grab on reactivation");

    // Minimised or hidden window releases (releaseIfUnfocused reports it).
    secure_input_set_window(si, win, FALSE, TRUE);
    EXPECT(!secure_input_active(si), "minimised/hidden window releases");
    EXPECT(os.releases == 3, "release on hide/minimise");
    secure_input_focus(si, ha); // duplicate focus while hidden stays quiet
    EXPECT(!secure_input_active(si), "no grab while hidden");
    secure_input_set_window(si, win, TRUE, TRUE);
    EXPECT(secure_input_active(si), "visible again re-acquires");
    EXPECT(os.grabs == 4, "fourth grab when visible");

    // Switching tabs detaches the old holder (SecureInput.resign) and the
    // new active holder has no claim: the hold is released at once.
    secure_input_set_active_holder(si, hb);
    EXPECT(!secure_input_wants(si), "new active holder without claim does not want");
    EXPECT(!secure_input_active(si), "tab switch releases grab");
    EXPECT(os.releases == 4, "release on tab switch");
    secure_input_detach(si, ha);
    EXPECT(secure_input_claim_count(si) == 0, "detach drops the old claim");

    // Claim in holder B while B is active, then B is hidden/closed: detach
    // releases, and a stale claim never keeps the grab.
    secure_input_focus(si, hb);
    EXPECT(secure_input_active(si), "grab for holder B");
    EXPECT(os.grabs == 5, "fifth grab");
    secure_input_detach(si, hb);
    EXPECT(!secure_input_active(si), "detaching the active holder releases");
    EXPECT(secure_input_claim_count(si) == 0, "detach removed claim");
    EXPECT(os.releases == 5, "release on detach");

    // A leaked hold is drained by releaseIfUnfocused: hold active, then the
    // active holder changes (leak simulation) and the drain releases once.
    secure_input_set_active_holder(si, ha);
    secure_input_focus(si, ha);
    EXPECT(secure_input_active(si), "grab before leak check");
    gboolean drained = secure_input_release_if_unfocused(si);
    EXPECT(!drained, "hold still legitimately wanted, nothing drained");
    secure_input_focus(si, hc); // claim on C, not active
    secure_input_set_active_holder(si, hc);
    EXPECT(secure_input_active(si), "grab for holder C");
    secure_input_set_active_holder(si, NULL); // holder vanished (leak)
    EXPECT(!secure_input_active(si), "no active holder releases");
    EXPECT(!secure_input_release_if_unfocused(si), "second drain is a no-op");
    EXPECT(secure_input_claim_count(si) == 2, "claims remain for diagnostics");
    secure_input_detach_all(si);
    EXPECT(secure_input_claim_count(si) == 0, "detach_all clears claims");
    EXPECT(!secure_input_active(si), "detach_all leaves nothing held");

    // Grab failure: wanted but not active; a later release_if_unfocused retries.
    secure_input_set_active_holder(si, ha);
    os.fail_next = 1;
    int grabs_before = os.grabs;
    secure_input_focus(si, ha);
    EXPECT(secure_input_wants(si), "still wanted after failed grab");
    EXPECT(!secure_input_active(si), "failed grab is not active");
    EXPECT(os.grabs == grabs_before, "no successful grab recorded");
    EXPECT(!secure_input_release_if_unfocused(si), "retry succeeds without draining");
    EXPECT(secure_input_active(si), "retry acquired the grab");
    EXPECT(os.grabs == grabs_before + 1, "grab succeeded on retry");
    secure_input_blur(si, ha);
    EXPECT(!secure_input_active(si), "blur after retry releases");

    // No window token: never grabs.
    secure_input_set_window(si, NULL, TRUE, TRUE);
    secure_input_focus(si, ha);
    EXPECT(secure_input_wants(si), "wanted without window token");
    EXPECT(!secure_input_active(si), "no grab without a window token");
    secure_input_detach_all(si);
    secure_input_free(si);
    EXPECT(os.grabs == os.releases, "every successful grab was released");

    // ── Wayland: compositor isolation, no OS hook needed ───────────────────
    SecureInput *wl = secure_input_new(SECURE_INPUT_OS_COMPOSITOR, NULL, NULL, NULL);
    EXPECT(strcmp(secure_input_os_name(secure_input_os_kind(wl)), "Wayland compositor") == 0,
           "Wayland backend name");
    secure_input_set_window(wl, win, TRUE, TRUE);
    secure_input_set_active_holder(wl, ha);
    secure_input_focus(wl, ha);
    EXPECT(secure_input_wants(wl) && secure_input_active(wl), "Wayland holds state while focused");
    secure_input_set_window(wl, win, TRUE, FALSE);
    EXPECT(!secure_input_active(wl), "Wayland releases on inactive");
    secure_input_set_window(wl, win, TRUE, TRUE);
    EXPECT(secure_input_active(wl), "Wayland re-holds on active");
    secure_input_detach(wl, ha);
    EXPECT(!secure_input_active(wl), "Wayland detach releases");
    secure_input_free(wl);

    // ── no backend ─────────────────────────────────────────────────────────
    SecureInput *none = secure_input_new(SECURE_INPUT_OS_NONE, NULL, NULL, NULL);
    EXPECT(strcmp(secure_input_os_name(secure_input_os_kind(none)), "none") == 0, "none backend name");
    secure_input_set_window(none, win, TRUE, TRUE);
    secure_input_set_active_holder(none, ha);
    secure_input_focus(none, ha);
    EXPECT(secure_input_wants(none), "none backend still tracks wants");
    EXPECT(!secure_input_active(none), "none backend never claims OS protection");
    secure_input_free(none);

    EXPECT(strcmp(secure_input_os_name(SECURE_INPUT_OS_X11_GRAB), "X11 keyboard grab") == 0,
           "X11 backend name");

    // NULL safety.
    secure_input_focus(NULL, ha);
    secure_input_blur(NULL, ha);
    secure_input_detach(NULL, ha);
    secure_input_detach_all(NULL);
    secure_input_set_window(NULL, win, TRUE, TRUE);
    secure_input_set_active_holder(NULL, ha);
    EXPECT(!secure_input_wants(NULL), "NULL wants");
    EXPECT(!secure_input_active(NULL), "NULL active");
    EXPECT(!secure_input_release_if_unfocused(NULL), "NULL drain");
    EXPECT(secure_input_claim_count(NULL) == 0, "NULL claims");
    secure_input_free(NULL);

    if (failures) {
        fprintf(stderr, "%d failed\n", failures);
        return 1;
    }
    printf("secureinput: all passed\n");
    return 0;
}
