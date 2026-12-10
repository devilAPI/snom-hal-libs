/* SPDX-License-Identifier: GPL-2.0 */
/*
 * ABI definitions for the snom D375 "HAL audio" and "amxr" libraries.
 *
 * These are the ioctl numbers and structure sizes recovered from the stock
 * libhalaudio.so / libamxr.so and the 2.6.27 kernel (see
 * docs/re/audio-halaudio.md and docs/re/audio-amxr.md in the firmware repo).
 *
 * The ABI-compatible libraries in this repository do not use these ioctls;
 * they implement the same API over ALSA. The constants are kept for
 * documentation and for tests that compare against the stock headers.
 */
#ifndef SNOM_HAL_ABI_H
#define SNOM_HAL_ABI_H

#include <stdint.h>

#define HAL_IOCTL_LOCK_CODEC        0x00004130
#define HAL_IOCTL_UNLOCK_CODEC      0x00004131
#define HAL_IOCTL_GET_GAIN_INFO     0x80084132
#define HAL_IOCTL_SET_GAIN          0x80084133
#define HAL_IOCTL_ALTER_GAIN        0x80084134
#define HAL_IOCTL_SET_POWER         0x00004135
#define HAL_IOCTL_GET_POWER         0x00004136
#define HAL_IOCTL_READ              0x80084137
#define HAL_IOCTL_WRITE             0x80084138
#define HAL_IOCTL_SET_SUPERUSER     0x00004139
#define HAL_IOCTL_SET_FREQ          0x8008413a
#define HAL_IOCTL_GET_FREQ          0x8008413b
#define HAL_IOCTL_SET_EQU           0x800c413c
#define HAL_IOCTL_GET_EQU           0x800c413d
#define HAL_IOCTL_GET_HARDWARE_INFO 0x0000413e
#define HAL_IOCTL_GET_INTERFACE_INFO 0x8008413f
#define HAL_IOCTL_GET_CODEC_INFO    0x80084140
#define HAL_IOCTL_ENABLE_INTERFACE  0x80084141
#define HAL_IOCTL_QUERY_INTERFACE   0x80244142
#define HAL_IOCTL_QUERY_CODEC       0x80244143

#define AMXR_IOCTL_QUERY_PORT       0x80244d30
#define AMXR_IOCTL_GET_PORT_INFO    0x80084d31
#define AMXR_IOCTL_GET_INFO         0x00004d32
#define AMXR_IOCTL_SET_CNX_LOSS     0x80104d33
#define AMXR_IOCTL_GET_CNX_LOSS     0x80104d34
#define AMXR_IOCTL_CONNECT          0x800c4d35
#define AMXR_IOCTL_DISCONNECT       0x80084d36
#define AMXR_IOCTL_CNX_BY_SRC       0x800c4d37
#define AMXR_IOCTL_CNX_BY_DST       0x800c4d38

/* Sizes copied by the stock kernel ioctl layer. */
#define HAL_HARDWARE_INFO_SIZE      0x0c
#define HAL_INTERFACE_INFO_SIZE     0x30
#define HAL_CODEC_INFO_SIZE         0x7c
#define HAL_GAIN_INFO_SIZE          0x214
#define HAL_EQU_SIZE                0x208
#define AMXR_PORT_INFO_SIZE         0x40
#define AMXR_INFO_SIZE              0x0c
#define AMXR_CNX_LOSS_SIZE          0x10

/* Usage formats for halAudioRead/Write. */
#define HAL_FMT_S16BE   0
#define HAL_FMT_S16LE   1
#define HAL_FMT_ULAW    2
#define HAL_FMT_ALAW    3


/* ABI-compatible entry points implemented by this repository. */
int halAudioAllocateClient(void);
int halAudioFreeClient(int fd);
int halAudioSetSuperUser(int fd, int on);
int halAudioSetPower(int fd, int level);
int halAudioGetPower(int fd, int *level);
int halAudioLockCodec(int fd, int cid);
int halAudioUnlockCodec(int fd, int cid);
int halAudioSetFreq(int fd, int cid, int hz);
int halAudioGetFreq(int fd, int cid, int *hz);
int halAudioSetGain(int fd, int cid, const void *info);
int halAudioAlterGain(int fd, int cid, const void *info);
int halAudioGetGainInfo(int fd, int cid, void *info);
int halAudioSetEquParms(int fd, int cid, int ch, const void *parms);
int halAudioGetEquParms(int fd, int cid, int ch, void *parms);
int halAudioEnableInterface(int fd, int iface, int enable);
int halAudioGetHardwareInfo(int fd, void *info);
int halAudioGetInterfaceInfo(int fd, int iface, void *info);
int halAudioGetCodecInfo(int fd, int cid, void *info);
int halAudioQueryCodecByName(int fd, const char *name, int *out);
int halAudioQueryInterfaceByName(int fd, const char *name, int *out);
int halAudioRead(int fd, int cid, int fmt, void *buf, int len);
int halAudioWrite(int fd, int cid, int fmt, const void *buf, int len);

int amxrAllocateClient(void);
int amxrFreeClient(int fd);
int amxrQueryPortByName(int fd, const char *name, int *out);
int amxrConnect(int fd, int src, int dst, unsigned int desc);
int amxrDisconnect(int fd, int src, int dst);
int amxrSetCnxLoss(int fd, int src, int dst, unsigned int desc, unsigned int loss);
int amxrGetCnxLoss(int fd, int src, int dst, unsigned int desc, unsigned int *loss);
int amxrGetPortInfo(int fd, int port, void *info);
int amxrGetInfo(int fd, void *info);
int amxrGetCnxListBySrc(int fd, int src, void *buf, int len);
int amxrGetCnxListByDst(int fd, int dst, void *buf, int len);

#endif
