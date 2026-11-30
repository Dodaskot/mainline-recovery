/* SPDX-License-Identifier: MIT */
/*
 * a22x_switch: the browser's ALSA output, which moves at once between the phone (speaker or jack)
 * and Bluetooth headphones (2026-11-22, the owner: YouTube in the browser stayed on the speaker with
 * headphones connected).
 *
 * The browser opens "default", this plugin. It plays into one slave PCM at a time, named by the first
 * line of a small file (sound.py writes it: "a22x_phone", or "a22x_bt:DEV=address"), and looks at
 * that file at most every SWITCH_CHECK_MS while it plays. A new name opens the new slave with the same
 * format and size and closes the old one, without telling the browser: its stream goes on, which
 * Chromium's own ALSA output cannot do (it keeps a device open for many seconds after a pause). What
 * the old slave still held (a buffer, some tens of ms) is dropped.
 *
 *   pcm.!default { type a22x_switch select "/path/of/the/file" fallback "a22x_phone" }
 *
 * The delay told to the browser is the slave's, so a video stays in step with the headphones' longer
 * delay. A slave that fails (headphones gone) gives the sound to the fallback; a slave that cannot be
 * opened yet (headphones just connected, their audio not ready) is tried again every second.
 *
 * Every move, and every output that cannot be opened or stops, is written to the browser's stderr (the interface's
 * log, "browser:" lines), the same line at most once in 30 seconds with how often it came (2026-11-30, a tester, #19:
 * the browser's sound stayed on the speaker with the headphones chosen, and the log said nothing of why).
 */
#define _GNU_SOURCE
#include <errno.h>
#include <poll.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <alsa/asoundlib.h>
#include <alsa/pcm_external.h>

#define SWITCH_CHECK_MS 150ull
#define SWITCH_RETRY_MS 1000ull
#define NAME_MAX_LEN 160

typedef struct {
	snd_pcm_ioplug_t io;
	char *select, *fallback, *silent;	/* silent: where the sound goes from an output that takes nothing */
	char current[NAME_MAX_LEN];
	char wanted[NAME_MAX_LEN];
	snd_pcm_t *slave;
	snd_pcm_uframes_t slave_buffer;
	struct stat seen;
	bool seen_valid, force;
	unsigned long long next_check, retry_at;
	unsigned long long written, played;
	unsigned long long slave_base;	/* the browser's frames written before the slave open now was opened */
	snd_pcm_uframes_t primed;	/* the silence that slave was given before them */
	/* whether the output open now takes the sound: looked at once, WATCH_MS after it began to play */
	unsigned long long watch_at;
	bool watched;
	unsigned int reopened;		/* outputs opened again for taking nothing, in this stream */
	int event_fd;
} Switch;

#define WATCH_MS 1500u

static unsigned long long now_ms(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (unsigned long long)t.tv_sec * 1000ull + (unsigned long long)t.tv_nsec / 1000000ull;
}

/* WHAT happened to the output NAME (ERR: an ALSA error, 0 none), to stderr; the same line again within 30 s is counted,
   not written, and the count goes out with the next line written. */
static void note(const char *what, const char *name, int err)
{
	static char last[256];
	static unsigned long long last_at;
	static unsigned int repeated;
	char line[256];
	snprintf(line, sizeof(line), "a22x_switch: %s %s%s%s", what, name, err ? ": " : "", err ? snd_strerror(err) : "");
	unsigned long long t = now_ms();
	if (!strcmp(line, last) && t - last_at < 30000ull) {
		repeated++;
		return;
	}
	if (repeated)
		fprintf(stderr, "a22x_switch: (the line before came %u times more)\n", repeated);
	fprintf(stderr, "%s\n", line);
	snprintf(last, sizeof(last), "%s", line);
	last_at = t;
	repeated = 0;
}

static void copy_name(char *out, const char *in)
{
	snprintf(out, NAME_MAX_LEN, "%s", in);
}

/* The name in the file: one line of [A-Za-z0-9_:=,.-]; anything else is the fallback. */
static void read_wanted(Switch *s, char *out)
{
	char line[NAME_MAX_LEN] = "";
	FILE *f = fopen(s->select, "re");
	if (f) {
		if (!fgets(line, sizeof(line), f))
			line[0] = 0;
		fclose(f);
	}
	line[strcspn(line, "\r\n")] = 0;
	bool ok = line[0] != 0;
	for (const char *p = line; *p && ok; p++)
		ok = (*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') ||
		     strchr("_:=,.-", *p) != NULL;
	copy_name(out, ok ? line : s->fallback);
}

static int open_slave(Switch *s, const char *name, snd_pcm_t **out, snd_pcm_uframes_t *buffer)
{
	snd_pcm_t *pcm;
	int err = snd_pcm_open(&pcm, name, SND_PCM_STREAM_PLAYBACK, SND_PCM_NONBLOCK);
	if (err < 0)
		return err;
	unsigned int latency = (unsigned int)((unsigned long long)s->io.buffer_size * 1000000ull / s->io.rate);
	err = snd_pcm_set_params(pcm, s->io.format, SND_PCM_ACCESS_RW_INTERLEAVED, s->io.channels, s->io.rate, 1, latency);
	snd_pcm_uframes_t size = 0, period = 0;
	if (err >= 0)
		err = snd_pcm_get_params(pcm, &size, &period);
	if (err >= 0) {
		/* A slave starts after one period: a switch in the middle of a stream sounds at once. */
		snd_pcm_sw_params_t *sw;
		snd_pcm_sw_params_alloca(&sw);
		err = snd_pcm_sw_params_current(pcm, sw);
		if (err >= 0)
			err = snd_pcm_sw_params_set_start_threshold(pcm, sw, period ? period : 1);
		if (err >= 0)
			err = snd_pcm_sw_params(pcm, sw);
	}
	if (err >= 0)
		err = snd_pcm_prepare(pcm);
	if (err < 0) {
		snd_pcm_close(pcm);
		return err;
	}
	*out = pcm;
	*buffer = size;
	return 0;
}

/* A slave opened while the stream plays: it is given silence for what the one before still held (OLD_DELAY, frames;
   at least a period, at most its buffer less a period) and started, so it runs at once. Left prepared it would wait for
   a period of data that the browser, waiting on its poll for room, never wrote: the stream stood still (2026-11-30,
   reproduced on a computer: a move in the middle of a stream hung the player for good). */
static void start_moved(Switch *s, snd_pcm_t *pcm, snd_pcm_uframes_t buffer, snd_pcm_sframes_t old_delay)
{
	snd_pcm_uframes_t size = 0, period = 0;
	if (snd_pcm_get_params(pcm, &size, &period) < 0 || !period)
		period = buffer / 4 ? buffer / 4 : 1;
	snd_pcm_uframes_t frames = old_delay > 0 ? (snd_pcm_uframes_t)old_delay : 0;
	if (frames < period)
		frames = period;
	if (buffer > period && frames > buffer - period)
		frames = buffer - period;
	ssize_t bytes = snd_pcm_frames_to_bytes(pcm, (snd_pcm_sframes_t)frames);
	void *silence = bytes > 0 ? malloc((size_t)bytes) : NULL;
	if (silence) {
		/* the format's own silence (zero is not U8's) */
		snd_pcm_format_set_silence(s->io.format, silence, (unsigned int)(frames * s->io.channels));
		snd_pcm_sframes_t n = snd_pcm_writei(pcm, silence, frames);
		if (n < 0 && snd_pcm_recover(pcm, (int)n, 1) >= 0)
			n = snd_pcm_writei(pcm, silence, frames);
		if (n > 0)
			s->primed = (snd_pcm_uframes_t)n;
		free(silence);
	}
	if (snd_pcm_state(pcm) == SND_PCM_STATE_PREPARED)
		snd_pcm_start(pcm);
}

/* The slave NAME instead of the one open now. Another output opens before the old one closes, which
   stays when the new one cannot open; the same one again (the jack changed its channels) is closed
   first, as its device takes one stream only, and the fallback serves if it does not open again. */
static int reopen(Switch *s, const char *name)
{
	snd_pcm_t *pcm;
	snd_pcm_uframes_t buffer;
	/* a draining stream plays on as a running one: the new output is started (else a drain moved off an output that
	   took nothing waited on the new one, never started) */
	bool running = s->io.state == SND_PCM_STATE_RUNNING || s->io.state == SND_PCM_STATE_DRAINING;
	snd_pcm_sframes_t old_delay = 0;
	if (s->slave && (snd_pcm_delay(s->slave, &old_delay) < 0 || old_delay < 0))
		old_delay = 0;
	if (s->slave && !strcmp(name, s->current)) {
		snd_pcm_drop(s->slave);
		snd_pcm_close(s->slave);
		s->slave = NULL;
		int err = open_slave(s, name, &pcm, &buffer);
		if (err < 0 && strcmp(name, s->fallback)) {
			if (open_slave(s, s->fallback, &pcm, &buffer) >= 0) {
				s->slave = pcm;
				s->slave_buffer = buffer;
				s->slave_base = s->written;
		s->watch_at = 0;
		s->watched = false;
				s->primed = 0;
				copy_name(s->current, s->fallback);
				if (running)
					start_moved(s, pcm, buffer, old_delay);
			}
			return err;
		}
		if (err < 0)
			return err;
		s->slave = pcm;
		s->slave_buffer = buffer;
		s->slave_base = s->written;
		s->watch_at = 0;
		s->watched = false;
		s->primed = 0;
		if (running)
			start_moved(s, pcm, buffer, old_delay);
		return 0;
	}
	int err = open_slave(s, name, &pcm, &buffer);
	if (err == -EBUSY && s->slave) {
		/* the same device under another name (the phone's output and the silent one share it: 2026-11-30, the
		   move from the speaker to the silent output was refused for good and the speaker went on playing): the
		   one open now is closed first, and opened again if the new one still cannot be */
		char was[NAME_MAX_LEN];
		copy_name(was, s->current);
		snd_pcm_drop(s->slave);
		snd_pcm_close(s->slave);
		s->slave = NULL;
		err = open_slave(s, name, &pcm, &buffer);
		if (err < 0) {
			int back = open_slave(s, was, &pcm, &buffer);
			if (back < 0 && strcmp(was, s->fallback)) {
				back = open_slave(s, s->fallback, &pcm, &buffer);
				copy_name(was, s->fallback);
			}
			if (back >= 0) {
				s->slave = pcm;
				s->slave_buffer = buffer;
				s->slave_base = s->written;
		s->watch_at = 0;
		s->watched = false;
				s->primed = 0;
				copy_name(s->current, was);
				if (running)
					start_moved(s, pcm, buffer, old_delay);
			}
			return err;
		}
	}
	if (err < 0)
		return err;
	if (s->slave) {
		snd_pcm_drop(s->slave);
		snd_pcm_close(s->slave);
	}
	s->slave = pcm;
	s->slave_buffer = buffer;
	s->slave_base = s->written;
		s->watch_at = 0;
		s->watched = false;
	s->primed = 0;
	copy_name(s->current, name);
	if (running)
		start_moved(s, pcm, buffer, old_delay);
	return 0;
}

static void maybe_switch(Switch *s)
{
	unsigned long long t = now_ms();
	if (t < s->next_check)
		return;
	s->next_check = t + SWITCH_CHECK_MS;
	struct stat st;
	bool there = stat(s->select, &st) == 0;
	if (!there)
		memset(&st, 0, sizeof(st));
	if (!s->seen_valid || st.st_ino != s->seen.st_ino || st.st_size != s->seen.st_size ||
	    st.st_mtim.tv_sec != s->seen.st_mtim.tv_sec || st.st_mtim.tv_nsec != s->seen.st_mtim.tv_nsec) {
		/* a change of the file, even to the same name, opens the output anew (sound.py writes it
		   again when the jack changes the phone's channels) */
		s->force = s->seen_valid;
		s->seen = st;
		s->seen_valid = true;
		read_wanted(s, s->wanted);
		s->retry_at = 0;
	}
	if (!s->slave || (!s->force && !strcmp(s->wanted, s->current)) || t < s->retry_at)
		return;
	int err = reopen(s, s->wanted);
	if (err < 0) {
		note("cannot open", s->wanted, err);
		s->retry_at = t + SWITCH_RETRY_MS;
		return;
	}
	note("moved to", s->current, 0);
	s->force = false;
}

static int sw_hw_params(snd_pcm_ioplug_t *io, snd_pcm_hw_params_t *params)
{
	Switch *s = io->private_data;
	(void)params;
	if (s->slave) {
		snd_pcm_close(s->slave);
		s->slave = NULL;
	}
	s->seen_valid = false;
	s->next_check = 0;
	maybe_switch(s);
	int err = open_slave(s, s->wanted, &s->slave, &s->slave_buffer);
	if (err >= 0) {
		copy_name(s->current, s->wanted);
		note("plays to", s->current, 0);
		return 0;
	}
	note("cannot open", s->wanted, err);
	if (strcmp(s->wanted, s->fallback)) {
		s->retry_at = now_ms() + SWITCH_RETRY_MS;
		err = open_slave(s, s->fallback, &s->slave, &s->slave_buffer);
		if (err >= 0) {
			copy_name(s->current, s->fallback);
			note("plays to", s->current, 0);
		} else
			note("cannot open", s->fallback, err);
	}
	return err;
}

static int sw_hw_free(snd_pcm_ioplug_t *io)
{
	Switch *s = io->private_data;
	if (s->slave) {
		snd_pcm_close(s->slave);
		s->slave = NULL;
	}
	return 0;
}

static int sw_prepare(snd_pcm_ioplug_t *io)
{
	Switch *s = io->private_data;
	s->written = s->played = s->slave_base = 0;
	s->primed = 0;
	s->watch_at = 0;
	s->watched = false;
	s->reopened = 0;
	if (!s->slave)
		return -EBADFD;
	snd_pcm_drop(s->slave);
	return snd_pcm_prepare(s->slave);
}

static int sw_start(snd_pcm_ioplug_t *io)
{
	Switch *s = io->private_data;
	snd_pcm_sframes_t delay = 0;
	if (s->slave && snd_pcm_state(s->slave) == SND_PCM_STATE_PREPARED && snd_pcm_delay(s->slave, &delay) >= 0 && delay > 0)
		snd_pcm_start(s->slave);
	return 0;
}

static int sw_stop(snd_pcm_ioplug_t *io)
{
	Switch *s = io->private_data;
	if (s->slave)
		snd_pcm_drop(s->slave);
	return 0;
}

/* Frames played: what was written less what the slave still holds, and less the room this PCM has
   beyond the slave's (so that the browser never writes more than the slave takes). Never backwards. */
static snd_pcm_sframes_t sw_pointer(snd_pcm_ioplug_t *io)
{
	Switch *s = io->private_data;
	maybe_switch(s);
	if (!s->slave)
		return -EBADFD;
	if (snd_pcm_state(s->slave) == SND_PCM_STATE_XRUN)
		return -EPIPE;
	/* What the slave has taken out of its buffer, not its delay: BlueALSA's delay holds the headphones' transport delay
	   too (150 ms and more), which never drains, and a browser with a shorter buffer than that saw no frame played and
	   waited for good (2026-11-30, a tester, #19: the video paused when the earbuds connected and never played again;
	   reproduced on a computer with an output reporting such a delay, switch-repro/repro-lag.sh). The delay still goes
	   to the browser (sw_delay), so the picture keeps in step with the sound. */
	snd_pcm_sframes_t avail = snd_pcm_avail(s->slave);
	if (avail == -EPIPE)
		return -EPIPE;
	if (avail < 0 || (snd_pcm_uframes_t)avail > s->slave_buffer)
		avail = (snd_pcm_sframes_t)s->slave_buffer;
	long long queued = (long long)s->slave_buffer - (long long)avail;
	long long given = (long long)(s->written - s->slave_base) + (long long)s->primed;
	long long taken = given - queued - (long long)s->primed;   /* the silence goes first */
	long long extra = (long long)io->buffer_size - (long long)s->slave_buffer;
	if (extra < 0)
		extra = 0;
	long long played = (long long)s->slave_base + (taken > 0 ? taken : 0) - extra;
	/* An output that took nothing of the sound in its first WATCH_MS of playing is opened again, twice in a stream at
	   most (2026-11-30, a tester, #19: the browser's sound moved to the earbuds right after the Player let them go and
	   stayed silent until the earbuds were chosen again, which opens the output anew; on a computer the same move
	   plays). What it took goes to the log either way. */
	if (!s->watched && (s->io.state == SND_PCM_STATE_RUNNING || s->io.state == SND_PCM_STATE_DRAINING)) {
		unsigned long long t = now_ms();
		if (!s->watch_at)
			s->watch_at = t;
		else if (t - s->watch_at >= WATCH_MS) {
			s->watched = true;
			char took[NAME_MAX_LEN + 64];
			snprintf(took, sizeof(took), "%s %lld frames in its first %u ms;", s->current, taken > 0 ? taken : 0, WATCH_MS);
			if (taken <= 0 && s->reopened < 2) {
				s->reopened++;
				char name[NAME_MAX_LEN];
				copy_name(name, s->current);
				int err = reopen(s, name);
				note(took, err < 0 ? "cannot open it again" : "opened again", err);
				return err < 0 ? err : (snd_pcm_sframes_t)(s->played % io->buffer_size);
			}
			/* Opened again twice and still taking nothing: the sound goes to the silent output (or the fallback), so
			   that the browser's writes and its drain never wait for good on it (a write or a drain into an output
			   that takes nothing waited without end on a computer: a page whose sound hangs freezes; 2026-11-30, a
			   tester, #19: the screen froze when a second video started with the earbuds connected). The output
			   chosen is tried again five seconds later. */
			if (taken <= 0) {
				const char *away = s->silent ? s->silent : s->fallback;
				int err = strcmp(away, s->current) ? reopen(s, away) : 0;
				note(took, "given up for the silent output", err);
				s->retry_at = now_ms() + 5000ull;
				return err < 0 ? err : (snd_pcm_sframes_t)(s->played % io->buffer_size);
			}
			note(took, "it plays", 0);
		}
	}
	if (played > (long long)s->played)
		s->played = (unsigned long long)played;
	return (snd_pcm_sframes_t)(s->played % io->buffer_size);
}

static int sw_delay(snd_pcm_ioplug_t *io, snd_pcm_sframes_t *delayp)
{
	Switch *s = io->private_data;
	snd_pcm_sframes_t delay = 0;
	if (!s->slave || snd_pcm_delay(s->slave, &delay) < 0 || delay < 0)
		delay = 0;
	*delayp = delay;
	return 0;
}

static snd_pcm_sframes_t sw_transfer(snd_pcm_ioplug_t *io, const snd_pcm_channel_area_t *areas,
				     snd_pcm_uframes_t offset, snd_pcm_uframes_t size)
{
	Switch *s = io->private_data;
	maybe_switch(s);
	if (!s->slave)
		return -EBADFD;
	const char *data = (const char *)areas->addr + (areas->first + areas->step * offset) / 8;
	snd_pcm_sframes_t n = snd_pcm_writei(s->slave, data, size);
	if (n == -EPIPE || n == -ESTRPIPE) {
		if (snd_pcm_recover(s->slave, (int)n, 1) >= 0)
			n = snd_pcm_writei(s->slave, data, size);
	}
	if (n == -EAGAIN) {
		/* full and not started yet: start it, the browser writes the rest later */
		if (snd_pcm_state(s->slave) == SND_PCM_STATE_PREPARED)
			snd_pcm_start(s->slave);
		return 0;
	}
	if (n < 0 && strcmp(s->current, s->fallback)) {
		/* the output went away (headphones off or out of reach): the phone takes the sound */
		note("stopped playing to", s->current, (int)n);
		if (reopen(s, s->fallback) >= 0) {
			note("moved to", s->current, 0);
			s->retry_at = now_ms() + SWITCH_RETRY_MS;
			n = snd_pcm_writei(s->slave, data, size);
			if (n == -EAGAIN)
				return 0;
		}
	}
	if (n < 0)
		return n;
	s->written += (unsigned long long)n;
	return n;
}

static int sw_poll_count(snd_pcm_ioplug_t *io)
{
	Switch *s = io->private_data;
	return s->slave ? snd_pcm_poll_descriptors_count(s->slave) : 1;
}

static int sw_poll_descriptors(snd_pcm_ioplug_t *io, struct pollfd *pfd, unsigned int space)
{
	Switch *s = io->private_data;
	if (s->slave)
		return snd_pcm_poll_descriptors(s->slave, pfd, space);
	if (space < 1)
		return 0;
	pfd->fd = s->event_fd;
	pfd->events = POLLOUT;
	pfd->revents = 0;
	return 1;
}

static int sw_poll_revents(snd_pcm_ioplug_t *io, struct pollfd *pfd, unsigned int nfds, unsigned short *revents)
{
	Switch *s = io->private_data;
	if (s->slave)
		return snd_pcm_poll_descriptors_revents(s->slave, pfd, nfds, revents);
	*revents = nfds && (pfd[0].revents & POLLOUT) ? POLLOUT : 0;
	return 0;
}

static int sw_close(snd_pcm_ioplug_t *io)
{
	Switch *s = io->private_data;
	if (s->slave)
		snd_pcm_close(s->slave);
	if (s->event_fd >= 0)
		close(s->event_fd);
	free(s->select);
	free(s->fallback);
	free(s->silent);
	free(s);
	return 0;
}

static const snd_pcm_ioplug_callback_t callbacks = {
	.start = sw_start,
	.stop = sw_stop,
	.pointer = sw_pointer,
	.transfer = sw_transfer,
	.close = sw_close,
	.hw_params = sw_hw_params,
	.hw_free = sw_hw_free,
	.prepare = sw_prepare,
	.delay = sw_delay,
	.poll_descriptors_count = sw_poll_count,
	.poll_descriptors = sw_poll_descriptors,
	.poll_revents = sw_poll_revents,
};

SND_PCM_PLUGIN_DEFINE_FUNC(a22x_switch)
{
	snd_config_iterator_t i, next;
	const char *select = NULL, *fallback = NULL, *silent = NULL;
	(void)root;
	snd_config_for_each(i, next, conf) {
		snd_config_t *n = snd_config_iterator_entry(i);
		const char *id;
		if (snd_config_get_id(n, &id) < 0)
			continue;
		if (!strcmp(id, "comment") || !strcmp(id, "type") || !strcmp(id, "hint"))
			continue;
		if (!strcmp(id, "select")) {
			if (snd_config_get_string(n, &select) < 0)
				return -EINVAL;
			continue;
		}
		if (!strcmp(id, "fallback")) {
			if (snd_config_get_string(n, &fallback) < 0)
				return -EINVAL;
			continue;
		}
		if (!strcmp(id, "silent")) {
			if (snd_config_get_string(n, &silent) < 0 || strlen(silent) >= NAME_MAX_LEN)
				return -EINVAL;
			continue;
		}
		SNDERR("Unknown field %s", id);
		return -EINVAL;
	}
	if (!select || !fallback || strlen(fallback) >= NAME_MAX_LEN) {
		SNDERR("a22x_switch needs select and fallback");
		return -EINVAL;
	}
	if (stream != SND_PCM_STREAM_PLAYBACK)
		return -EINVAL;
	Switch *s = calloc(1, sizeof(*s));
	if (!s)
		return -ENOMEM;
	s->select = strdup(select);
	s->fallback = strdup(fallback);
	s->silent = silent ? strdup(silent) : NULL;
	s->event_fd = eventfd(0, EFD_CLOEXEC | EFD_NONBLOCK);
	if (!s->select || !s->fallback || (silent && !s->silent) || s->event_fd < 0) {
		int err = s->event_fd < 0 ? -errno : -ENOMEM;
		if (s->event_fd >= 0)
			close(s->event_fd);
		free(s->select);
		free(s->fallback);
		free(s->silent);
		free(s);
		return err;
	}
	copy_name(s->wanted, s->fallback);
	s->io.version = SND_PCM_IOPLUG_VERSION;
	s->io.name = "A22x sound output";
	s->io.callback = &callbacks;
	s->io.private_data = s;
	s->io.poll_fd = s->event_fd;
	s->io.poll_events = POLLOUT;
	s->io.mmap_rw = 0;
	int err = snd_pcm_ioplug_create(&s->io, name, stream, mode);
	if (err < 0) {
		close(s->event_fd);
		free(s->select);
		free(s->fallback);
		free(s->silent);
		free(s);
		return err;
	}
	static const unsigned int access[] = {SND_PCM_ACCESS_RW_INTERLEAVED};
	static const unsigned int formats[] = {SND_PCM_FORMAT_S16_LE, SND_PCM_FORMAT_S32_LE, SND_PCM_FORMAT_FLOAT_LE,
					       SND_PCM_FORMAT_S24_LE, SND_PCM_FORMAT_U8};
	if ((err = snd_pcm_ioplug_set_param_list(&s->io, SND_PCM_IOPLUG_HW_ACCESS, 1, access)) < 0 ||
	    (err = snd_pcm_ioplug_set_param_list(&s->io, SND_PCM_IOPLUG_HW_FORMAT, sizeof(formats) / sizeof(formats[0]), formats)) < 0 ||
	    (err = snd_pcm_ioplug_set_param_minmax(&s->io, SND_PCM_IOPLUG_HW_CHANNELS, 1, 8)) < 0 ||
	    (err = snd_pcm_ioplug_set_param_minmax(&s->io, SND_PCM_IOPLUG_HW_RATE, 8000, 192000)) < 0 ||
	    (err = snd_pcm_ioplug_set_param_minmax(&s->io, SND_PCM_IOPLUG_HW_PERIOD_BYTES, 256, 1 << 20)) < 0 ||
	    (err = snd_pcm_ioplug_set_param_minmax(&s->io, SND_PCM_IOPLUG_HW_PERIODS, 2, 64)) < 0 ||
	    (err = snd_pcm_ioplug_set_param_minmax(&s->io, SND_PCM_IOPLUG_HW_BUFFER_BYTES, 1024, 4 << 20)) < 0) {
		snd_pcm_ioplug_delete(&s->io);
		return err;
	}
	*pcmp = s->io.pcm;
	return 0;
}

SND_PCM_PLUGIN_SYMBOL(a22x_switch);
