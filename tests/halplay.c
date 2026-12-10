/* SPDX-License-Identifier: GPL-2.0 */
#include <math.h>
#include <stdio.h>
#include <unistd.h>

#include "snom_hal_abi.h"

int main(void)
{
	static short buf[1600];
	int fd, hz, i, n;

	fd = halAudioAllocateClient();
	if (fd < 0) {
		perror("AllocateClient");
		return 1;
	}
	if (halAudioSetFreq(fd, 1, 16000)) {
		perror("SetFreq");
		return 2;
	}
	if (halAudioSetPower(fd, 2)) {
		perror("SetPower");
		return 3;
	}
	for (i = 0; i < (int)(sizeof(buf) / sizeof(buf[0])); i++)
		buf[i] = (short)(12000.0 * sin(2.0 * 3.14159265358979 * 440.0 * i / 16000.0));
	n = halAudioWrite(fd, 1, HAL_FMT_S16LE, buf, sizeof(buf));
	printf("halAudioWrite rc=%d (wanted %zu)\n", n, sizeof(buf));
	halAudioFreeClient(fd);
	return n == (int)sizeof(buf) ? 0 : 4;
}
