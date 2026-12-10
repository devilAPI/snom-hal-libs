/* SPDX-License-Identifier: GPL-2.0 */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "snom_hal_abi.h"

int main(void)
{
	int client, i, rate;
	const char *names[] = { "APM CH0", "APM CH1", "PCM CH0", "USB" };

	assert(HAL_IOCTL_QUERY_CODEC == 0x80244143);
	assert(HAL_IOCTL_QUERY_INTERFACE == 0x80244142);
	assert(AMXR_IOCTL_CONNECT == 0x800c4d35);
	assert(AMXR_IOCTL_DISCONNECT == 0x80084d36);

	client = halAudioAllocateClient();
	assert(client > 0);

	for (i = 0; i < 4; i++) {
		int cid = -1;

		assert(halAudioQueryCodecByName(client, names[i], &cid) == 0);
		assert(cid == i);
	}

	assert(halAudioQueryInterfaceByName(client, "APM", &i) == 0 && i == 0);
	assert(halAudioQueryInterfaceByName(client, "PCM", &i) == 0 && i == 1);

	assert(halAudioGetFreq(client, 0, &rate) == 0 && rate == 16000);
	assert(halAudioSetFreq(client, 0, 8000) == 0);
	assert(halAudioGetFreq(client, 0, &rate) == 0 && rate == 8000);

	assert(halAudioSetPower(client, 2) == 0);
	assert(halAudioGetPower(client, &i) == 0 && i == 2);
	assert(halAudioSetSuperUser(client, 1) == 0);
	assert(halAudioFreeClient(client) == 0);

	puts("halaudio ABI tests passed");
	return 0;
}
