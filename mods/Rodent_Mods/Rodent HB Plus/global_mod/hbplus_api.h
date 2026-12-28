/*
 * hbplus_api.h — Manual IModAPI vtable dispatch for MinGW-compiled HB+ mods.
 * HB+ v2.0/v2.1 IModAPI vtable indices.
 */
#ifndef HBPLUS_API_H
#define HBPLUS_API_H

#include "HamsterballAPI.h"

static inline void* hbplus_vtable(void* obj, int index) {
    void** vtable = *(void***)obj;
    return vtable[index];
}

struct HBPlusAPI {
    void* ptr;

    void CreateToggleButton(const CustomButton& btn, void* modInstance) {
        typedef void (__attribute__((thiscall)) *fn_t)(void*, const void*, void*);
        ((fn_t)hbplus_vtable(ptr, 10))(ptr, &btn, modInstance);
    }

    void CreateSlider(const CustomSlider& slider, void* modInstance) {
        typedef void (__attribute__((thiscall)) *fn_t)(void*, const void*, void*);
        ((fn_t)hbplus_vtable(ptr, 11))(ptr, &slider, modInstance);
    }

    /* Slots 12/13/31 verified live by the race-order spike
     * (pf_gm_test, Dec 2026): submenu + cycles render, Enter cycles,
     * onCycleOptionChange fires, GetCycleOptionState tracks. */
    void CreateCycleOption(const CustomCycleOption& cycle, void* modInstance) {
        typedef void (__attribute__((thiscall)) *fn_t)(void*, const void*, void*);
        ((fn_t)hbplus_vtable(ptr, 12))(ptr, &cycle, modInstance);
    }

    void CreateSubmenu(const CustomSubmenu& submenu) {
        typedef void (__attribute__((thiscall)) *fn_t)(void*, const void*);
        ((fn_t)hbplus_vtable(ptr, 13))(ptr, &submenu);
    }

    Ball* GetPlayer() {
        typedef void* (__attribute__((thiscall)) *fn_t)(void*);
        return (Ball*)((fn_t)hbplus_vtable(ptr, 32))(ptr);
    }

    Ball** GetEnemies(size_t* enemyCount) {
        typedef void* (__attribute__((thiscall)) *fn_t)(void*, size_t*);
        return (Ball**)((fn_t)hbplus_vtable(ptr, 36))(ptr, enemyCount);
    }

    void CreateBadBall(const Vec3& spawn_pos, const Vec3& home_pos,
                       float home_distance, float chase_distance,
                       float radius, float spin_distance) {
        typedef void (__attribute__((thiscall)) *fn_t)(void*, Vec3, Vec3,
                                                       float, float, float, float);
        ((fn_t)hbplus_vtable(ptr, 42))(ptr, spawn_pos, home_pos, home_distance,
                                       chase_distance, radius, spin_distance);
    }

    bool IsKeyDown(int dik) {
        typedef int (__attribute__((thiscall)) *fn_t)(void*, int);
        return ((fn_t)hbplus_vtable(ptr, 4))(ptr, dik) != 0;
    }

    bool WasKeyPressed(int dik) {
        typedef int (__attribute__((thiscall)) *fn_t)(void*, int);
        return ((fn_t)hbplus_vtable(ptr, 5))(ptr, dik) != 0;
    }

    bool WasKeyReleased(int dik) {
        typedef int (__attribute__((thiscall)) *fn_t)(void*, int);
        return ((fn_t)hbplus_vtable(ptr, 6))(ptr, dik) != 0;
    }

    Scene* GetScene() {
        typedef void* (__attribute__((thiscall)) *fn_t)(void*);
        return (Scene*)((fn_t)hbplus_vtable(ptr, 38))(ptr);
    }

    App* GetApp() {
        typedef void* (__attribute__((thiscall)) *fn_t)(void*);
        return (App*)((fn_t)hbplus_vtable(ptr, 40))(ptr);
    }

    bool GetButtonState(const char* id) {
        typedef int (__attribute__((thiscall)) *fn_t)(void*, const char*);
        return ((fn_t)hbplus_vtable(ptr, 29))(ptr, id) != 0;
    }

    float GetSliderState(const char* id) {
        typedef float (__attribute__((thiscall)) *fn_t)(void*, const char*);
        return ((fn_t)hbplus_vtable(ptr, 30))(ptr, id);
    }

    int GetCycleOptionState(const char* id) {
        typedef int (__attribute__((thiscall)) *fn_t)(void*, const char*);
        return ((fn_t)hbplus_vtable(ptr, 31))(ptr, id);
    }
};

#endif // HBPLUS_API_H
