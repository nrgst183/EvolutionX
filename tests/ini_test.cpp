// Host test for CIniFile (src/common/IniFile.cpp): loads an evox.ini, checks
// the values main() reads, edits one and saves to a scratch copy.
//   ini_test <evox.ini> <scratch output .ini>
#include "common/IniFile.h"
#include <string.h>

static int g_failures;
#define CHECK(cond) do { if (!(cond)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); g_failures++; } } while (0)

int main(int argc, char **argv)
{
	if (argc != 3)
		return 2;
	CIniFile ini;
	CHECK(ini.Load(argv[1]));
	const char *sections[] = {"Misc", "Network", "Clock", "IGR", "Telnet", "Menu"};
	for (const char *s : sections)
		printf("[%s] first line: %s\n", s, ini.FirstLine(s) ? ini.FirstLine(s) : "(none)");
	const char *keys[][2] = {{"Misc", "MSDashBoard"}, {"Misc", "IGR"}, {"Misc", "ScreenSaver"}, {"Misc", "ShadeLevel"},
		{"Network", "SetupNetwork"}, {"Network", "StaticIP"}, {"Network", "Ip"}, {"Telnet", "enable"},
		{"Clock", "JumpToMsDash"}, {"IGR", "Start_Button"}};
	for (auto &k : keys)
	{
		const char *v = ini.GetValue(k[0], k[1]);
		printf("%s.%s = [%s]\n", k[0], k[1], v ? v : "(missing)");
	}
	CHECK(ini.GetValue("NoSuchSection", "x") == NULL);
	CHECK(ini.GetValue("Misc", "NoSuchKey") == NULL);
	CHECK(strcmp(ini.GetString("Misc", "NoSuchKey", "def"), "def") == 0);
	CHECK(ini.GetBool("Misc", "NoSuchKey", true) == true);

	// Set an existing key and a new one, save, reload, read back.
	char ip[64] = "";
	if (ini.GetValue("Network", "Ip"))
		strcpy(ip, ini.GetValue("Network", "Ip"));
	ini.SetValue("Misc", "ShadeLevel", "42");
	ini.SetValue("TestSection", "NewKey", "hello world");
	CHECK(ini.SaveAs(argv[2]));
	CIniFile again;
	CHECK(again.Load(argv[2]));
	CHECK(again.GetValue("Misc", "ShadeLevel") && strcmp(again.GetValue("Misc", "ShadeLevel"), "42") == 0);
	CHECK(again.GetValue("TestSection", "NewKey") && strcmp(again.GetValue("TestSection", "NewKey"), "hello world") == 0);
	// Untouched keys survive the round trip.
	CHECK(again.GetValue("Network", "Ip") && strcmp(again.GetValue("Network", "Ip"), ip) == 0);
	printf(g_failures ? "%d FAILED\n" : "PASS\n", g_failures);
	return g_failures != 0;
}
