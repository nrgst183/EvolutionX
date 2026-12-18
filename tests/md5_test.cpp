#include "common/Md5.h"
#include <stdio.h>
#include <string.h>
static int g_failures;

static void hex(const char *s, const char *want)
{
	Md5Context c;
	unsigned char d[16];
	Md5Init(&c);
	Md5Update(&c, s, strlen(s));
	Md5Final(d, &c);
	char out[33];
	for (int i = 0; i < 16; i++)
		sprintf(out + 2 * i, "%02x", d[i]);
	bool ok = strcmp(out, want) == 0;
	if (!ok)
		g_failures++;
	printf("%s %s\n", ok ? "ok  " : "FAIL", out);
}
int main()
{
	hex("", "d41d8cd98f00b204e9800998ecf8427e");
	hex("abc", "900150983cd24fb0d6963f7d28e17f72");
	hex("12345678901234567890123456789012345678901234567890123456789012345678901234567890", "57edf4a22be3c955ac49da2e2107b67a");
	return g_failures != 0;
}
