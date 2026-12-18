// Runs the host tests together (win32/UnitTests.vcxproj builds each with its
// main renamed): the INI parser on a small evox.ini of its own, the item
// list and MD5. Exit code 0 when they all pass.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int IniTestMain(int argc, char **argv);
int ItemListTestMain();
int Md5TestMain();

// An evox.ini with the sections and keys ini_test reads.
static const char kSampleIni[] =
	"[Misc]\r\n"
	"MSDashBoard\t= \"c:\\xboxdash.xbe\"\r\n"
	"IGR\t\t= Yes\r\n"
	"ScreenSaver\t= 5\r\n"
	"ShadeLevel\t= 90\r\n"
	"\r\n"
	"[Network]\r\n"
	"SetupNetwork\t= Yes\r\n"
	"StaticIP\t= No\r\n"
	"Ip\t\t= \"192.168.0.10\"\r\n"
	"\r\n"
	"[Clock]\r\n"
	"JumpToMsDash\t= No\r\n"
	"\r\n"
	"[IGR]\r\n"
	"Start_Button\t= Yes\r\n"
	"\r\n"
	"[Telnet]\r\n"
	"enable\t\t= Yes\r\n"
	"\r\n"
	"[Menu]\r\n"
	"Item \"MS Dashboard\",ID_MS_Dash\r\n";

static int Run(const char *name, int result)
{
	printf("==== %s: %s\n\n", name, result == 0 ? "pass" : "FAIL");
	return result == 0 ? 0 : 1;
}

int main()
{
	char folder[512];
	const char *temp = getenv("TEMP");
	snprintf(folder, sizeof(folder), "%s", temp != NULL ? temp : ".");
	char ini[600], scratch[600];
	snprintf(ini, sizeof(ini), "%s\\evox_unit_test.ini", folder);
	snprintf(scratch, sizeof(scratch), "%s\\evox_unit_test_saved.ini", folder);
	FILE *file = fopen(ini, "wb");
	if (file == NULL)
	{
		printf("can't write %s\n", ini);
		return 2;
	}
	fwrite(kSampleIni, 1, sizeof(kSampleIni) - 1, file);
	fclose(file);

	int failed = 0;
	char *args[] = {(char *)"ini_test", ini, scratch, NULL};
	failed += Run("ini_test", IniTestMain(3, args));
	failed += Run("itemlist_test", ItemListTestMain());
	failed += Run("md5_test", Md5TestMain());
	remove(ini);
	remove(scratch);
	printf(failed ? "%d test program(s) FAILED\n" : "all passed\n", failed);
	return failed != 0;
}
