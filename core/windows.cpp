// SPDX-License-Identifier: GPL-2.0
/* windows.c */
/* implements Windows specific functions */
#include <io.h>
#include "device.h"
#include "libdivecomputer.h"
#include "file.h"
#include "errorhelper.h"
#include "subsurfacestartup.h"
#undef _WIN32_WINNT
#define _WIN32_WINNT 0x500
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#include <stdio.h>
#include <fcntl.h>
#include <assert.h>
#ifndef _MSC_VER
#include <dirent.h>
#else
// MSVC dirent implementation - types are in file.h
_WDIR *_wopendir(const wchar_t *path)
{
	_WDIR *dir = new _WDIR;
	std::wstring search_path(path);
	search_path += L"\\*";
	dir->handle = FindFirstFileW(search_path.c_str(), &dir->find_data);
	if (dir->handle == INVALID_HANDLE_VALUE) {
		delete dir;
		return nullptr;
	}
	dir->first = true;
	return dir;
}

struct _wdirent *_wreaddir(_WDIR *dir)
{
	if (!dir)
		return nullptr;
	if (dir->first) {
		dir->first = false;
	} else {
		if (!FindNextFileW(dir->handle, &dir->find_data))
			return nullptr;
	}
	wcsncpy(dir->entry.d_name, dir->find_data.cFileName, MAX_PATH - 1);
	dir->entry.d_name[MAX_PATH - 1] = L'\0';
	return &dir->entry;
}

int _wclosedir(_WDIR *dir)
{
	if (!dir)
		return -1;
	FindClose(dir->handle);
	delete dir;
	return 0;
}
#endif
#include <zip.h>
#include <lmcons.h>
#include <string>

/* this function converts a win32's utf-16 2 byte string to utf-8.
 * note: the standard library's <codecvt> was deprecated and is in
 * an ominous state, so use the native Windows version for now.
 */
static std::string utf16_to_utf8_fl(const std::wstring &utf16, const char *file, int line)
{
	assert(file != NULL);
	assert(line);
	/* estimate buffer size */
	const int sz = WideCharToMultiByte(CP_UTF8, 0, utf16.c_str(), -1, NULL, 0, NULL, NULL);
	if (!sz) {
		report_info("%s:%d: cannot estimate buffer size", file, line);
		return std::string();
	}
	std::string utf8(sz, ' '); // Note: includes the terminating '\0', just in case.
	if (WideCharToMultiByte(CP_UTF8, 0, utf16.c_str(), -1, &utf8[0], sz, NULL, NULL)) {
		utf8.resize(sz - 1); // Chop off final '\0' byte
		return utf8;
	}
	report_info("%s:%d: cannot convert string", file, line);
	return std::string();
}

/* this function converts a utf-8 string to win32's utf-16 2 byte string.
 */
static std::wstring utf8_to_utf16_fl(const char *utf8, const char *file, int line)
{
	assert(file != NULL);
	assert(line);
	/* estimate buffer size */
	const int sz = strlen(utf8) + 1;
	std::wstring utf16(sz, ' '); // Note: includes the terminating '\0', just in case.
	int actual_size = MultiByteToWideChar(CP_UTF8, 0, utf8, -1, &utf16[0], sz);
	if (actual_size) {
		utf16.resize(actual_size - 1); // Chop off final '\0' character
		return utf16;
	}
	report_info("%s:%d: cannot convert string", file, line);
	return std::wstring();
}

#define utf16_to_utf8(s) utf16_to_utf8_fl(s, __FILE__, __LINE__)

/* this function returns the Win32 Roaming path for the current user as UTF-8.
 * it never returns an empty string but fallsback to .\ instead!
 */
static std::wstring system_default_path()
{
	wchar_t wpath[MAX_PATH] = { 0 };
	const char *fname = "system_default_path()";

	/* obtain the user path via SHGetFolderPathW.
	 * this API is deprecated but still supported on modern Win32.
	 * fallback to .\ if it fails.
	 */
	std::wstring path;
	if (SUCCEEDED(SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, 0, wpath))) {
		path = wpath;
	} else {
		report_info("%s: cannot obtain path!", fname);
		path = L'.';
	}
	return path + L"\\Subsurface";
}

/* obtain the Roaming path and append "\\<USERNAME>.xml" to it.
 */
static std::wstring make_default_filename()
{
	wchar_t username[UNLEN + 1] = { 0 };
	DWORD username_len = UNLEN + 1;
	GetUserNameW(username, &username_len);
	std::wstring filename = username;
	filename += L".xml";

	std::wstring path = system_default_path();
	return path + L"\\" + filename;
}

using namespace std::string_literals;
static std::string non_standard_system_divelist_default_font = "Calibri"s;
static std::string current_system_divelist_default_font = "Segoe UI"s;
std::string system_divelist_default_font;
double system_divelist_default_font_size = -1;

void subsurface_OS_pref_setup()
{
	system_divelist_default_font = current_system_divelist_default_font;
}

bool subsurface_ignore_font(const std::string &font)
{
	// if the font passed in is the pre 4.3 default font, ignore it
	return font == non_standard_system_divelist_default_font;
}

#define utf8_to_utf16(s) utf8_to_utf16_fl(s, __FILE__, __LINE__)

/* '\' not included at the end.
 */
std::string system_default_directory()
{
	static std::string path = utf16_to_utf8(system_default_path());
	return path;
}

std::string system_default_filename()
{
	static std::string path = utf16_to_utf8(make_default_filename());
	return path;
}

int enumerate_devices(device_callback_t callback, void *userdata, unsigned int transport)
{
	int index = -1;
	DWORD i;
	if (transport & DC_TRANSPORT_SERIAL) {
		// Open the registry key.
		HKEY hKey;
		LONG rc = RegOpenKeyExA(HKEY_LOCAL_MACHINE, "HARDWARE\\DEVICEMAP\\SERIALCOMM", 0, KEY_QUERY_VALUE, &hKey);
		if (rc != ERROR_SUCCESS) {
			return -1;
		}

		// Get the number of values.
		DWORD count = 0;
		rc = RegQueryInfoKey(hKey, NULL, NULL, NULL, NULL, NULL, NULL, &count, NULL, NULL, NULL, NULL);
		if (rc != ERROR_SUCCESS) {
			RegCloseKey(hKey);
			return -1;
		}
		for (i = 0; i < count; ++i) {
			// Get the value name, data and type.
			char name[512], data[512];
			DWORD name_len = sizeof(name);
			DWORD data_len = sizeof(data);
			DWORD type = 0;
			rc = RegEnumValueA(hKey, i, name, &name_len, NULL, &type, (LPBYTE)data, &data_len);
			if (rc != ERROR_SUCCESS) {
				RegCloseKey(hKey);
				return -1;
			}

			// Ignore non-string values.
			if (type != REG_SZ)
				continue;

			// Prevent a possible buffer overflow.
			if (data_len >= sizeof(data)) {
				RegCloseKey(hKey);
				return -1;
			}

			// Null terminate the string.
			data[data_len] = 0;

			callback(data, userdata);
			index++;
			if (is_default_dive_computer_device(name))
				index = i;
		}

		RegCloseKey(hKey);
	}
	if (transport & DC_TRANSPORT_USBSTORAGE) {
		int j;
		int count_drives = 0;
		const int bufdef = 512;
		const char *dlabels[] = {"UEMISSDA", "GARMIN", NULL};
		char bufname[bufdef], bufval[bufdef], *p;
		DWORD bufname_len;

		/* add drive letters that match labels */
		memset(bufname, 0, bufdef);
		bufname_len = bufdef;
		if (GetLogicalDriveStringsA(bufname_len, bufname)) {
			p = bufname;

			while (*p) {
				memset(bufval, 0, bufdef);
				if (GetVolumeInformationA(p, bufval, bufdef, NULL, NULL, NULL, NULL, 0)) {
					for (j = 0; dlabels[j] != NULL; j++)
						if (!strcmp(bufval, dlabels[j])) {
							char data[512];
							snprintf(data, sizeof(data), "%s (%s)", p, dlabels[j]);
							callback(data, userdata);
							if (is_default_dive_computer_device(p))
								index = count_drives;
							count_drives++;
						}
				}
				p = &p[strlen(p) + 1];
			}
			if (count_drives == 1) /* we found exactly one Uemis "drive" */
				index = 0; /* make it the selected "device" */
		}
	}
	return index;
}

/* bellow we provide a set of wrappers for some I/O functions to use wchar_t.
 * on win32 this solves the issue that we need paths to be utf-16 encoded.
 */
int subsurface_rename(const char *path, const char *newpath)
{
	if (!path || !newpath)
		return -1;

	std::wstring wpath = utf8_to_utf16(path);
	std::wstring wnewpath = utf8_to_utf16(newpath);

	if (!wpath.empty() && !wnewpath.empty())
		return _wrename(wpath.c_str(), wnewpath.c_str());
	return -1;
}

// if the QDir based rename fails, we try this one
int subsurface_dir_rename(const char *path, const char *newpath)
{
	std::wstring wpath = utf8_to_utf16(path);
	std::wstring wnewpath = utf8_to_utf16(newpath);
	if (wpath.empty() || wnewpath.empty())
		return EXIT_FAILURE;

	// check if the folder exists
	BOOL exists = FALSE;
	DWORD attrib = GetFileAttributesW(wpath.c_str());
	if (attrib != INVALID_FILE_ATTRIBUTES && attrib & FILE_ATTRIBUTE_DIRECTORY)
		exists = TRUE;
	if (!exists && verbose) {
		report_info("folder not found or path is not a folder: %s", path);
		return EXIT_FAILURE;
	}

	// list of error codes:
	// https://msdn.microsoft.com/en-us/library/windows/desktop/ms681381(v=vs.85).aspx
	DWORD errorCode;

	// if this fails something has already obatained (more) exclusive access to the folder
	HANDLE h = CreateFileW(wpath.c_str(), GENERIC_WRITE, FILE_SHARE_WRITE |
			      FILE_SHARE_DELETE, 0, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, 0);
	if (h == INVALID_HANDLE_VALUE) {
		errorCode = GetLastError();
		if (verbose)
			report_info("cannot obtain exclusive write access for folder: %u", (unsigned int)errorCode );
		return EXIT_FAILURE;
	} else {
		if (verbose)
			report_info("exclusive write access obtained...closing handle!");
		CloseHandle(h);

		// attempt to rename
		BOOL result = MoveFileW(wpath.c_str(), wnewpath.c_str());
		if (!result) {
			errorCode = GetLastError();
			if (verbose)
				report_info("rename failed: %u", (unsigned int)errorCode);
			return EXIT_FAILURE;
		}
		if (verbose > 1)
			report_info("folder rename success: %s ---> %s", path, newpath);
	}
	return EXIT_SUCCESS;
}

int subsurface_open(const char *path, int oflags, mode_t mode)
{
	if (!path)
		return -1;
	std::wstring wpath = utf8_to_utf16(path);
	if (!wpath.empty())
		return _wopen(wpath.c_str(), oflags, mode);
	return -1;
}

FILE *subsurface_fopen(const char *path, const char *mode)
{
	if (!path)
		return NULL;
	std::wstring wpath = utf8_to_utf16(path);
	if (!wpath.empty()) {
		const size_t len = strlen(mode);
		std::wstring wmode(len, ' ');
		for (size_t i = 0; i < len; i++)
			wmode[i] = (wchar_t)mode[i];
		return _wfopen(wpath.c_str(), wmode.c_str());
	}
	return NULL;
}

/* here we return a void pointer instead of _WDIR or DIR pointer */
void *subsurface_opendir(const char *path)
{
	if (!path)
		return NULL;
	std::wstring wpath = utf8_to_utf16(path);
	if (!wpath.empty())
		return (void *)_wopendir(wpath.c_str());
	return NULL;
}

int subsurface_access(const char *path, int mode)
{
	if (!path)
		return -1;
	std::wstring wpath = utf8_to_utf16(path);
	if (!wpath.empty())
		return _waccess(wpath.c_str(), mode);
	return -1;
}

int subsurface_stat(const char* path, struct stat* buf)
{
	if (!path)
		return -1;
	std::wstring wpath = utf8_to_utf16(path);
	if (!wpath.empty()) {
#ifdef _MSC_VER
		// MSVC uses _wstat with struct _stat
		struct _stat msbuf;
		int ret = _wstat(wpath.c_str(), &msbuf);
		if (ret == 0) {
			buf->st_dev = msbuf.st_dev;
			buf->st_ino = msbuf.st_ino;
			buf->st_mode = msbuf.st_mode;
			buf->st_nlink = msbuf.st_nlink;
			buf->st_uid = msbuf.st_uid;
			buf->st_gid = msbuf.st_gid;
			buf->st_rdev = msbuf.st_rdev;
			buf->st_size = msbuf.st_size;
			buf->st_atime = msbuf.st_atime;
			buf->st_mtime = msbuf.st_mtime;
			buf->st_ctime = msbuf.st_ctime;
		}
		return ret;
#else
		return wstat(wpath.c_str(), buf);
#endif
	}
	return -1;
}

#ifndef O_BINARY
#define O_BINARY 0
#endif

struct zip *subsurface_zip_open_readonly(const char *path, int flags, int *errorp)
{
#if defined(LIBZIP_VERSION_MAJOR)
	/* libzip 0.10 has zip_fdopen, let's use it since zip_open doesn't have a
	 * wchar_t version */
	int fd = subsurface_open(path, O_RDONLY | O_BINARY, 0);
	struct zip *ret = zip_fdopen(fd, flags, errorp);
	if (!ret)
		close(fd);
	return ret;
#else
	return zip_open(path, flags, errorp);
#endif
}

int subsurface_zip_close(struct zip *zip)
{
	return zip_close(zip);
}

/* win32 console */
#ifndef WIN32_CONSOLE_APP
static struct {
	bool allocated;
	UINT cp;
	bool out, err;
} console_desc;

// AI-generated (OpenCode)
static bool reopen_stdio(const char *path, FILE *stream)
{
#ifdef _MSC_VER
	FILE *file;
	return freopen_s(&file, path, "w", stream) == 0;
#else
	return freopen(path, "w", stream) != nullptr;
#endif
}

static bool redirect_log(const std::string &path, FILE *stream)
{
	// A failed freopen() would close the standard stream. Open the log
	// separately so that an unavailable log leaves the stream alone.
	const int fd = subsurface_open(path.c_str(), _O_WRONLY | _O_CREAT | _O_TRUNC | _O_TEXT, _S_IREAD | _S_IWRITE);
	if (fd < 0)
		return false;

	// A GUI process launched without a console may have no stdio descriptor.
	int std_fd = _fileno(stream);
	if (std_fd < 0) {
		if (!reopen_stdio("NUL", stream)) {
			_close(fd);
			return false;
		}
		std_fd = _fileno(stream);
	}
	if (std_fd == fd)
		return true;
	bool redirected = _dup2(fd, std_fd) == 0;
	_close(fd);
	return redirected;
}
#endif

void subsurface_console_init()
{
	/* if this is a console app already, do nothing */
#ifndef WIN32_CONSOLE_APP

	/* just in case of multiple calls */
	memset((void *)&console_desc, 0, sizeof(console_desc));

	/* if AttachConsole(ATTACH_PARENT_PROCESS) returns true the parent process
	 * is a terminal. based on the result, either redirect to that terminal or
	 * to log files.
	 */
	console_desc.allocated = AttachConsole(ATTACH_PARENT_PROCESS);
	if (console_desc.allocated) {
		console_desc.cp = GetConsoleCP();
		SetConsoleOutputCP(CP_UTF8); /* make the ouput utf8 */
		console_desc.out = reopen_stdio("CON", stdout);
		console_desc.err = reopen_stdio("CON", stderr);
	} else {
		verbose = 1; /* set the verbose level to '1' */
		const std::string path = system_default_directory();
		console_desc.out = redirect_log(path + "\\subsurface_out.log", stdout);
		console_desc.err = redirect_log(path + "\\subsurface_err.log", stderr);
	}

	if (console_desc.out)
		puts(""); /* add an empty line */
#endif
}

void subsurface_console_exit()
{
#ifndef WIN32_CONSOLE_APP
	/* Leave standard streams open for logging during the remaining shutdown. */
	if (console_desc.out)
		fflush(stdout);
	if (console_desc.err)
		fflush(stderr);
	/* reset code page and free */
	if (console_desc.allocated) {
		SetConsoleOutputCP(console_desc.cp);
		FreeConsole();
	}
#endif
}

bool subsurface_user_is_root()
{
	/* FIXME: Detect admin rights */
	return false;
}
