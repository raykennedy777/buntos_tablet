// SPDX-License-Identifier: GPL-3.0-or-later
/* Link only the policy and wire-format helpers, without Android. */
#include <assert.h>
#include "kmd.c"

int main(void)
{
	struct policy p = {0};
	const struct param id = { TAG_USER_SECURE_ID, V_LONG, 23 };
	const struct param type = { TAG_USER_AUTH_TYPE, V_AUTH_TYPE, FINGERPRINT };
	const struct param password = { TAG_USER_AUTH_TYPE, V_AUTH_TYPE, 1 };
	const struct param timeout = { TAG_AUTH_TIMEOUT, V_INT, 0 };
	const struct param ten = { TAG_AUTH_TIMEOUT, V_INT, 10 };
	const struct param none = { TAG_NO_AUTH_REQUIRED, V_BOOL, 1 };
	int8_t raw[2];
	const char *s = " 00ff 11";

	assert(check(&p, &id, 0, 23));
	assert(check(&p, &id, IN_THE_TEE, 17));
	assert(check(&p, &type, 0, 23));
	assert(check(&p, &password, IN_THE_TEE, 23));
	assert(!p.id && !p.type);
	assert(!check(&p, &id, IN_THE_TEE, 23));
	assert(!check(&p, &type, IN_THE_TEE, 23));
	assert(p.id && p.type);
	assert(check(&p, &id, IN_THE_TEE, 23));
	assert(check(&p, &type, IN_THE_TEE, 23));
	assert(check(&p, &timeout, IN_THE_TEE, 23));
	assert(check(&p, &none, 0, 23));
	p = (struct policy){ .window = 10 };		/* a key with a window: exactly the one asked for, one time */
	assert(check(&p, &timeout, IN_THE_TEE, 23));
	assert(check(&p, &ten, 0, 23) && !p.timed);
	assert(!check(&p, &ten, IN_THE_TEE, 23) && p.timed);
	assert(check(&p, &ten, IN_THE_TEE, 23));
	p = (struct policy){0};
	assert(check(&p, &ten, IN_THE_TEE, 23) && !p.timed);
	assert(unhex(&s, raw, 2) == 2 && !raw[0] && raw[1] == -1);
	assert(unhex(&s, raw, 2) == 1 && raw[0] == 17 && !*s);
	s = "0";
	assert(unhex(&s, raw, 2) < 0);
	s = "000102";
	assert(unhex(&s, raw, 2) < 0);
	return 0;
}
