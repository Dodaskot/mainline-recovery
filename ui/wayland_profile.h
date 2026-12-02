/* SPDX-License-Identifier: MIT
 * Opt-in timing only. Input dispatch and presentation use the compositor's
 * advertised clock. Samples contain no key values, titles or coordinates.
 */
#ifndef MAINLINE_WAYLAND_PROFILE_H
#define MAINLINE_WAYLAND_PROFILE_H
#include "presentation-time-client-protocol.h"

typedef struct {
    struct wp_presentation_feedback *feedback;
    uint64_t input_ns, commit_ns, motion_observed_ns;
    unsigned serial;
} ShellPresentationSample;

static struct {
    bool enabled, have_clock;
    clockid_t clock;
    struct wp_presentation *presentation;
    uint64_t input_ns, draw_ns;
    uint64_t motion_generation,motion_seq;
    ShellPresentationSample samples[8];
} shell_profile;

static uint64_t profile_now(clockid_t clock) {
    struct timespec ts;
    if (clock_gettime(clock, &ts) < 0) return 0;
    return (uint64_t)ts.tv_sec * 1000000000u + ts.tv_nsec;
}
static void profile_clock(void *data, struct wp_presentation *presentation, uint32_t clock_id) {
    (void)data; (void)presentation;
    shell_profile.clock = (clockid_t)clock_id;
    shell_profile.have_clock = profile_now(shell_profile.clock) != 0;
}
static const struct wp_presentation_listener profile_listener = {.clock_id = profile_clock};

static void profile_input(void) {
    /* First input dispatched since the preceding submitted buffer. */
    if (shell_profile.have_clock && !shell_profile.input_ns)
        shell_profile.input_ns = profile_now(shell_profile.clock);
}
static void profile_output(void *data, struct wp_presentation_feedback *feedback, struct wl_output *output) {
    (void)data; (void)feedback; (void)output;
}
static void profile_clear(ShellPresentationSample *s) {
    wp_presentation_feedback_destroy(s->feedback);
    s->feedback = NULL;
}
static void profile_presented(void *data, struct wp_presentation_feedback *feedback, uint32_t hi,
                             uint32_t lo, uint32_t ns, uint32_t refresh, uint32_t seq_hi,
                             uint32_t seq_lo, uint32_t flags) {
    (void)feedback; (void)seq_hi; (void)seq_lo; (void)refresh;
    ShellPresentationSample *s = data;
    uint64_t at = (((uint64_t)hi << 32) + lo) * 1000000000u + ns;
    if (s->commit_ns && at >= s->commit_ns) {
        fprintf(stderr, "shell-profile presented frame=%u flags=%u commit_us=%" PRIu64,
                s->serial, flags, (at-s->commit_ns)/1000);
        if (s->input_ns && at >= s->input_ns)
            fprintf(stderr, " dispatch_us=%" PRIu64, (at-s->input_ns)/1000);
        if (s->motion_observed_ns && at >= s->motion_observed_ns)
            fprintf(stderr, " motion_observed_us=%" PRIu64, (at-s->motion_observed_ns)/1000);
        fputc('\n', stderr);
    }
    profile_clear(s);
}
static void profile_discarded(void *data, struct wp_presentation_feedback *feedback) {
    (void)feedback;
    ShellPresentationSample *s = data;
    fprintf(stderr, "shell-profile discarded frame=%u\n", s->serial);
    profile_clear(s);
}
static const struct wp_presentation_feedback_listener profile_feedback_listener = {
    .sync_output=profile_output, .presented=profile_presented, .discarded=profile_discarded
};
static void profile_commit(struct wl_surface *surface, unsigned serial) {
    MotionSampleStamp sample=motion_frame_source();
    uint64_t observed=0;
    if(desktop_panel_light)
        fprintf(stderr,"shell-profile panel-light frame=%u azimuth=%.3f elevation=%.3f\n",
                serial,(double)glass_live.azimuth,(double)glass_live.height_exact);
    if(sample.observed_ns&&(sample.generation!=shell_profile.motion_generation||sample.seq!=shell_profile.motion_seq)){
        shell_profile.motion_generation=sample.generation;shell_profile.motion_seq=sample.seq;
        observed=sample.observed_ns;
        fprintf(stderr,"shell-profile motion-sample frame=%u azimuth=%.3f elevation=%.3f source=%s generation=%" PRIu64 " seq=%" PRIu64 "\n",
                serial,(double)glass_live.azimuth,(double)glass_live.height_exact,
                glass_trace_source(sample.source),(uint64_t)sample.generation,(uint64_t)sample.seq);
    }
    if (!shell_profile.presentation || !shell_profile.have_clock) return;
    for (size_t i=0; i<sizeof(shell_profile.samples)/sizeof(shell_profile.samples[0]); ++i) {
        ShellPresentationSample *s = &shell_profile.samples[i];
        if (s->feedback) continue;
        s->feedback = wp_presentation_feedback(shell_profile.presentation, surface);
        if (!s->feedback) break;
        s->serial = serial; s->input_ns = shell_profile.input_ns;
        s->commit_ns = profile_now(shell_profile.clock);
        s->motion_observed_ns=shell_profile.clock==CLOCK_MONOTONIC?observed:0;
        wp_presentation_feedback_add_listener(s->feedback, &profile_feedback_listener, s);
        break;
    }
    shell_profile.input_ns = 0;
}
static void profile_close(void) {
    for (size_t i=0; i<sizeof(shell_profile.samples)/sizeof(shell_profile.samples[0]); ++i)
        if (shell_profile.samples[i].feedback) profile_clear(&shell_profile.samples[i]);
    if (shell_profile.presentation) wp_presentation_destroy(shell_profile.presentation);
    memset(&shell_profile, 0, sizeof(shell_profile));
}
#endif
