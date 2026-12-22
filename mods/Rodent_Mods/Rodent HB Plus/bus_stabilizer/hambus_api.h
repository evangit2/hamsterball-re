/*
 * hambus_api.h — client header for the HamsterBus carrier DLL.
 *
 * Citizens keep compiling their vendored hambus.h for the v1 channels
 * (LEVEL/PULSE/classify over the shared "HamsterBus_v1" mapping). For
 * strings, resolve the carrier's exports instead of carrying a
 * string-channel implementation of your own:
 *
 *   HMODULE h = GetModuleHandleA("hamsterbus.dll");
 *   if (h) {
 *       bus_str_set_fn set = (bus_str_set_fn)GetProcAddress(h, "HamsterBus_SetStr");
 *       bus_ver_fn ver = (bus_ver_fn)GetProcAddress(h, "HamsterBus_Version");
 *       if (ver && ver() >= 2 && set) set("race.1.path", "levels\\Tower\\CustomTower");
 *   }
 *
 * Resolve lazily and retry (init order isn't guaranteed) — the same
 * pattern as foundry brains. No carrier: fall back to your old path
 * (content+hash, RaceFiles) so the mod still works standalone.
 * Values cap at 63 chars + NUL.
 */
#ifndef HAMBUS_API_H
#define HAMBUS_API_H

typedef int (__cdecl *bus_version_fn)(void);
typedef int (__cdecl *bus_str_set_fn)(const char* name, const char* value);
typedef int (__cdecl *bus_str_get_fn)(const char* name, char* out, int outSize);
typedef int (__cdecl *bus_str_clear_fn)(const char* name);

#endif /* HAMBUS_API_H */
