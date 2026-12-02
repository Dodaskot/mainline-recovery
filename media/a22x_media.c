// SPDX-License-Identifier: MIT
/*
 * a22x-media: the recovery's player of local music and video (2026-11-22, the owner).
 *
 * One file plays at a time; the interface keeps the queue. FFmpeg (Alpine's libraries, in the media
 * runtime the recovery downloads like the browser's) reads and decodes it. Sound goes to ALSA, to the
 * device the interface names: the recovery's speaker ("default", sound.py's configuration) or a
 * Bluetooth device through BlueALSA ("bluealsa:DEV=..."), at 48 kHz in stereo, with the player's own
 * volume. Pictures are scaled to the size the interface asks for (a window over the interface, or the
 * whole panel) and written to a shared memory file the interface maps; the sound's clock decides when
 * each shows. The player runs at a low priority: backups, restores and flashing come first.
 *
 * Control, one line each on the socket (the interface is the only client):
 *   open PATH            play PATH from its start (paused when "open-paused")
 *   openfd               play the file whose descriptor came with this line (SCM_RIGHTS); the interface
 *                        opens it outside, so no card is mounted where the player runs ("openfd-paused")
 *   play | pause | stop
 *   seek MS              go to MS
 *   volume PERCENT       0..100, the player's own gain
 *   output DEVICE        ALSA device for the sound; the stream moves there at once
 *   video W H            the size pictures are scaled to (0 0: no pictures, sound only)
 *   picture SEQ W H      decode the picture whose descriptor came with this line, to fit W x H (2026-11-28)
 *   quit
 * Reports, one line each:
 *   state playing=0|1 position=MS duration=MS video=0|1 width=W height=H output=DEVICE
 *   title TEXT / artist TEXT
 *   frame SEQ W H        a picture is in the shared memory (sent once with the descriptor: "shm")
 *   picture SEQ W H TURN the picture asked for, in a memory file of its own sent with this line: a 16-byte
 *                        head ("PHT1", width, height, stride) and its rows, BGRA; TURN: degrees clockwise
 *   picture-error SEQ TEXT
 *   ended | error TEXT
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>

#include <alsa/asoundlib.h>
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/channel_layout.h>
#include <libavutil/display.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswresample/swresample.h>
#include <libswscale/swscale.h>

#define RATE 48000
#define SHM_BYTES (1080u * 2408u * 4u + 64u)
#define LINE_MAX_BYTES 4200

struct shm_head { uint32_t seq, width, height, stride; };

static int client = -1;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t wake = PTHREAD_COND_INITIALIZER;

/* What the interface asked for; the play thread follows it. */
static char want_path[4096], want_output[256] = "default";
static bool want_open, want_playing, want_stop, want_quit;
static int64_t want_seek = -1;
static atomic_int volume = 100;
static atomic_int video_w, video_h;
static atomic_bool output_changed;

static int shm_fd = -1;
static int received_fd = -1, playing_fd = -1;   /* a descriptor sent with the last line; the file now open */
static uint8_t *shm;

static void say(const char *fmt, ...)
{
	char line[LINE_MAX_BYTES];
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(line, sizeof(line) - 1, fmt, ap);
	va_end(ap);
	if (n < 0)
		return;
	if (n > (int)sizeof(line) - 2)
		n = sizeof(line) - 2;
	line[n++] = '\n';
	pthread_mutex_lock(&lock);
	if (client >= 0 && send(client, line, (size_t)n, MSG_NOSIGNAL | MSG_DONTWAIT) < 0 && errno != EAGAIN)
		client = -1;
	pthread_mutex_unlock(&lock);
}

static uint64_t now_us(void)
{
	struct timespec t;
	clock_gettime(CLOCK_MONOTONIC, &t);
	return (uint64_t)t.tv_sec * 1000000u + (uint64_t)t.tv_nsec / 1000u;
}

/* --- sound -------------------------------------------------------------------------------------------- */
static snd_pcm_t *pcm;
static char pcm_name[256];

static void pcm_close(void)
{
	if (pcm) {
		snd_pcm_drop(pcm);
		snd_pcm_close(pcm);
		pcm = NULL;
	}
}

/* The sound output NAME, opened for 48 kHz stereo. Bluetooth headphones take one stream at a time (BlueALSA), and the
   phone's own device too: when another program has it (the browser), the interface is told at once ("busy": it moves
   the browser's sound off the headphones) and the output is tried again for five seconds (a browser that paused
   keeps its stream open for some seconds more) before the player gives up; so is a Bluetooth output not there yet
   (2026-11-30, a tester, #19: with the headphones the first file after the browser said "refuses 48 kHz stereo"). */
static bool pcm_open(const char *name)
{
	pcm_close();
	int err = 0;
	const char *stage = "";
	for (int tries = 0; tries < 50; tries++) {
		stage = "";
		err = snd_pcm_open(&pcm, name, SND_PCM_STREAM_PLAYBACK, 0);
		if (err >= 0) {
			/* A long buffer: the decoder may wait behind a backup for a while without a gap in the sound. */
			stage = " refuses 48 kHz stereo";
			err = snd_pcm_set_params(pcm, SND_PCM_FORMAT_S16_LE, SND_PCM_ACCESS_RW_INTERLEAVED, 2, RATE, 1, 400000);
			if (err < 0)
				snd_pcm_close(pcm);
		}
		if (err >= 0) {
			snprintf(pcm_name, sizeof(pcm_name), "%s", name);
			return true;
		}
		pcm = NULL;
		/* Headphones just connected: BlueZ says so a moment before BlueALSA has their output (2026-11-30, a tester,
		   #19, beta53's log: the earbuds were chosen as they connected, the MP3 started then and stopped on «No such
		   device» while BlueALSA did not have them yet). Their output is waited for as a busy one is. */
		bool coming = err == -ENODEV && !strncmp(name, "a22x_bt:", 8);
		if (err != -EBUSY && !coming)
			break;
		if (!tries && err == -EBUSY)
			say("busy");
		struct timespec wait = { 0, 100000000L };
		nanosleep(&wait, NULL);
	}
	/* the reason goes to the player's log, which a diagnostic export carries (2026-11-27) */
	fprintf(stderr, "a22x-media: sound output %s%s: %s\n", name, stage, snd_strerror(err));
	if (err == -EBUSY)
		say("error Another sound has the output. Stop it and play again.");
	else if (stage[0])
		say("error The sound output %s refuses 48 kHz stereo", name);
	else
		say("error Cannot open the sound output %s", name);
	return false;
}

static int64_t pcm_delay_us(void)
{
	snd_pcm_sframes_t delay = 0;
	if (!pcm || snd_pcm_delay(pcm, &delay) < 0 || delay < 0)
		return 0;
	return (int64_t)delay * 1000000 / RATE;
}

static void pcm_write(int16_t *samples, int frames)
{
	int gain = atomic_load(&volume);
	if (gain < 100)
		for (int n = 0; n < frames * 2; n++)
			samples[n] = (int16_t)(samples[n] * gain / 100);
	while (pcm && frames > 0) {
		snd_pcm_sframes_t done = snd_pcm_writei(pcm, samples, (snd_pcm_uframes_t)frames);
		if (done == -EPIPE || done == -ESTRPIPE || done == -EINTR) {
			snd_pcm_recover(pcm, (int)done, 1);
			continue;
		}
		if (done < 0) {
			say("error The sound output stopped: %s", snd_strerror((int)done));
			pcm_close();
			return;
		}
		samples += done * 2;
		frames -= (int)done;
	}
}

/* --- one file ---------------------------------------------------------------------------------------- */
struct play {
	AVFormatContext *fmt;
	AVCodecContext *audio, *video;
	int audio_index, video_index;
	SwrContext *swr;
	struct SwsContext *sws;
	int sws_w, sws_h, sws_src_w, sws_src_h, sws_src_fmt;
	AVFrame *frame;
	AVPacket *packet;
	int64_t duration_ms;
	int64_t clock_us;          /* the position of the sound written last, in the file's time */
	uint64_t wall_base;        /* without sound: when position 0 would have been */
	uint32_t seq;
	bool playing;
	/* After a seek the file is read again from the key frame before the place asked for: its sound and
	   pictures before that place are left out (2026-11-27: a video seeked to 10 s played its sound from
	   the key frame at 8.3 s, and the position went back). -1: nothing to leave out. */
	int64_t skip_audio_until, skip_video_until;
};

static void play_close(struct play *p)
{
	avcodec_free_context(&p->audio);
	avcodec_free_context(&p->video);
	swr_free(&p->swr);
	sws_freeContext(p->sws);
	av_frame_free(&p->frame);
	av_packet_free(&p->packet);
	avformat_close_input(&p->fmt);
	memset(p, 0, sizeof(*p));
	p->audio_index = p->video_index = -1;
	p->skip_audio_until = p->skip_video_until = -1;
}

static AVCodecContext *open_stream(AVFormatContext *fmt, int index)
{
	const AVCodec *codec = avcodec_find_decoder(fmt->streams[index]->codecpar->codec_id);
	if (!codec)
		return NULL;
	AVCodecContext *ctx = avcodec_alloc_context3(codec);
	if (!ctx || avcodec_parameters_to_context(ctx, fmt->streams[index]->codecpar) < 0) {
		avcodec_free_context(&ctx);
		return NULL;
	}
	ctx->thread_count = 4;
	if (avcodec_open2(ctx, codec, NULL) < 0)
		avcodec_free_context(&ctx);
	return ctx;
}

static void tag(AVFormatContext *fmt, const char *key, const char *report)
{
	AVDictionaryEntry *e = av_dict_get(fmt->metadata, key, NULL, 0);
	if (e && e->value[0]) {
		char text[1001];
		snprintf(text, sizeof(text), "%.1000s", e->value);
		for (char *p = text; *p; p++)
			if (*p == '\n' || *p == '\r') *p = ' ';
		say("%s %s", report, text);
	}
}

#ifdef MAINLINE_SHELL
/* libavformat opens the checked descriptor once. Demuxers that refer to
 * another local file or network resource cannot open a secondary input. */
static int desktop_io_open(AVFormatContext *fmt, AVIOContext **io, const char *url, int flags, AVDictionary **options)
{
	if (!fmt->opaque || strcmp(fmt->opaque, url) || flags != AVIO_FLAG_READ)
		return AVERROR(EACCES);
	fmt->opaque = NULL;
	return avio_open2(io, url, flags, &fmt->interrupt_callback, options);
}
#endif

static int open_input(AVFormatContext **fmt, const char *path)
{
#ifdef MAINLINE_SHELL
	*fmt = avformat_alloc_context();
	if (!*fmt)
		return AVERROR(ENOMEM);
	(*fmt)->io_open = desktop_io_open;
	(*fmt)->opaque = (void *)path;
#endif
	return avformat_open_input(fmt, path, NULL, NULL);
}

static bool play_open(struct play *p, const char *path)
{
	play_close(p);
	int err = open_input(&p->fmt, path);
	if (err >= 0)
		err = avformat_find_stream_info(p->fmt, NULL);
	if (err < 0) {
		char why[128];
		av_strerror(err, why, sizeof(why));
		fprintf(stderr, "a22x-media: open: %s\n", why);
		say("error This file cannot be read as music or video");
		play_close(p);
		return false;
	}
	p->audio_index = av_find_best_stream(p->fmt, AVMEDIA_TYPE_AUDIO, -1, -1, NULL, 0);
	p->video_index = av_find_best_stream(p->fmt, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
	/* A cover picture inside a music file is no video. */
	if (p->video_index >= 0 && (p->fmt->streams[p->video_index]->disposition & AV_DISPOSITION_ATTACHED_PIC))
		p->video_index = -1;
	if (p->audio_index >= 0 && !(p->audio = open_stream(p->fmt, p->audio_index)))
		p->audio_index = -1;
	if (p->video_index >= 0 && !(p->video = open_stream(p->fmt, p->video_index)))
		p->video_index = -1;
	if (p->audio_index < 0 && p->video_index < 0) {
		say("error No sound or picture this player can decode");
		play_close(p);
		return false;
	}
	if (p->audio) {
		AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
		if (swr_alloc_set_opts2(&p->swr, &stereo, AV_SAMPLE_FMT_S16, RATE, &p->audio->ch_layout,
					p->audio->sample_fmt, p->audio->sample_rate, 0, NULL) < 0 || swr_init(p->swr) < 0) {
			say("error The sound of this file cannot be converted");
			play_close(p);
			return false;
		}
	}
	p->frame = av_frame_alloc();
	p->packet = av_packet_alloc();
	p->duration_ms = p->fmt->duration > 0 ? p->fmt->duration / 1000 : 0;
	tag(p->fmt, "title", "title");
	tag(p->fmt, "artist", "artist");
	return true;
}

static int64_t stream_us(const struct play *p, int index, int64_t pts)
{
	AVRational base = p->fmt->streams[index]->time_base;
	if (pts == AV_NOPTS_VALUE)
		return -1;
	int64_t start = p->fmt->start_time != AV_NOPTS_VALUE ? p->fmt->start_time : 0;
	return av_rescale_q(pts, base, AV_TIME_BASE_Q) - start;
}

/* The position now: the sound written, less what still waits in the device; or the wall clock. */
static int64_t position_us(const struct play *p)
{
	if (p->audio && pcm)
		return p->clock_us - pcm_delay_us();
	return p->playing ? (int64_t)(now_us() - p->wall_base) : p->clock_us;
}

static void report(const struct play *p)
{
	int64_t pos = position_us(p);
	say("state playing=%d position=%lld duration=%lld video=%d width=%d height=%d output=%s", p->playing,
	    (long long)(pos > 0 ? pos / 1000 : 0), (long long)p->duration_ms, p->video != NULL,
	    p->video ? p->video->width : 0, p->video ? p->video->height : 0, pcm_name[0] ? pcm_name : want_output);
}

static void show_picture(struct play *p)
{
	int w = atomic_load(&video_w), h = atomic_load(&video_h);
	if (w <= 0 || h <= 0 || !shm)
		return;
	if ((uint64_t)w * (uint64_t)h * 4u + sizeof(struct shm_head) > SHM_BYTES)
		return;
	AVFrame *f = p->frame;
	if (!p->sws || p->sws_w != w || p->sws_h != h || p->sws_src_w != f->width || p->sws_src_h != f->height ||
	    p->sws_src_fmt != f->format) {
		sws_freeContext(p->sws);
		p->sws = sws_getContext(f->width, f->height, (enum AVPixelFormat)f->format, w, h, AV_PIX_FMT_BGRA,
					SWS_BILINEAR, NULL, NULL, NULL);
		p->sws_w = w;
		p->sws_h = h;
		p->sws_src_w = f->width;
		p->sws_src_h = f->height;
		p->sws_src_fmt = f->format;
		if (!p->sws)
			return;
	}
	struct shm_head *head = (struct shm_head *)shm;
	uint8_t *dst[4] = { shm + sizeof(*head) };
	int stride[4] = { w * 4 };
	sws_scale(p->sws, (const uint8_t *const *)f->data, f->linesize, 0, f->height, dst, stride);
	head->width = (uint32_t)w;
	head->height = (uint32_t)h;
	head->stride = (uint32_t)w * 4u;
	__atomic_store_n(&head->seq, ++p->seq, __ATOMIC_RELEASE);
	say("frame %u %d %d", p->seq, w, h);
}

static void decode_audio(struct play *p)
{
	if (avcodec_send_packet(p->audio, p->packet) < 0)
		return;
	while (avcodec_receive_frame(p->audio, p->frame) == 0) {
		int64_t at = stream_us(p, p->audio_index, p->frame->best_effort_timestamp);
		int out = swr_get_out_samples(p->swr, p->frame->nb_samples);
		int16_t *buf = malloc((size_t)out * 4u + 64u);
		if (!buf)
			return;
		uint8_t *planes[1] = { (uint8_t *)buf };
		int n = swr_convert(p->swr, planes, out, (const uint8_t **)p->frame->extended_data, p->frame->nb_samples);
		int16_t *from = buf;
		if (n > 0 && p->skip_audio_until >= 0) {
			int64_t drop = at >= 0 ? (p->skip_audio_until - at) * RATE / 1000000 : 0;
			if (drop >= n) {
				free(buf);
				continue;       /* all of it before the place asked for */
			}
			if (drop > 0) {
				from += drop * 2;
				n -= (int)drop;
				at = p->skip_audio_until;
			}
			p->skip_audio_until = -1;
		}
		if (n > 0) {
			pcm_write(from, n);
			if (at >= 0)
				p->clock_us = at + (int64_t)n * 1000000 / RATE;
			else
				p->clock_us += (int64_t)n * 1000000 / RATE;
		}
		free(buf);
	}
}

static void decode_video(struct play *p)
{
	if (avcodec_send_packet(p->video, p->packet) < 0)
		return;
	while (avcodec_receive_frame(p->video, p->frame) == 0) {
		int64_t at = stream_us(p, p->video_index, p->frame->best_effort_timestamp);
		if (p->skip_video_until >= 0) {
			if (at >= 0 && at < p->skip_video_until)
				continue;       /* decoded for the next ones, not shown */
			p->skip_video_until = -1;
		}
		if (!p->audio && at >= 0 && p->playing) {
			/* No sound: the wall clock paces the pictures. */
			int64_t ahead = at - (int64_t)(now_us() - p->wall_base);
			if (ahead > 0 && ahead < 2000000)
				usleep((useconds_t)ahead);
			p->clock_us = at;
		} else if (at >= 0) {
			int64_t ahead = at - position_us(p);
			if (ahead < -120000)
				continue;           /* late: skip, the sound goes on */
			if (ahead > 0 && ahead < 500000)
				usleep((useconds_t)ahead);
		}
		show_picture(p);
	}
}

static void *player(void *unused)
{
	(void)unused;
	struct play p;
	memset(&p, 0, sizeof(p));
	p.audio_index = p.video_index = -1;
	p.skip_audio_until = p.skip_video_until = -1;
	uint64_t last_report = 0;
	for (;;) {
		pthread_mutex_lock(&lock);
		/* a pause asked is done before waiting (2026-11-30, a tester, #19, beta54's log: the interface paused the player
		   for the browser and the player never said it paused; the thread went to wait at once, so the output was not
		   let go and the pause never told, and the headphones stayed the player's) */
		while (!want_quit && !want_open && !want_stop && want_seek < 0 && !atomic_load(&output_changed) &&
		       !(p.fmt && want_playing) && !(p.playing && !want_playing))
			pthread_cond_wait(&wake, &lock);
		if (want_quit) {
			pthread_mutex_unlock(&lock);
			break;
		}
		bool open = want_open, stop = want_stop, out = atomic_exchange(&output_changed, false);
		char path[4096], device[256];
		snprintf(path, sizeof(path), "%s", want_path);
		int opening_fd = -1;
		if (open && !strncmp(path, "/proc/self/fd/", 14)) {
			opening_fd = fcntl(playing_fd, F_DUPFD_CLOEXEC, 3);
			snprintf(path, sizeof(path), "/proc/self/fd/%d", opening_fd);
		}
		snprintf(device, sizeof(device), "%s", want_output);
		int64_t seek = want_seek;
		want_open = want_stop = false;
		want_seek = -1;
		bool playing = want_playing;
		pthread_mutex_unlock(&lock);

		if (stop) {
			if (opening_fd >= 0) close(opening_fd);
			play_close(&p);
			pcm_close();
			say("state playing=0 position=0 duration=0 video=0 width=0 height=0 output=%s", device);
			continue;
		}
		if (open) {
			pcm_close();
			bool opened = play_open(&p, path);
			if (opening_fd >= 0) close(opening_fd);
			if (!opened) {
				say("ended");
				continue;
			}
			p.clock_us = 0;
			p.wall_base = now_us();
		}
		if (!p.fmt)
			continue;
		/* the output is held only while playing: paused, it is free for another program's sound (2026-11-30, a
		   tester, #19: a paused file kept the headphones and the browser had no sound) */
		if ((out || !pcm) && p.audio && playing && !pcm_open(device)) {
			pthread_mutex_lock(&lock);
			want_playing = false;
			pthread_mutex_unlock(&lock);
			playing = false;
		}
		if (seek >= 0) {
			if (av_seek_frame(p.fmt, -1, seek * 1000 + (p.fmt->start_time != AV_NOPTS_VALUE ? p.fmt->start_time : 0),
					  AVSEEK_FLAG_BACKWARD) >= 0) {
				if (p.audio)
					avcodec_flush_buffers(p.audio);
				if (p.video)
					avcodec_flush_buffers(p.video);
				if (pcm)
					snd_pcm_drop(pcm), snd_pcm_prepare(pcm);
				p.clock_us = seek * 1000;
				p.wall_base = now_us() - (uint64_t)seek * 1000u;
				p.skip_audio_until = p.audio ? seek * 1000 : -1;
				p.skip_video_until = p.video ? seek * 1000 : -1;
			}
		}
		if (playing != p.playing || (!playing && (seek >= 0 || open))) {
			if (playing && !p.audio)
				p.wall_base = now_us() - (uint64_t)(p.clock_us > 0 ? p.clock_us : 0);
			p.playing = playing;
			/* told first, then the output let go: the interface frees the headphones for the browser at once */
			report(&p);
			if (!playing)
				pcm_close();
		}
		if (!p.playing)
			continue;
		/* One packet a turn, so a command waits no longer than one packet's decoding. */
		int got = av_read_frame(p.fmt, p.packet);
		if (got < 0) {
			if (pcm)
				snd_pcm_drain(pcm);
			report(&p);
			say("ended");
			play_close(&p);
			pcm_close();
			pthread_mutex_lock(&lock);
			want_playing = false;
			pthread_mutex_unlock(&lock);
			continue;
		}
		if (p.packet->stream_index == p.audio_index)
			decode_audio(&p);
		else if (p.packet->stream_index == p.video_index)
			decode_video(&p);
		av_packet_unref(p.packet);
		if (now_us() - last_report > 500000) {
			last_report = now_us();
			report(&p);
		}
	}
	play_close(&p);
	pcm_close();
	return NULL;
}

/* --- pictures ---------------------------------------------------------------------------------------- */
/* A picture the interface does not decode itself (WebP, HEIC, AVIF, TIFF; 2026-11-28, the owner: photos of
   different formats in the player and in Files): decoded here in a thread of its own, scaled to fit what the
   interface asked for, and sent back in a memory file of its own, so the frames of a video playing meanwhile
   stay where they are. A HEIC made of tiles (as phones save them) is put together from its tiles first. */
#define PICTURE_MAGIC 0x31544850u   /* "PHT1" */
#define PICTURE_SIDE 4096
#define PICTURE_CANVAS_MAX (12000u * 12000u)
struct picture_job { int fd, w, h; unsigned int seq; };

/* The first picture of stream INDEX, from its first packet: a decoder of its own, drained. */
static AVFrame *picture_decode(AVFormatContext *fmt, int index, AVPacket *packet)
{
	AVCodecContext *ctx = open_stream(fmt, index);
	AVFrame *frame = av_frame_alloc();
	bool got = false;
	if (ctx && frame) {
		ctx->thread_count = 2;
		if (packet) {
			if (avcodec_send_packet(ctx, packet) >= 0)
				got = avcodec_receive_frame(ctx, frame) >= 0;
		} else {
			AVPacket *p = av_packet_alloc();
			while (p && !got && av_read_frame(fmt, p) >= 0) {
				if (p->stream_index == index && avcodec_send_packet(ctx, p) >= 0)
					got = avcodec_receive_frame(ctx, frame) >= 0;
				av_packet_unref(p);
			}
			av_packet_free(&p);
		}
		if (!got && avcodec_send_packet(ctx, NULL) >= 0)
			got = avcodec_receive_frame(ctx, frame) >= 0;
	}
	avcodec_free_context(&ctx);
	if (!got)
		av_frame_free(&frame);
	return frame;
}

/* FRAME as BGRA into DST (DW x DH, its rows STRIDE bytes apart). */
static bool picture_convert(const AVFrame *frame, uint8_t *dst, int dw, int dh, int stride)
{
	struct SwsContext *sws = sws_getContext(frame->width, frame->height, (enum AVPixelFormat)frame->format, dw, dh,
						AV_PIX_FMT_BGRA, SWS_AREA | SWS_ACCURATE_RND, NULL, NULL, NULL);
	if (!sws)
		return false;
	uint8_t *d[4] = { dst };
	int s[4] = { stride };
	sws_scale(sws, (const uint8_t *const *)frame->data, frame->linesize, 0, frame->height, d, s);
	sws_freeContext(sws);
	return true;
}

/* The turn a display matrix asks for, as degrees clockwise (0, 90, 180, 270). */
static int picture_turn(const AVPacketSideData *side, int count)
{
	const AVPacketSideData *m = av_packet_side_data_get(side, count, AV_PKT_DATA_DISPLAYMATRIX);
	if (!m || m->size < 9 * sizeof(int32_t))
		return 0;
	double angle = av_display_rotation_get((const int32_t *)m->data);  /* counter-clockwise */
	if (angle != angle)
		return 0;
	int quarter = (int)((-angle >= 0 ? -angle + 45 : -angle - 45) / 90);
	return ((quarter % 4) + 4) % 4 * 90;
}

/* A HEIC of tiles: every tile's first packet, decoded into the canvas at its place. */
#if LIBAVFORMAT_VERSION_MAJOR >= 61
static int tile_stream(const AVStreamGroup *group, unsigned index)
{
#if LIBAVFORMAT_VERSION_INT >= AV_VERSION_INT(63, 10, 100)
	if (index >= group->nb_entries || group->entries[index]->type != AV_STREAM_GROUP_ENTRY_STREAM)
		return -1;
	return group->entries[index]->stream->index;
#else
	return index < group->nb_streams ? group->streams[index]->index : -1;
#endif
}
static AVFrame *picture_grid(AVFormatContext *fmt, const AVStreamGroup *group, int *turn)
{
	const AVStreamGroupTileGrid *grid = group->params.tile_grid;
	if (!grid || !grid->nb_tiles || grid->coded_width <= 0 || grid->coded_height <= 0 ||
	    (uint64_t)grid->coded_width * (uint64_t)grid->coded_height > PICTURE_CANVAS_MAX)
		return NULL;
	AVPacket **first = calloc(fmt->nb_streams, sizeof(*first));
	AVFrame *canvas = av_frame_alloc();
	if (!first || !canvas)
		goto fail;
	canvas->format = AV_PIX_FMT_BGRA;
	canvas->width = grid->coded_width;
	canvas->height = grid->coded_height;
	if (av_frame_get_buffer(canvas, 0) < 0)
		goto fail;
	for (int y = 0; y < canvas->height; y++)
		for (int x = 0; x < canvas->width; x++)
			memcpy(canvas->data[0] + (size_t)y * (size_t)canvas->linesize[0] + (size_t)x * 4, grid->background, 4);
	AVPacket *packet = av_packet_alloc();
	unsigned int wanted = 0;
	while (packet && wanted < grid->nb_tiles && av_read_frame(fmt, packet) >= 0) {
		unsigned int s = (unsigned int)packet->stream_index;
		if (s < fmt->nb_streams && !first[s]) {
			for (unsigned int k = 0; k < grid->nb_tiles; k++)
				if (tile_stream(group, grid->offsets[k].idx) == (int)s) {
					first[s] = av_packet_clone(packet);
					wanted++;
					break;
				}
		}
		av_packet_unref(packet);
	}
	av_packet_free(&packet);
	/* One decoder and one conversion for every tile: the tiles share their parameters, and a decoder and a
	   conversion made again for each of a photo's 48 tiles took most of its second (2026-11-28, on the phone). */
	AVCodecContext *dec = NULL;
	AVFrame *tile = av_frame_alloc();
	struct SwsContext *sws = NULL;
	uint8_t *rows = NULL;
	size_t rows_size = 0;
	bool good = tile != NULL;
	for (unsigned int k = 0; good && k < grid->nb_tiles; k++) {
		int index = tile_stream(group, grid->offsets[k].idx);
		if (index < 0 || (unsigned)index >= fmt->nb_streams) {
			good = false;
			break;
		}
		if (!first[index]) {
			good = false;
			break;
		}
		if (!dec) {
			dec = open_stream(fmt, index);
			if (!dec) {
				good = false;
				break;
			}
		}
		bool got = avcodec_send_packet(dec, first[index]) >= 0 && avcodec_receive_frame(dec, tile) >= 0;
		if (!got && avcodec_send_packet(dec, NULL) >= 0)
			got = avcodec_receive_frame(dec, tile) >= 0;
		avcodec_flush_buffers(dec);
		if (!got) {
			good = false;
			break;
		}
		int x = grid->offsets[k].horizontal, y = grid->offsets[k].vertical, w = tile->width, h = tile->height;
		if (x >= 0 && y >= 0 && x < canvas->width && y < canvas->height) {
			if (x + w > canvas->width)
				w = canvas->width - x;
			if (y + h > canvas->height)
				h = canvas->height - y;
			/* the whole tile converted, its part inside the canvas copied */
			size_t need = (size_t)tile->width * (size_t)tile->height * 4;
			if (need > rows_size) {
				free(rows);
				rows = malloc(need);
				rows_size = rows ? need : 0;
			}
			sws = sws_getCachedContext(sws, tile->width, tile->height, (enum AVPixelFormat)tile->format, tile->width,
						   tile->height, AV_PIX_FMT_BGRA, SWS_BILINEAR, NULL, NULL, NULL);
			if (!rows || !sws) {
				good = false;
			} else {
				uint8_t *d[4] = { rows };
				int s[4] = { tile->width * 4 };
				sws_scale(sws, (const uint8_t *const *)tile->data, tile->linesize, 0, tile->height, d, s);
				for (int r = 0; r < h; r++)
					memcpy(canvas->data[0] + (size_t)(y + r) * (size_t)canvas->linesize[0] + (size_t)x * 4,
					       rows + (size_t)r * (size_t)tile->width * 4, (size_t)w * 4);
			}
		}
		av_frame_unref(tile);
	}
	free(rows);
	sws_freeContext(sws);
	av_frame_free(&tile);
	avcodec_free_context(&dec);
	if (!good)
		goto fail;
	/* the picture is the canvas's window the grid names */
	if (grid->width > 0 && grid->height > 0 && grid->horizontal_offset >= 0 && grid->vertical_offset >= 0 &&
	    grid->horizontal_offset + grid->width <= canvas->width && grid->vertical_offset + grid->height <= canvas->height) {
		canvas->data[0] += (size_t)grid->vertical_offset * (size_t)canvas->linesize[0] + (size_t)grid->horizontal_offset * 4;
		canvas->width = grid->width;
		canvas->height = grid->height;
	}
#if LIBAVFORMAT_VERSION_INT >= AV_VERSION_INT(63, 10, 100)
	*turn = picture_turn(group->coded_side_data, group->nb_coded_side_data);
#elif LIBAVFORMAT_VERSION_INT >= AV_VERSION_INT(61, 9, 100)
	*turn = picture_turn(grid->coded_side_data, grid->nb_coded_side_data);
#else
	/* Older tile-grid headers expose geometry only. */
	*turn = 0;
#endif
	for (unsigned int s = 0; s < fmt->nb_streams; s++)
		av_packet_free(&first[s]);
	free(first);
	return canvas;
fail:
	if (first)
		for (unsigned int s = 0; s < fmt->nb_streams; s++)
			av_packet_free(&first[s]);
	free(first);
	av_frame_free(&canvas);
	return NULL;
}
#endif

static void picture_send(unsigned int seq, int fd, int w, int h, int turn)
{
	char text[96];
	int n = snprintf(text, sizeof(text), "picture %u %d %d %d\n", seq, w, h, turn);
	char cmsgbuf[CMSG_SPACE(sizeof(int))];
	memset(cmsgbuf, 0, sizeof(cmsgbuf));
	struct iovec io = { text, (size_t)n };
	struct msghdr msg = { .msg_iov = &io, .msg_iovlen = 1, .msg_control = cmsgbuf, .msg_controllen = sizeof(cmsgbuf) };
	struct cmsghdr *c = CMSG_FIRSTHDR(&msg);
	c->cmsg_level = SOL_SOCKET;
	c->cmsg_type = SCM_RIGHTS;
	c->cmsg_len = CMSG_LEN(sizeof(int));
	memcpy(CMSG_DATA(c), &fd, sizeof(int));
	for (int tries = 0; tries < 50; tries++) {
		pthread_mutex_lock(&lock);
		ssize_t sent = client >= 0 ? sendmsg(client, &msg, MSG_NOSIGNAL | MSG_DONTWAIT) : -1;
		int error = errno;
		pthread_mutex_unlock(&lock);
		if (sent >= 0 || error != EAGAIN)
			return;
		struct timespec pause = { 0, 20000000L };
		nanosleep(&pause, NULL);
	}
}

static void *picture_thread(void *arg)
{
	struct picture_job job = *(struct picture_job *)arg;
	free(arg);
	char path[64];
	snprintf(path, sizeof(path), "/proc/self/fd/%d", job.fd);
	AVFormatContext *fmt = NULL;
	AVFrame *frame = NULL;
	int turn = 0;
	const char *why = "This picture cannot be shown";
	if (open_input(&fmt, path) < 0) {
		why = "This picture's format is not known";
		goto done;
	}
	if (avformat_find_stream_info(fmt, NULL) < 0)
		goto done;

#if LIBAVFORMAT_VERSION_MAJOR >= 61
	for (unsigned int g = 0; g < fmt->nb_stream_groups && !frame; g++)
		if (fmt->stream_groups[g]->type == AV_STREAM_GROUP_PARAMS_TILE_GRID)
			frame = picture_grid(fmt, fmt->stream_groups[g], &turn);
#endif
	if (!frame) {
		int index = av_find_best_stream(fmt, AVMEDIA_TYPE_VIDEO, -1, -1, NULL, 0);
		if (index < 0)
			goto done;
		const AVCodecParameters *par = fmt->streams[index]->codecpar;
		turn = picture_turn(par->coded_side_data, par->nb_coded_side_data);
		frame = picture_decode(fmt, index, NULL);
		if (frame) {
			const AVFrameSideData *m = av_frame_get_side_data(frame, AV_FRAME_DATA_DISPLAYMATRIX);
			if (m && m->size >= 9 * sizeof(int32_t)) {
				AVPacketSideData side = { .data = m->data, .size = m->size, .type = AV_PKT_DATA_DISPLAYMATRIX };
				turn = picture_turn(&side, 1);
			}
		}
	}
	if (!frame || frame->width <= 0 || frame->height <= 0)
		goto done;
	/* the size that fits what was asked for, never larger than the picture */
	double scale = 1.0;
	if (frame->width > job.w || frame->height > job.h) {
		double sw = (double)job.w / frame->width, sh = (double)job.h / frame->height;
		scale = sw < sh ? sw : sh;
	}
	int w = (int)(frame->width * scale + 0.5), h = (int)(frame->height * scale + 0.5);
	if (w < 1)
		w = 1;
	if (h < 1)
		h = 1;
	size_t bytes = 16 + (size_t)w * (size_t)h * 4;
	int out = memfd_create("a22x-picture", MFD_CLOEXEC);
	uint8_t *map = MAP_FAILED;
	if (out >= 0 && ftruncate(out, (off_t)bytes) == 0)
		map = mmap(NULL, bytes, PROT_READ | PROT_WRITE, MAP_SHARED, out, 0);
	if (map == MAP_FAILED) {
		why = "The picture is too large to show";
		if (out >= 0)
			close(out);
		goto done;
	}
	uint32_t head[4] = { PICTURE_MAGIC, (uint32_t)w, (uint32_t)h, (uint32_t)w * 4 };
	memcpy(map, head, sizeof(head));
	bool converted = picture_convert(frame, map + 16, w, h, w * 4);
	/* transparent parts over the viewer's dark ground */
	for (size_t k = 0; converted && k < (size_t)w * (size_t)h; k++) {
		uint8_t *px = map + 16 + k * 4;
		unsigned int alpha = px[3];
		if (alpha != 255)
			for (int c = 0; c < 3; c++)
				px[c] = (uint8_t)((px[c] * alpha + 0x16 * (255 - alpha)) / 255);
		px[3] = 255;
	}
	munmap(map, bytes);
	if (converted) {
		picture_send(job.seq, out, w, h, turn);
		why = NULL;
	}
	close(out);
done:
	if (why)
		say("picture-error %u %s", job.seq, why);
	av_frame_free(&frame);
	avformat_close_input(&fmt);
	close(job.fd);
	return NULL;
}

/* --- control ----------------------------------------------------------------------------------------- */
static void send_shm(int fd)
{
	char cmsgbuf[CMSG_SPACE(sizeof(int))];
	char text[] = "shm\n";
	struct iovec io = { text, sizeof(text) - 1 };
	struct msghdr msg = { .msg_iov = &io, .msg_iovlen = 1, .msg_control = cmsgbuf, .msg_controllen = sizeof(cmsgbuf) };
	struct cmsghdr *c = CMSG_FIRSTHDR(&msg);
	c->cmsg_level = SOL_SOCKET;
	c->cmsg_type = SCM_RIGHTS;
	c->cmsg_len = CMSG_LEN(sizeof(int));
	memcpy(CMSG_DATA(c), &shm_fd, sizeof(int));
	(void)sendmsg(fd, &msg, MSG_NOSIGNAL);
}

static void command(char *line)
{
	pthread_mutex_lock(&lock);
	if (!strcmp(line, "openfd") || !strcmp(line, "openfd-paused")) {
		if (received_fd >= 0) {
			/* The previous file stays open until this one replaces it: the play thread may still read it. */
			if (playing_fd >= 0)
				close(playing_fd);
			playing_fd = received_fd;
			received_fd = -1;
			snprintf(want_path, sizeof(want_path), "/proc/self/fd/%d", playing_fd);
			want_open = true;
			want_playing = line[6] != '-';
		}

#ifndef MAINLINE_SHELL
	} else if (!strncmp(line, "open ", 5) || !strncmp(line, "open-paused ", 12)) {
		bool paused = line[4] == '-';
		snprintf(want_path, sizeof(want_path), "%s", line + (paused ? 12 : 5));
		want_open = true;
		want_playing = !paused;
#endif
	} else if (!strcmp(line, "play"))
		want_playing = true;
	else if (!strcmp(line, "pause"))
		want_playing = false;
	else if (!strcmp(line, "stop")) {
		want_stop = true;
		want_playing = false;
	} else if (!strncmp(line, "seek ", 5))
		want_seek = strtoll(line + 5, NULL, 10);
	else if (!strncmp(line, "volume ", 7)) {
		int v = atoi(line + 7);
		atomic_store(&volume, v < 0 ? 0 : v > 100 ? 100 : v);
	} else if (!strncmp(line, "output ", 7)) {
		snprintf(want_output, sizeof(want_output), "%s", line + 7);
		atomic_store(&output_changed, true);
	} else if (!strncmp(line, "video ", 6)) {
		int w = 0, h = 0;
		if (sscanf(line + 6, "%d %d", &w, &h) == 2 && w >= 0 && h >= 0 && w <= 2408 && h <= 2408) {
			atomic_store(&video_w, w);
			atomic_store(&video_h, h);
		}
	} else if (!strncmp(line, "picture ", 8)) {
		unsigned int seq = 0;
		int w = 0, h = 0;
		struct picture_job *job = malloc(sizeof(*job));
		pthread_t thread;
		pthread_attr_t attr;
		if (received_fd >= 0 && job && sscanf(line + 8, "%u %d %d", &seq, &w, &h) == 3 && w > 0 && h > 0 &&
		    w <= PICTURE_SIDE && h <= PICTURE_SIDE) {
			*job = (struct picture_job){ received_fd, w, h, seq };
			received_fd = -1;
			pthread_attr_init(&attr);
			pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
			if (pthread_create(&thread, &attr, picture_thread, job)) {
				close(job->fd);
				free(job);
				job = NULL;
				pthread_mutex_unlock(&lock);
				say("picture-error %u %s", seq, "This picture cannot be shown");
				pthread_mutex_lock(&lock);
			}
			pthread_attr_destroy(&attr);
		} else {
			free(job);
		}
	} else if (!strcmp(line, "quit"))
		want_quit = true;
	pthread_cond_broadcast(&wake);
	pthread_mutex_unlock(&lock);
}

int main(int argc, char **argv)
{
	#ifdef MAINLINE_SHELL
	if (argc != 2 || strcmp(argv[1], "--session") || geteuid() == 0) {
		fprintf(stderr, "usage: mainline-shell-player --session (inherited user socket)\n");
		return 2;
	}
#else
	if (argc != 2) {
		fprintf(stderr, "usage: a22x-media SOCKET\n");
		return 2;
	}
	#endif
	signal(SIGPIPE, SIG_IGN);
	av_log_set_level(AV_LOG_ERROR);
	shm_fd = memfd_create("a22x-media-frames", MFD_CLOEXEC);
	if (shm_fd < 0 || ftruncate(shm_fd, SHM_BYTES) < 0 ||
	    (shm = mmap(NULL, SHM_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, shm_fd, 0)) == MAP_FAILED) {
		perror("a22x-media: frames");
		return 1;
	}
#ifndef MAINLINE_SHELL
	int server = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
	struct sockaddr_un addr = { .sun_family = AF_UNIX };
	snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", argv[1]);
	unlink(argv[1]);
	if (server < 0 || bind(server, (struct sockaddr *)&addr, sizeof(addr)) < 0 || listen(server, 1) < 0) {
		perror("a22x-media: socket");
		return 1;
	}
#endif
	pthread_t thread;
	pthread_create(&thread, NULL, player, NULL);
	char buf[LINE_MAX_BYTES];
	size_t have = 0;
	for (;;) {
#ifdef MAINLINE_SHELL
		int fd = STDIN_FILENO;
#else
		int fd = accept4(server, NULL, NULL, SOCK_CLOEXEC);
		if (fd < 0)
			continue;
#endif
		pthread_mutex_lock(&lock);
		if (client >= 0)
			close(client);
		client = fd;
		pthread_mutex_unlock(&lock);
		send_shm(fd);
		have = 0;
		for (;;) {
			char cmsgbuf[CMSG_SPACE(sizeof(int))];
			struct iovec io = { buf + have, sizeof(buf) - 1 - have };
			struct msghdr msg = { .msg_iov = &io, .msg_iovlen = 1, .msg_control = cmsgbuf, .msg_controllen = sizeof(cmsgbuf) };
			ssize_t n = recvmsg(fd, &msg, MSG_CMSG_CLOEXEC);
			if (n <= 0)
				break;
			/* One descriptor at most: the first control message is the only one read (musl's CMSG_NXTHDR
			   trips -Wsign-compare). */
			struct cmsghdr *c = CMSG_FIRSTHDR(&msg);
			if (c && c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS && c->cmsg_len == CMSG_LEN(sizeof(int))) {
				pthread_mutex_lock(&lock);
				if (received_fd >= 0)
					close(received_fd);
				memcpy(&received_fd, CMSG_DATA(c), sizeof(int));
				pthread_mutex_unlock(&lock);
			}
			have += (size_t)n;
			char *start = buf, *end;
			while ((end = memchr(start, '\n', have - (size_t)(start - buf)))) {
				*end = 0;
				command(start);
				start = end + 1;
			}
			have -= (size_t)(start - buf);
			memmove(buf, start, have);
			if (have >= sizeof(buf) - 1)
				have = 0;
			if (want_quit)
				break;
		}
		pthread_mutex_lock(&lock);
		if (client == fd)
			client = -1;
#ifdef MAINLINE_SHELL
		want_quit = true;
		pthread_cond_broadcast(&wake);
#endif
		bool quit = want_quit;
		pthread_mutex_unlock(&lock);
		close(fd);
		if (quit)
			break;
	}
	pthread_join(thread, NULL);
	return 0;
}
