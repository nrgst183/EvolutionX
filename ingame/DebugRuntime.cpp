// The debug module's runtime pieces, in place of what its debugger used of
// the C runtime and XAPI: strlen 0x00006B20, strcpy 0x00006C10, _stricmp
// 0x0000CE99, strtoul 0x00006998, atof 0x00006799, sprintf 0x00006741 and
// vsprintf 0x00006BAB, fopen 0x0000672E, fread 0x0000657E, fwrite
// 0x000069FC, fseek 0x00006676, fclose 0x00006528 and IsBadReadPtr
// 0x0000C386. Only what the debugger asks of them is here.
#include "InGame.h"

#ifndef FILE_OPEN
#define FILE_OPEN 0x00000001
#endif
#ifndef FILE_OVERWRITE_IF
#define FILE_OVERWRITE_IF 0x00000005
#endif

extern "C" {

SIZE_T EllStrlen(const char *s)
{
	SIZE_T n = 0;
	while (s[n] != '\0')
		n++;
	return n;
}

char *EllStrcpy(char *dst, const char *src)
{
	char *d = dst;
	while ((*d++ = *src++) != '\0')
		;
	return dst;
}

static int ToLower(int c)
{
	return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c;
}

int EllStricmp(const char *a, const char *b)
{
	for (;; a++, b++)
	{
		int x = ToLower((BYTE)*a), y = ToLower((BYTE)*b);
		if (x != y)
			return x - y;
		if (x == 0)
			return 0;
	}
}

static bool IsSpace(char c)
{
	return c == ' ' || (c >= '\t' && c <= '\r');
}

static int DigitValue(char c)
{
	if (c >= '0' && c <= '9')
		return c - '0';
	if (c >= 'a' && c <= 'z')
		return c - 'a' + 10;
	if (c >= 'A' && c <= 'Z')
		return c - 'A' + 10;
	return 99;
}

// strtoul with no end pointer: leading blanks, a sign, 0x for base 16 (or
// base 0), and ULONG_MAX when it overflows.
ULONG EllStrToUl(const char *s, int base)
{
	while (IsSpace(*s))
		s++;
	bool negative = false;
	if (*s == '+' || *s == '-')
		negative = *s++ == '-';
	if ((base == 0 || base == 16) && s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
	{
		s += 2;
		base = 16;
	}
	else if (base == 0)
		base = s[0] == '0' ? 8 : 10;
	ULONG value = 0;
	bool overflow = false;
	for (int digit; (digit = DigitValue(*s)) < base; s++)
	{
		ULONG next = value * (ULONG)base + (ULONG)digit;
		if ((next - (ULONG)digit) / (ULONG)base != value)
			overflow = true;
		value = next;
	}
	if (overflow)
		return 0xFFFFFFFF;
	return negative ? 0 - value : value;
}

// atof: [sign] digits [. digits] [e [sign] digits].
double EllAtof(const char *s)
{
	while (IsSpace(*s))
		s++;
	bool negative = false;
	if (*s == '+' || *s == '-')
		negative = *s++ == '-';
	double value = 0;
	for (; *s >= '0' && *s <= '9'; s++)
		value = value * 10 + (*s - '0');
	if (*s == '.')
	{
		double scale = 1;
		for (s++; *s >= '0' && *s <= '9'; s++)
		{
			scale /= 10;
			value += (*s - '0') * scale;
		}
	}
	if (*s == 'e' || *s == 'E')
	{
		s++;
		bool negativeExponent = false;
		if (*s == '+' || *s == '-')
			negativeExponent = *s++ == '-';
		int exponent = 0;
		for (; *s >= '0' && *s <= '9' && exponent < 400; s++)
			exponent = exponent * 10 + (*s - '0');
		for (; exponent > 0; exponent--)
			value = negativeExponent ? value / 10 : value * 10;
	}
	return negative ? -value : value;
}

struct Output
{
	char *buffer;
	SIZE_T size;
	SIZE_T length;
};

static void Put(Output *out, char c)
{
	if (out->length + 1 < out->size)
		out->buffer[out->length] = c;
	out->length++;
}

// The conversions the module's format strings use: %d %i %u %x %X %c %s %p
// and %%, with the - and 0 flags, a width, and h/l (ignored).
int EllVsnprintf(char *buffer, SIZE_T size, const char *format, __builtin_va_list args)
{
	Output out = {buffer, size, 0};
	for (const char *f = format; *f != '\0'; f++)
	{
		if (*f != '%')
		{
			Put(&out, *f);
			continue;
		}
		f++;
		bool left = false, zero = false;
		for (;; f++)
		{
			if (*f == '-')
				left = true;
			else if (*f == '0')
				zero = true;
			else
				break;
		}
		int width = 0;
		for (; *f >= '0' && *f <= '9'; f++)
			width = width * 10 + (*f - '0');
		while (*f == 'h' || *f == 'l')
			f++;
		char digits[12];
		const char *text = digits;
		int length = 0;
		bool negative = false;
		switch (*f)
		{
		case '\0':
			f--;
			continue;
		case 'c':
			digits[0] = (char)__builtin_va_arg(args, int);
			length = 1;
			break;
		case 's':
			text = __builtin_va_arg(args, const char *);
			if (text == nullptr)
				text = "(null)";
			length = (int)EllStrlen(text);
			break;
		case 'd':
		case 'i':
		case 'u':
		case 'x':
		case 'X':
		case 'p':
		{
			ULONG value = __builtin_va_arg(args, ULONG);
			ULONG base = *f == 'd' || *f == 'i' || *f == 'u' ? 10 : 16;
			if ((*f == 'd' || *f == 'i') && (LONG)value < 0)
			{
				negative = true;
				value = 0 - value;
			}
			if (*f == 'p')
			{
				zero = true;
				width = 8;
			}
			const char *hex = *f == 'X' ? "0123456789ABCDEF" : "0123456789abcdef";
			char *end = digits + sizeof(digits);
			char *p = end;
			do
			{
				*--p = hex[value % base];
				value /= base;
			} while (value != 0);
			text = p;
			length = (int)(end - p);
			break;
		}
		default:
			digits[0] = *f;
			length = 1;
			break;
		}
		int pad = width - length - (negative ? 1 : 0);
		if (negative && zero)
			Put(&out, '-');
		if (!left)
			for (; pad > 0; pad--)
				Put(&out, zero ? '0' : ' ');
		if (negative && !zero)
			Put(&out, '-');
		for (int i = 0; i < length; i++)
			Put(&out, text[i]);
		for (; pad > 0; pad--)
			Put(&out, ' ');
	}
	if (size != 0)
		buffer[out.length < size ? out.length : size - 1] = '\0';
	return (int)out.length;
}

int EllSnprintf(char *buffer, SIZE_T size, const char *format, ...)
{
	__builtin_va_list args;
	__builtin_va_start(args, format);
	int length = EllVsnprintf(buffer, size, format, args);
	__builtin_va_end(args);
	return length;
}

// XAPI's IsBadReadPtr reads a byte of each page and catches the fault; here
// the kernel says whether each page is mapped.
BOOLEAN EllIsBadReadPtr(const void *p, SIZE_T size)
{
	if (size == 0)
		return FALSE;
	ULONG start = (ULONG)p, last = start + size - 1;
	if (p == nullptr || last < start)
		return TRUE;
	for (ULONG page = start & ~(PAGE_SIZE - 1);; page += PAGE_SIZE)
	{
		if (!MmIsAddressValid((PVOID)page))
			return TRUE;
		if (page == (last & ~(PAGE_SIZE - 1)))
			return FALSE;
	}
}

// fopen's "rb" and "wb" for a DOS-style path (the debugger's q:\...), as
// \??\q:\....
HANDLE EllFileOpen(const char *path, BOOLEAN write)
{
	char objectName[0x100];
	EllSnprintf(objectName, sizeof(objectName), "\\??\\%s", path);
	OBJECT_STRING name;
	name.Length = (USHORT)EllStrlen(objectName);
	name.MaximumLength = name.Length + 1;
	name.Buffer = objectName;
	OBJECT_ATTRIBUTES attributes = {nullptr, &name, OBJ_CASE_INSENSITIVE};
	IO_STATUS_BLOCK io;
	HANDLE file = nullptr;
	NTSTATUS status = NtCreateFile(&file, (write ? GENERIC_WRITE : GENERIC_READ) | SYNCHRONIZE, &attributes, &io,
	                               nullptr, FILE_ATTRIBUTE_NORMAL, write ? 0 : FILE_SHARE_READ,
	                               write ? FILE_OVERWRITE_IF : FILE_OPEN,
	                               FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE);
	return NT_SUCCESS(status) ? file : nullptr;
}

BOOLEAN EllFileRead(HANDLE file, DWORD offset, void *buffer, ULONG size)
{
	IO_STATUS_BLOCK io;
	LARGE_INTEGER position;
	position.QuadPart = offset;
	return NT_SUCCESS(NtReadFile(file, nullptr, nullptr, nullptr, &io, buffer, size, &position)) &&
	       io.Information == size;
}

BOOLEAN EllFileWrite(HANDLE file, DWORD offset, const void *buffer, ULONG size)
{
	IO_STATUS_BLOCK io;
	LARGE_INTEGER position;
	position.QuadPart = offset;
	return NT_SUCCESS(NtWriteFile(file, nullptr, nullptr, nullptr, &io, (PVOID)buffer, size, &position));
}

}
