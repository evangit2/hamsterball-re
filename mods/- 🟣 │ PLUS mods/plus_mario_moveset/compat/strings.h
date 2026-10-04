/* strings.h for MSVC: only strcasecmp is used (n64graphics.c). */
#pragma once

#include <string.h>

#ifndef strcasecmp
#define strcasecmp _stricmp
#endif
