#pragma once
#include <stdio.h>

// The library carries UTF-8 paths on both platforms, including jacket filenames.
#if defined(_WIN32) && !defined(__vita__)
#include <windows.h>
static inline FILE* asset_open(const char* path) {
  wchar_t wide[1024];
  if (!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wide, 1024)) return NULL;
  return _wfopen(wide, L"rb");
}
#else
static inline FILE* asset_open(const char* path) { return fopen(path, "rb"); }
#endif
