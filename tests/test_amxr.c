/* SPDX-License-Identifier: GPL-2.0 */
#include <assert.h>
#include <stdio.h>
#include <string.h>

#include "snom_hal_abi.h"

int main(void)
{
	int client, apm0, apm1, ept, info[3], port[16];
	unsigned int loss;
	char name[32];

	client = amxrAllocateClient();
	assert(client > 0);

	assert(amxrQueryPortByName(client, "halaudio.apm0", &apm0) == 0);
	assert(amxrQueryPortByName(client, "halaudio.apm1", &apm1) == 0);
	assert(amxrQueryPortByName(client, "ept.bind0", &ept) == 0);
	assert(apm0 && apm1 && ept && apm0 != apm1);

	assert(amxrConnect(client, apm0, ept, 0x1010) == 0);
	assert(amxrConnect(client, apm1, ept, 0x1010) == 0);
	assert(amxrGetInfo(client, info) == 0);
	assert(info[0] == 3);
	assert(info[1] == 2);

	assert(amxrGetPortInfo(client, apm0, port) == 0);
	strncpy(name, (char *)port, sizeof(name) - 1);
	assert(!strcmp(name, "halaudio.apm0"));

	assert(amxrGetCnxListBySrc(client, apm0, port, sizeof(port)) == 1);
	assert(port[0] == ept);

	assert(amxrSetCnxLoss(client, apm0, ept, 0x1010, 6) == 0);
	assert(amxrGetCnxLoss(client, apm0, ept, 0x1010, &loss) == 0);
	assert(loss == 6);

	assert(amxrDisconnect(client, apm0, ept) == 0);
	assert(amxrGetInfo(client, info) == 0 && info[1] == 1);
	assert(amxrFreeClient(client) == 0);

	puts("amxr ABI tests passed");
	return 0;
}
