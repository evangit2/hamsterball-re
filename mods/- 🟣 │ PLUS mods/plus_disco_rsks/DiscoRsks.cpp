#define _CRT_SECURE_NO_WARNINGS
#include "HamsterballAPI.h"
#include <windows.h>
#include <stdio.h>

// RSKS DISCO BALL - creative screenshot-visible HB+ mod.
// What it does:
//  - Pulses player ball size 26 -> 38 -> 26 (triangle wave, no sin coupling)
//  - Boosts bounciness via slider (visible higher bounces)
//  - Draws 2 big overlay lines every frame (visible even on black llvmpipe)
class DiscoRsks : public HamsterballAPI {
private:
    IModAPI* api = nullptr;
    int frame = 0;
    float lastR = 26.0f;

public:
    const char* GetModName() override { return "Disco Ball (rsks)"; }
    const char* GetAuthorName() override { return "rsks"; }
    int GetApiVersion() override { return HAMSTERBALL_API_VERSION; }

    void Initialize(IModAPI* modApi) override {
        api = modApi;

        CustomButton on("DISCO_ON", "Disco Ball");
        on.defaultState = true;
        on.trueText = "ON";
        on.falseText = "OFF";
        api->CreateToggleButton(on, this);

        CustomSlider bounce("DISCO_BOUNCE", "Disco Bounce", 1.2f);
        bounce.lowerBound = 0.2f;
        bounce.upperBound = 2.5f;
        bounce.stepSize = 0.1f;
        bounce.decimalPlaces = 1;
        api->CreateSlider(bounce, this);

        CustomSlider speed("DISCO_SPEED", "Pulse Speed", 1.0f);
        speed.lowerBound = 0.0f;
        speed.upperBound = 3.0f;
        speed.stepSize = 0.1f;
        speed.decimalPlaces = 1;
        api->CreateSlider(speed, this);
    }

    void onBallUpdate(Ball* ball) override {
        if (!api || !ball) return;
        if (IsBadReadPtr(ball, sizeof(Ball))) return;
        if (!api->GetButtonState("DISCO_ON")) return;
        if (ball->playerID < 0 || ball->playerID > 3) return; // players only, not 8balls

        float spd = api->GetSliderState("DISCO_SPEED");
        if (spd < 0.0f) spd = 0.0f;
        if (spd > 3.0f) spd = 3.0f;
        frame += (spd <= 0.01f) ? 0 : (spd < 1.5f ? 1 : 2);

        int phase = frame % 120;
        float r;
        if (phase < 60) r = 26.0f + (float)phase * 0.2f;       // 26 -> 38
        else r = 38.0f - (float)(phase - 60) * 0.2f;            // 38 -> 26
        lastR = r;

        ball->radius = r;

        float b = api->GetSliderState("DISCO_BOUNCE");
        if (b < 0.2f) b = 0.2f;
        if (b > 2.5f) b = 2.5f;
        ball->bounciness = b;
    }

    void onTextRenderLoop() override {
        if (!api) return;
        App* app = api->GetApp();
        if (!app || IsBadReadPtr(app, sizeof(App))) return;

        void* big = app->fonts.showcardGothic16;
        if (!big || IsBadReadPtr(big, 4)) big = app->fonts.showcardGothic14;
        if (!big || IsBadReadPtr(big, 4)) return;
        void* small = app->fonts.arialNarrow12bold;
        if (!small || IsBadReadPtr(small, 4)) small = big;

        int pick = (frame / 30) % 3;
        Color c = (pick == 0) ? Color(0.2f, 1.0f, 0.3f, 1.0f)
                : (pick == 1) ? Color(1.0f, 1.0f, 0.2f, 1.0f)
                              : Color(0.4f, 1.0f, 1.0f, 1.0f);

        CustomText ct;
        ct.font = big;
        ct.x = 60;
        ct.y = 10;
        ct.text_color = c;
        ct.enable_shadow = true;
        api->DrawCustomText("RSKS DISCO BALL", ct);

        char line[96];
        int ri = (int)(lastR + 0.5f);
        float b = 1.2f;
        // read slider safely (returns 0 when unset -> fall back to default)
        float bs = api->GetSliderState("DISCO_BOUNCE");
        if (bs >= 0.2f && bs <= 2.5f) b = bs;
        int bi = (int)(b * 10.0f); // 12 = 1.2, avoids float printf
        // "R=38 B=12 PULSE+BOUNCE PROOF" built manually, no float printf
        int n = 0;
        line[n++] = 'R'; line[n++] = '=';
        if (ri >= 10) line[n++] = (char)('0' + ri / 10);
        line[n++] = (char)('0' + ri % 10);
        line[n++] = ' '; line[n++] = 'B'; line[n++] = '=';
        line[n++] = (char)('0' + bi / 10);
        line[n++] = (char)('0' + bi % 10);
        const char* tail = " PULSE+BOUNCE PROOF";
        for (int i = 0; tail[i] && n < 94; i++) line[n++] = tail[i];
        line[n] = '\0';

        CustomText ct2;
        ct2.font = small;
        ct2.x = 60;
        ct2.y = 34;
        ct2.text_color = Color(1.0f, 1.0f, 1.0f, 1.0f);
        ct2.enable_shadow = true;
        api->DrawCustomText(line, ct2);
    }
};

extern "C" __declspec(dllexport) HamsterballAPI* CreateModInstance() {
    return new DiscoRsks();
}
