/* SPDX-License-Identifier: GPL-2.0 */
/*
 * ABI-compatible replacement for the stock snom /lib/libhalaudio.so.
 *
 * The stock library is a thin ioctl shim over /dev/halaudio (major 233).
 * This implementation exposes the same symbols and the same semantics but
 * talks to the standard ALSA PCM device registered by the 6.18 snom-audio
 * driver instead. That makes it usable on a kernel which has no vendor
 * char device, and it keeps media_daemon / other stock binaries working
 * without recompilation.
 *
 * The ALSA PCM is opened with raw ioctls (sound/asound.h) so the library
 * does not depend on libasound at build or run time.
 */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

#include <sound/asound.h>

#include "snom_hal_abi.h"

#define HAL_MAGIC 0x48414c31
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

struct hal_client {
	int magic;
	int fd;
	int rate;
	int power;
	int superuser;
	int gain_q16[4];
	int cid_owner[4];
};

#define HAL_MAX_CLIENTS 16

static pthread_mutex_t hal_lock = PTHREAD_MUTEX_INITIALIZER;
static struct hal_client *hal_clients[HAL_MAX_CLIENTS];
static int play_fd = -1;
static int cap_fd = -1;
static int pcm_rate = 16000;

/* ------------------------------------------------------------------ PCM */

#define HS_MASK(p, idx) \
	((p).masks[(idx) - SNDRV_PCM_HW_PARAM_FIRST_MASK])
#define HS_INTERVAL(p, idx) \
	((p).intervals[(idx) - SNDRV_PCM_HW_PARAM_FIRST_INTERVAL])

static void mask_set(struct snd_mask *m, unsigned int v)
{
	m->bits[v / 32] |= 1u << (v % 32);
}

static void params_any(struct snd_pcm_hw_params *p)
{
	unsigned int i;

	memset(p, 0, sizeof(*p));
	for (i = 0; i < ARRAY_SIZE(p->masks); i++)
		memset(&p->masks[i], 0xff, sizeof(p->masks[i]));
	for (i = 0; i < ARRAY_SIZE(p->intervals); i++) {
		p->intervals[i].min = 0;
		p->intervals[i].max = ~0u;
	}
}

static void params_fixed(struct snd_pcm_hw_params *p, unsigned int rate,
			unsigned int channels)
{
	memset(&HS_MASK(*p, SNDRV_PCM_HW_PARAM_ACCESS), 0,
	       sizeof(HS_MASK(*p, SNDRV_PCM_HW_PARAM_ACCESS)));
	mask_set(&HS_MASK(*p, SNDRV_PCM_HW_PARAM_ACCESS),
		 SNDRV_PCM_ACCESS_RW_INTERLEAVED);

	memset(&HS_MASK(*p, SNDRV_PCM_HW_PARAM_FORMAT), 0,
	       sizeof(HS_MASK(*p, SNDRV_PCM_HW_PARAM_FORMAT)));
	mask_set(&HS_MASK(*p, SNDRV_PCM_HW_PARAM_FORMAT),
		 SNDRV_PCM_FORMAT_S16_LE);

	memset(&HS_MASK(*p, SNDRV_PCM_HW_PARAM_SUBFORMAT), 0,
	       sizeof(HS_MASK(*p, SNDRV_PCM_HW_PARAM_SUBFORMAT)));
	mask_set(&HS_MASK(*p, SNDRV_PCM_HW_PARAM_SUBFORMAT),
		 SNDRV_PCM_SUBFORMAT_STD);

	HS_INTERVAL(*p, SNDRV_PCM_HW_PARAM_RATE).min = rate;
	HS_INTERVAL(*p, SNDRV_PCM_HW_PARAM_RATE).max = rate;
	HS_INTERVAL(*p, SNDRV_PCM_HW_PARAM_RATE).integer = 1;
	HS_INTERVAL(*p, SNDRV_PCM_HW_PARAM_RATE).empty = 0;

	HS_INTERVAL(*p, SNDRV_PCM_HW_PARAM_CHANNELS).min = channels;
	HS_INTERVAL(*p, SNDRV_PCM_HW_PARAM_CHANNELS).max = channels;
	HS_INTERVAL(*p, SNDRV_PCM_HW_PARAM_CHANNELS).integer = 1;
	HS_INTERVAL(*p, SNDRV_PCM_HW_PARAM_CHANNELS).empty = 0;

	HS_INTERVAL(*p, SNDRV_PCM_HW_PARAM_PERIOD_TIME).min = 5000;
	HS_INTERVAL(*p, SNDRV_PCM_HW_PARAM_PERIOD_TIME).max = 50000;
	HS_INTERVAL(*p, SNDRV_PCM_HW_PARAM_PERIOD_TIME).integer = 1;
	HS_INTERVAL(*p, SNDRV_PCM_HW_PARAM_PERIOD_TIME).empty = 0;

	HS_INTERVAL(*p, SNDRV_PCM_HW_PARAM_BUFFER_TIME).min = 20000;
	HS_INTERVAL(*p, SNDRV_PCM_HW_PARAM_BUFFER_TIME).max = 500000;
	HS_INTERVAL(*p, SNDRV_PCM_HW_PARAM_BUFFER_TIME).integer = 1;
	HS_INTERVAL(*p, SNDRV_PCM_HW_PARAM_BUFFER_TIME).empty = 0;
}

static int hal_pcm_config(int fd, unsigned int rate, unsigned int channels)
{
	struct snd_pcm_hw_params p;
	struct snd_pcm_sw_params sw;
	int ret;

	params_any(&p);
	ret = ioctl(fd, SNDRV_PCM_IOCTL_HW_REFINE, &p);
	if (ret < 0)
		return -1;
	params_fixed(&p, rate, channels);

	ret = ioctl(fd, SNDRV_PCM_IOCTL_HW_PARAMS, &p);
	if (ret < 0)
		return -1;

	memset(&sw, 0, sizeof(sw));
	sw.tstamp_mode = SNDRV_PCM_TSTAMP_NONE;
	sw.avail_min = 1;
	sw.start_threshold = 1;
	sw.stop_threshold = ~0u;
	sw.boundary = ~0u;
	ioctl(fd, SNDRV_PCM_IOCTL_SW_PARAMS, &sw);

	ioctl(fd, SNDRV_PCM_IOCTL_PREPARE, 0);
	ioctl(fd, SNDRV_PCM_IOCTL_START, 0);
	return 0;
}

static int contains_ci(const char *haystack, const char *needle)
{
	while (*haystack) {
		const char *h = haystack;
		const char *n = needle;

		while (*h && *n) {
			char c = *h;

			if (c >= 'A' && c <= 'Z')
				c += 'a' - 'A';
			if (c != *n)
				break;
			h++;
			n++;
		}
		if (!*n)
			return 1;
		haystack++;
	}
	return 0;
}

/*
 * On the D375/D385/D785 the APM codec is the first card, but do not depend on
 * that: look the card up by name.  Other phones (for example the D815) expose
 * a plain ALSA card, which the index fallback below still finds.
 */
static int find_snom_card(void)
{
	char line[256];
	FILE *f;
	int idx = -1;

	f = fopen("/proc/asound/cards", "r");
	if (!f)
		return -1;
	while (fgets(line, sizeof(line), f)) {
		const char *p = line;

		if (!contains_ci(line, "snom"))
			continue;
		while (*p == ' ' || *p == '\t')
			p++;
		if (*p < '0' || *p > '9')
			continue;
		idx = 0;
		while (*p >= '0' && *p <= '9')
			idx = idx * 10 + (*p++ - '0');
		break;
	}
	fclose(f);
	return idx;
}

struct pcm_cfg {
	unsigned int rate;
	unsigned int channels;
};

/* Ordered fallbacks for phones whose ALSA card has no 16 kHz mono PCM. */
static const struct pcm_cfg pcm_fallbacks[] = {
	{ 16000, 1 }, { 16000, 2 },
	{ 8000, 1 },  { 8000, 2 },
	{ 48000, 2 }, { 48000, 1 },
	{ 44100, 2 }, { 32000, 2 },
};

static int open_pcm(int capture)
{
	struct pcm_cfg cfg[ARRAY_SIZE(pcm_fallbacks) + 2];
	int order[9];
	char path[64];
	int ncfg = 0, ncard = 0;
	int snom = find_snom_card();
	unsigned int i;
	int c, k;

	cfg[ncfg].rate = (unsigned int)pcm_rate;
	cfg[ncfg++].channels = 1;
	cfg[ncfg].rate = (unsigned int)pcm_rate;
	cfg[ncfg++].channels = 2;
	for (i = 0; i < ARRAY_SIZE(pcm_fallbacks); i++) {
		if (pcm_fallbacks[i].rate == (unsigned int)pcm_rate)
			continue;
		cfg[ncfg++] = pcm_fallbacks[i];
	}

	if (snom >= 0)
		order[ncard++] = snom;
	for (c = 0; c < 8 && ncard < (int)ARRAY_SIZE(order); c++)
		if (c != snom)
			order[ncard++] = c;

	for (c = 0; c < ncard; c++) {
		snprintf(path, sizeof(path), "/dev/snd/pcmC%dD0%c",
			 order[c], capture ? 'c' : 'p');
		for (k = 0; k < ncfg; k++) {
			int fd = open(path, O_RDWR | O_CLOEXEC);

			if (fd < 0)
				break;
			if (hal_pcm_config(fd, cfg[k].rate, cfg[k].channels) == 0)
				return fd;
			close(fd);
		}
	}
	return -1;
}

static int ensure_playback(void)
{
	if (play_fd >= 0)
		return 0;
	play_fd = open_pcm(0);
	return play_fd >= 0 ? 0 : -1;
}

static int ensure_capture(void)
{
	if (cap_fd >= 0)
		return 0;
	cap_fd = open_pcm(1);
	return cap_fd >= 0 ? 0 : -1;
}

static void close_pcm(void)
{
	if (play_fd >= 0) {
		ioctl(play_fd, SNDRV_PCM_IOCTL_DROP, 0);
		close(play_fd);
		play_fd = -1;
	}
	if (cap_fd >= 0) {
		ioctl(cap_fd, SNDRV_PCM_IOCTL_DROP, 0);
		close(cap_fd);
		cap_fd = -1;
	}
}

static ssize_t pcm_write_all(int fd, const void *buf, size_t len)
{
	const uint8_t *p = buf;
	size_t done = 0;

	while (done < len) {
		ssize_t n = write(fd, p + done, len - done);

		if (n < 0) {
			if (errno == EPIPE) {
				ioctl(fd, SNDRV_PCM_IOCTL_PREPARE, 0);
				ioctl(fd, SNDRV_PCM_IOCTL_START, 0);
				continue;
			}
			return done ? (ssize_t)done : -1;
		}
		done += n;
	}
	return (ssize_t)done;
}

/* ------------------------------------------------------------------ helpers */

static struct hal_client *get_client(int fd)
{
	int i;

	for (i = 0; i < HAL_MAX_CLIENTS; i++) {
		struct hal_client *c = hal_clients[i];

		if (c && c->magic == HAL_MAGIC && c->fd == fd)
			return c;
	}
	return NULL;
}

static int gain_apply(struct hal_client *c, int cid, int16_t *s, size_t n)
{
	int g = c->gain_q16[cid] ? c->gain_q16[cid] : 65536;
	size_t i;

	for (i = 0; i < n; i++)
		s[i] = (int16_t)(((int32_t)s[i] * g) >> 16);
	return 0;
}

static uint16_t swap16(uint16_t v)
{
	return (uint16_t)((v << 8) | (v >> 8));
}

/* ------------------------------------------------------------------ ABI */

int halAudioAllocateClient(void)
{
	struct hal_client *c;
	int i;

	int fd;

	c = calloc(1, sizeof(*c));
	if (!c)
		return -1;
	fd = open("/dev/null", O_RDWR | O_CLOEXEC);
	if (fd < 0) {
		free(c);
		return -1;
	}
	c->magic = HAL_MAGIC;
	c->fd = fd;
	c->rate = pcm_rate;
	c->power = 2;
	c->gain_q16[0] = c->gain_q16[1] = c->gain_q16[2] = 65536;

	pthread_mutex_lock(&hal_lock);
	for (i = 0; i < HAL_MAX_CLIENTS; i++) {
		if (!hal_clients[i]) {
			hal_clients[i] = c;
			break;
		}
	}
	pthread_mutex_unlock(&hal_lock);
	if (i == HAL_MAX_CLIENTS) {
		close(fd);
		free(c);
		return -1;
	}
	return fd;
}

int halAudioFreeClient(int fd)
{
	struct hal_client *c = get_client(fd);

	pthread_mutex_lock(&hal_lock);
	if (c) {
		int i;

		c->magic = 0;
		for (i = 0; i < HAL_MAX_CLIENTS; i++)
			if (hal_clients[i] == c)
				hal_clients[i] = NULL;
		close(c->fd);
		free(c);
	}
	close_pcm();
	pthread_mutex_unlock(&hal_lock);
	return 0;
}

int halAudioSetSuperUser(int fd, int on)
{
	struct hal_client *c = get_client(fd);

	if (!c)
		return -1;
	c->superuser = !!on;
	return 0;
}

int halAudioSetPower(int fd, int level)
{
	struct hal_client *c = get_client(fd);

	if (!c)
		return -1;
	c->power = level;
	if (level == 0)
		close_pcm();
	else
		ensure_playback();
	return 0;
}

int halAudioGetPower(int fd, int *level)
{
	struct hal_client *c = get_client(fd);

	if (!c || !level)
		return -1;
	*level = c->power;
	return 0;
}

int halAudioLockCodec(int fd, int cid)
{
	struct hal_client *c = get_client(fd);

	if (!c || cid < 0 || cid > 3)
		return -1;
	c->cid_owner[cid] = fd;
	return 0;
}

int halAudioUnlockCodec(int fd, int cid)
{
	struct hal_client *c = get_client(fd);

	if (!c || cid < 0 || cid > 3)
		return -1;
	if (c->cid_owner[cid] == fd)
		c->cid_owner[cid] = 0;
	return 0;
}

int halAudioSetFreq(int fd, int cid, int hz)
{
	struct hal_client *c = get_client(fd);

	if (!c || hz <= 0)
		return -1;
	(void)cid;
	pthread_mutex_lock(&hal_lock);
	close_pcm();
	pcm_rate = hz;
	c->rate = hz;
	pthread_mutex_unlock(&hal_lock);
	return 0;
}

int halAudioGetFreq(int fd, int cid, int *hz)
{
	struct hal_client *c = get_client(fd);

	if (!c || !hz)
		return -1;
	(void)cid;
	*hz = c->rate;
	return 0;
}

int halAudioSetGain(int fd, int cid, const void *info)
{
	struct hal_client *c = get_client(fd);

	if (!c || cid < 0 || cid > 3 || !info)
		return -1;
	/* The stock gain block starts with the gain value. */
	memcpy(&c->gain_q16[cid], info, sizeof(int));
	if (c->gain_q16[cid] <= 0 || c->gain_q16[cid] > 4 * 65536)
		c->gain_q16[cid] = 65536;
	return 0;
}

int halAudioAlterGain(int fd, int cid, const void *info)
{
	return halAudioSetGain(fd, cid, info);
}

int halAudioGetGainInfo(int fd, int cid, void *info)
{
	struct hal_client *c = get_client(fd);

	if (!c || cid < 0 || cid > 3 || !info)
		return -1;
	memset(info, 0, HAL_GAIN_INFO_SIZE);
	memcpy(info, &c->gain_q16[cid], sizeof(int));
	return 0;
}

int halAudioSetEquParms(int fd, int cid, int ch, const void *parms)
{
	(void)fd; (void)cid; (void)ch; (void)parms;
	return 0;
}

int halAudioGetEquParms(int fd, int cid, int ch, void *parms)
{
	(void)fd; (void)cid; (void)ch;
	if (parms)
		memset(parms, 0, HAL_EQU_SIZE);
	return 0;
}

int halAudioEnableInterface(int fd, int iface, int enable)
{
	(void)fd; (void)iface;
	if (enable)
		return ensure_playback();
	close_pcm();
	return 0;
}

int halAudioGetHardwareInfo(int fd, void *info)
{
	(void)fd;
	if (!info)
		return -1;
	memset(info, 0, HAL_HARDWARE_INFO_SIZE);
	((int *)info)[0] = 4;	/* codecs */
	((int *)info)[1] = 3;	/* interfaces */
	return 0;
}

int halAudioGetInterfaceInfo(int fd, int iface, void *info)
{
	static const char *names[] = { "APM", "PCM", "USB" };
	(void)fd;
	if (!info || iface < 0 || iface > 2)
		return -1;
	memset(info, 0, HAL_INTERFACE_INFO_SIZE);
	strncpy(info, names[iface], 31);
	((int *)info)[8] = iface;
	((int *)info)[9] = iface == 0 ? 2 : 1;
	((int *)info)[10] = 5000;
	return 0;
}

int halAudioGetCodecInfo(int fd, int cid, void *info)
{
	static const char *names[] = { "APM CH0", "APM CH1", "PCM CH0", "USB" };
	(void)fd;
	if (!info || cid < 0 || cid > 3)
		return -1;
	memset(info, 0, HAL_CODEC_INFO_SIZE);
	strncpy(info, names[cid], 31);
	((int *)info)[8] = cid;
	((int *)info)[9] = cid < 2 ? 0 : cid == 2 ? 1 : 2;
	((int *)info)[10] = 1;
	((int *)info)[11] = cid == 2 ? 8000 : 16000;
	return 0;
}

static int name_match(const char *a, const char *b)
{
	while (*a && *b) {
		char ca = *a++, cb = *b++;

		if (ca >= 'a' && ca <= 'z')
			ca -= 32;
		if (cb >= 'a' && cb <= 'z')
			cb -= 32;
		if (ca != cb)
			return 0;
	}
	return *a == *b;
}

int halAudioQueryCodecByName(int fd, const char *name, int *out)
{
	static const char *names[] = { "APM CH0", "APM CH1", "PCM CH0", "USB" };
	int i;
	(void)fd;

	if (!name || !out)
		return -1;
	for (i = 0; i < 4; i++) {
		if (name_match(name, names[i]) ||
		    (i < 2 && name_match(name, i ? "apm1" : "apm0")) ||
		    (i == 2 && name_match(name, "pcm0"))) {
			*out = i;
			return 0;
		}
	}
	return -1;
}

int halAudioQueryInterfaceByName(int fd, const char *name, int *out)
{
	if (!name || !out)
		return -1;
	(void)fd;
	if (name_match(name, "APM"))
		*out = 0;
	else if (name_match(name, "PCM"))
		*out = 1;
	else if (name_match(name, "USB"))
		*out = 2;
	else
		return -1;
	return 0;
}

int halAudioRead(int fd, int cid, int fmt, void *buf, int len)
{
	struct hal_client *c = get_client(fd);
	int16_t *tmp;
	ssize_t n;
	int i;

	if (!c || !buf || len <= 0 || cid < 0 || cid > 3)
		return -1;
	if (ensure_capture() < 0)
		return -1;

	tmp = malloc(len);
	if (!tmp)
		return -1;
	n = read(cap_fd, tmp, len);
	if (n > 0) {
		if (fmt == HAL_FMT_S16BE) {
			for (i = 0; i < n / 2; i++)
				((uint16_t *)tmp)[i] = swap16(((uint16_t *)tmp)[i]);
		}
		memcpy(buf, tmp, n);
	}
	free(tmp);
	return (int)n;
}

int halAudioWrite(int fd, int cid, int fmt, const void *buf, int len)
{
	struct hal_client *c = get_client(fd);
	const int16_t *src = buf;
	int16_t *tmp;
	size_t samples, i;
	int ret;

	if (!c || !buf || len <= 0 || cid < 0 || cid > 3)
		return -1;
	if (ensure_playback() < 0)
		return -1;

	if (fmt == HAL_FMT_S16LE && c->gain_q16[cid] == 65536)
		return (int)pcm_write_all(play_fd, buf, len);

	samples = len / 2;
	tmp = malloc(samples * 2);
	if (!tmp)
		return -1;
	for (i = 0; i < samples; i++) {
		int16_t v = src[i];

		if (fmt != HAL_FMT_S16LE)
			v = (int16_t)swap16((uint16_t)v);
		tmp[i] = v;
	}
	gain_apply(c, cid, tmp, samples);
	ret = (int)pcm_write_all(play_fd, tmp, samples * 2);
	free(tmp);
	return ret;
}
