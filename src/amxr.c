/* SPDX-License-Identifier: GPL-2.0 */
/*
 * ABI-compatible replacement for the stock snom /lib/libamxr.so.
 *
 * The stock library is a thin ioctl shim over /dev/amxr (major 213). This
 * implementation keeps the same API and the same opaque port handles, but
 * maintains the port/connection graph in userspace. The actual PCM still
 * flows through /dev/halaudio (or, on 6.18, the ABI-compatible libhalaudio
 * in this repository). Ports whose driver does not exist (the EPT ports) are
 * accepted as inert graph nodes so media_daemon can still initialise.
 */
#define _GNU_SOURCE
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "snom_hal_abi.h"

#define AMXR_MAGIC 0x414d5852
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))

struct amxr_port {
	struct amxr_port *next;
	char name[32];
	int id;
	int handle;
	int rate;
	int channels;
	int frame;
	int refs;
};

struct amxr_conn {
	struct amxr_conn *next;
	struct amxr_port *src;
	struct amxr_port *dst;
	unsigned int desc;
	unsigned int loss;
};

struct amxr_client {
	int magic;
	int fd;
};

static pthread_mutex_t amxr_lock = PTHREAD_MUTEX_INITIALIZER;
#define AMXR_MAX_CLIENTS 16

static struct amxr_port *ports;
static struct amxr_conn *conns;
static struct amxr_client *clients[AMXR_MAX_CLIENTS];
static int next_port_id;
static int next_handle = 1;

static struct amxr_client *get_client(int fd)
{
	int i;

	for (i = 0; i < AMXR_MAX_CLIENTS; i++) {
		struct amxr_client *c = clients[i];

		if (c && c->magic == AMXR_MAGIC && c->fd == fd)
			return c;
	}
	return NULL;
}

static int guess_rate(const char *name)
{
	if (strstr(name, "pcm"))
		return 8000;
	if (strstr(name, "usb"))
		return 48000;
	return 16000;
}

static struct amxr_port *find_port(const char *name)
{
	struct amxr_port *p;

	for (p = ports; p; p = p->next)
		if (!strcmp(p->name, name))
			return p;
	return NULL;
}

static struct amxr_port *find_port_by_handle(int handle)
{
	struct amxr_port *p;

	for (p = ports; p; p = p->next)
		if (p->handle == handle)
			return p;
	return NULL;
}

static struct amxr_port *create_port(const char *name)
{
	struct amxr_port *p = calloc(1, sizeof(*p));

	if (!p)
		return NULL;
	strncpy(p->name, name, sizeof(p->name) - 1);
	p->id = next_port_id++;
	p->handle = next_handle++;
	p->rate = guess_rate(name);
	p->channels = 1;
	p->frame = p->rate / 200;	/* 5 ms */
	p->next = ports;
	ports = p;
	return p;
}

int amxrAllocateClient(void)
{
	struct amxr_client *c;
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
	c->magic = AMXR_MAGIC;
	c->fd = fd;
	pthread_mutex_lock(&amxr_lock);
	for (i = 0; i < AMXR_MAX_CLIENTS; i++) {
		if (!clients[i]) {
			clients[i] = c;
			break;
		}
	}
	pthread_mutex_unlock(&amxr_lock);
	if (i == AMXR_MAX_CLIENTS) {
		close(fd);
		free(c);
		return -1;
	}
	return fd;
}

int amxrFreeClient(int fd)
{
	struct amxr_client *c = get_client(fd);

	if (!c)
		return -1;
	pthread_mutex_lock(&amxr_lock);
	c->magic = 0;
	{
		int i;

		for (i = 0; i < AMXR_MAX_CLIENTS; i++)
			if (clients[i] == c)
				clients[i] = NULL;
	}
	close(c->fd);
	free(c);
	pthread_mutex_unlock(&amxr_lock);
	return 0;
}

int amxrQueryPortByName(int fd, const char *name, int *out)
{
	struct amxr_port *p;

	if (!get_client(fd) || !name || !out)
		return -1;
	pthread_mutex_lock(&amxr_lock);
	p = find_port(name);
	if (!p)
		p = create_port(name);
	pthread_mutex_unlock(&amxr_lock);
	if (!p)
		return -1;
	*out = p->handle;
	return 0;
}

int amxrConnect(int fd, int src, int dst, unsigned int desc)
{
	struct amxr_port *s, *d;
	struct amxr_conn *c;

	if (!get_client(fd))
		return -1;
	pthread_mutex_lock(&amxr_lock);
	s = find_port_by_handle(src);
	d = find_port_by_handle(dst);
	if (!s || !d) {
		pthread_mutex_unlock(&amxr_lock);
		return -1;
	}
	for (c = conns; c; c = c->next) {
		if (c->src == s && c->dst == d && c->desc == desc) {
			pthread_mutex_unlock(&amxr_lock);
			return 0;
		}
	}
	c = calloc(1, sizeof(*c));
	if (!c) {
		pthread_mutex_unlock(&amxr_lock);
		return -1;
	}
	c->src = s;
	c->dst = d;
	c->desc = desc;
	c->loss = 0;
	s->refs++;
	d->refs++;
	c->next = conns;
	conns = c;
	pthread_mutex_unlock(&amxr_lock);
	return 0;
}

int amxrDisconnect(int fd, int src, int dst)
{
	struct amxr_conn **pp;

	if (!get_client(fd))
		return -1;
	pthread_mutex_lock(&amxr_lock);
	for (pp = &conns; *pp; pp = &(*pp)->next) {
		struct amxr_conn *c = *pp;

		if (c->src->handle == src && c->dst->handle == dst) {
			*pp = c->next;
			c->src->refs--;
			c->dst->refs--;
			free(c);
			pthread_mutex_unlock(&amxr_lock);
			return 0;
		}
	}
	pthread_mutex_unlock(&amxr_lock);
	return -1;
}

int amxrSetCnxLoss(int fd, int src, int dst, unsigned int desc, unsigned int loss)
{
	struct amxr_conn *c;

	if (!get_client(fd) || loss >= 64)
		return -1;
	pthread_mutex_lock(&amxr_lock);
	for (c = conns; c; c = c->next) {
		if (c->src->handle == src &&
		    c->dst->handle == dst && c->desc == desc) {
			c->loss = loss;
			pthread_mutex_unlock(&amxr_lock);
			return 0;
		}
	}
	pthread_mutex_unlock(&amxr_lock);
	return -1;
}

int amxrGetCnxLoss(int fd, int src, int dst, unsigned int desc, unsigned int *loss)
{
	struct amxr_conn *c;

	if (!get_client(fd) || !loss)
		return -1;
	pthread_mutex_lock(&amxr_lock);
	for (c = conns; c; c = c->next) {
		if (c->src->handle == src &&
		    c->dst->handle == dst && c->desc == desc) {
			*loss = c->loss;
			pthread_mutex_unlock(&amxr_lock);
			return 0;
		}
	}
	pthread_mutex_unlock(&amxr_lock);
	return -1;
}

int amxrGetPortInfo(int fd, int port, void *info)
{
	struct amxr_port *p;

	if (!get_client(fd) || !info)
		return -1;
	pthread_mutex_lock(&amxr_lock);
	p = find_port_by_handle(port);
	if (p) {
		memset(info, 0, AMXR_PORT_INFO_SIZE);
		strncpy(info, p->name, 31);
		((int *)info)[8] = p->id;
		((int *)info)[9] = p->rate;
		((int *)info)[10] = p->channels;
		((int *)info)[11] = p->frame;
	}
	pthread_mutex_unlock(&amxr_lock);
	return p ? 0 : -1;
}

int amxrGetInfo(int fd, void *info)
{
	int nports = 0, nconns = 0;
	struct amxr_port *p;
	struct amxr_conn *c;

	if (!get_client(fd) || !info)
		return -1;
	pthread_mutex_lock(&amxr_lock);
	for (p = ports; p; p = p->next)
		nports++;
	for (c = conns; c; c = c->next)
		nconns++;
	memset(info, 0, AMXR_INFO_SIZE);
	((int *)info)[0] = nports;
	((int *)info)[1] = nconns;
	pthread_mutex_unlock(&amxr_lock);
	return 0;
}

static int cnx_list(int fd, int port, int by_src, void *buf, int len)
{
	struct amxr_conn *c;
	int n = 0;

	if (!get_client(fd) || !buf || len < 4)
		return -1;
	pthread_mutex_lock(&amxr_lock);
	for (c = conns; c && n * 4 + 4 <= len; c = c->next) {
		struct amxr_port *match = by_src ? c->src : c->dst;
		struct amxr_port *other = by_src ? c->dst : c->src;

		if (match->handle == port) {
			((int *)buf)[n++] = other->handle;
		}
	}
	pthread_mutex_unlock(&amxr_lock);
	return n;
}

int amxrGetCnxListBySrc(int fd, int src, void *buf, int len)
{
	return cnx_list(fd, src, 1, buf, len);
}

int amxrGetCnxListByDst(int fd, int dst, void *buf, int len)
{
	return cnx_list(fd, dst, 0, buf, len);
}
