#pragma once

#ifdef _WIN32
#define TXT_DARK_THEME 200
#define TXT_LIGHT_THEME 201
#define TXT_LOCALE_EN 210
#else
static int TXT_DARK_THEME = 0;
static int TXT_LIGHT_THEME = 0;
static int TXT_LOCALE_EN = 0;
#endif
