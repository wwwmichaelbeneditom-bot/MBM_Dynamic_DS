// MBM Dynamic DS — Plugin VST2 Nativo (.dll) para FL Studio (Zero-SDK)
// Compila diretamente para x64 .dll com Visual Studio (cl.exe) ou MinGW-w64 (g++)!

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>
#include "vst2_abi.h"

static HINSTANCE g_hInstance = nullptr;

BOOL APIENTRY DllMain(HMODULE hModule, DWORD ul_reason_for_call, LPVOID) {
    if (ul_reason_for_call == DLL_PROCESS_ATTACH) {
        g_hInstance = hModule;
        DisableThreadLibraryCalls(hModule);
    }
    return TRUE;
}

namespace {
constexpr float kPi = 3.14159265358979323846f;

enum ParamIndex {
    kThreshold = 0,
    kRange,
    kRatio,
    kFrequency,
    kBandwidth,
    kAttack,
    kRelease,
    kInputGain,
    kMix,
    kOutputGain,
    kMode,       // 0..0.5 = Split-Band, >0.5 = Wideband
    kFilterType, // 0..0.5 = Bell, >0.5 = High-Shelf
    kLookahead,  // >0.5 = On
    kAudition,   // >0.5 = On
    kBypass,     // >0.5 = Bypass
    kNumParams
};

inline float dbToGain(float db) { return std::pow(10.0f, db / 20.0f); }
inline float gainToDb(float g) { return (g <= 1e-6f) ? -96.0f : std::max(-96.0f, 20.0f * std::log10(g)); }

struct Biquad {
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1[2] = {0, 0};
    double z2[2] = {0, 0};

    void reset() { z1[0] = z1[1] = z2[0] = z2[1] = 0.0; }

    void setBandPass(double sr, double freq, double q) {
        double w0 = 2.0 * kPi * freq / sr;
        double alpha = std::sin(w0) / (2.0 * std::max(0.1, q));
        double a0 = 1.0 + alpha;
        b0 = alpha / a0;
        b1 = 0.0;
        b2 = -alpha / a0;
        a1 = (-2.0 * std::cos(w0)) / a0;
        a2 = (1.0 - alpha) / a0;
    }

    void setHighPass(double sr, double freq, double q) {
        double w0 = 2.0 * kPi * freq / sr;
        double cs = std::cos(w0);
        double alpha = std::sin(w0) / (2.0 * std::max(0.1, q));
        double a0 = 1.0 + alpha;
        b0 = ((1.0 + cs) * 0.5) / a0;
        b1 = -(1.0 + cs) / a0;
        b2 = ((1.0 + cs) * 0.5) / a0;
        a1 = (-2.0 * cs) / a0;
        a2 = (1.0 - alpha) / a0;
    }

    void setPeaking(double sr, double freq, double q, double gainDb) {
        double A = std::pow(10.0, gainDb / 40.0);
        double w0 = 2.0 * kPi * freq / sr;
        double alpha = std::sin(w0) / (2.0 * std::max(0.1, q));
        double a0 = 1.0 + alpha / A;
        b0 = (1.0 + alpha * A) / a0;
        b1 = (-2.0 * std::cos(w0)) / a0;
        b2 = (1.0 - alpha * A) / a0;
        a1 = (-2.0 * std::cos(w0)) / a0;
        a2 = (1.0 - alpha / A) / a0;
    }

    void setHighShelf(double sr, double freq, double q, double gainDb) {
        double A = std::pow(10.0, gainDb / 40.0);
        double w0 = 2.0 * kPi * freq / sr;
        double cs = std::cos(w0);
        double sn = std::sin(w0);
        double slope = std::max(0.2, std::min(1.5, q * 0.5));
        double alpha = (sn * 0.5) * std::sqrt((A + 1.0 / A) * (1.0 / slope - 1.0) + 2.0);
        double twoSqrtAAlpha = 2.0 * std::sqrt(A) * alpha;
        double a0 = (A + 1.0) - (A - 1.0) * cs + twoSqrtAAlpha;
        b0 = (A * ((A + 1.0) + (A - 1.0) * cs + twoSqrtAAlpha)) / a0;
        b1 = (-2.0 * A * ((A - 1.0) + (A + 1.0) * cs)) / a0;
        b2 = (A * ((A + 1.0) + (A - 1.0) * cs - twoSqrtAAlpha)) / a0;
        a1 = (2.0 * ((A - 1.0) - (A + 1.0) * cs)) / a0;
        a2 = ((A + 1.0) - (A - 1.0) * cs - twoSqrtAAlpha) / a0;
    }

    inline float process(float x, int ch) {
        double y = b0 * x + z1[ch];
        z1[ch] = b1 * x - a1 * y + z2[ch];
        z2[ch] = b2 * x - a2 * y;
        return static_cast<float>(y);
    }
};

class MBMDynamicDSPlugin {
public:
    AEffect effect{};
    audioMasterCallback host = nullptr;

    float params[kNumParams] = {
        0.3125f, // Threshold
        0.4375f, // Range
        0.3889f, // Ratio
        0.0000f, // Frequency
        0.2679f, // Bandwidth Q
        0.3998f, // Attack
        0.4621f, // Release
        0.5000f, // Input Gain
        1.0000f, // Mix
        0.5000f, // Output Gain
        0.0f, // Mode
        0.0f, // FilterType
        1.0f, // Lookahead
        0.0f, // Audition / Solo
        0.0f  // Bypass
    };

    double sampleRate = 48000.0;
    float envelopeDb = 0.0f;
    float currentGrDb = 0.0f;
    Biquad sidechainFilter;
    Biquad dynamicEq;

    // Lookahead ring buffer (up to 4096 samples)
    std::vector<float> delayL = std::vector<float>(4096, 0.0f);
    std::vector<float> delayR = std::vector<float>(4096, 0.0f);
    size_t delayWritePos = 0;

    // Native Win32 Editor state
    HWND hwnd = nullptr;
    ERect editorRect{0, 0, 390, 760};
    int draggingKnob = -1;
    int dragStartY = 0;
    float dragStartVal = 0.0f;

    explicit MBMDynamicDSPlugin(audioMasterCallback cb) : host(cb) {
        std::memset(&effect, 0, sizeof(effect));
        effect.magic = kEffectMagic;
        effect.dispatcher = &dispatcherStatic;
        effect.process = &processStatic;
        effect.processReplacing = &processStatic;
        effect.setParameter = &setParamStatic;
        effect.getParameter = &getParamStatic;
        effect.numPrograms = 1;
        effect.numParams = kNumParams;
        effect.numInputs = 2;
        effect.numOutputs = 2;
        effect.flags = effFlagsHasEditor | effFlagsCanReplacing;
        effect.object = this;
        effect.uniqueID = 0x4D424453; // 'MBDS'
        effect.version = 1000;
        updateFilters();
    }

    float getThresholdDb() const { return -48.0f + params[kThreshold] * 48.0f; }
    float getRangeDb() const     { return params[kRange] * 24.0f; }
    float getRatio() const       { return 1.0f + params[kRatio] * 9.0f; }
    float getFreqHz() const      { return 1500.0f * std::pow(16000.0f / 1500.0f, params[kFrequency]); }
    float getQ() const           { return 0.4f + params[kBandwidth] * 5.6f; }
    float getAttackMs() const    { return 0.1f * std::pow(50.0f / 0.1f, params[kAttack]); }
    float getReleaseMs() const   { return 10.0f * std::pow(400.0f / 10.0f, params[kRelease]); }
    float getInputDb() const     { return -12.0f + params[kInputGain] * 24.0f; }
    float getMix() const         { return params[kMix]; }
    float getOutputDb() const    { return -12.0f + params[kOutputGain] * 24.0f; }
    bool isWideband() const      { return params[kMode] > 0.5f; }
    bool isShelf() const         { return params[kFilterType] > 0.5f; }
    bool isLookahead() const     { return params[kLookahead] > 0.5f; }
    bool isAudition() const      { return params[kAudition] > 0.5f; }
    bool isBypassed() const      { return params[kBypass] > 0.5f; }

    void updateFilters() {
        if (isShelf()) {
            sidechainFilter.setHighPass(sampleRate, getFreqHz(), std::max(0.5f, getQ() * 0.45f));
            dynamicEq.setHighShelf(sampleRate, getFreqHz(), getQ(), -envelopeDb);
        } else {
            sidechainFilter.setBandPass(sampleRate, getFreqHz(), getQ());
            dynamicEq.setPeaking(sampleRate, getFreqHz(), getQ(), -envelopeDb);
        }
    }

    void processBlock(float** inputs, float** outputs, int32_t frames) {
        if (isBypassed()) {
            currentGrDb = 0.0f;
            for (int32_t i = 0; i < frames; ++i) {
                outputs[0][i] = inputs[0][i];
                outputs[1][i] = inputs[1][i];
            }
            return;
        }

        const float inGain = dbToGain(getInputDb());
        const float outGain = dbToGain(getOutputDb());
        const float mix = getMix();
        const float thresh = getThresholdDb();
        const float range = getRangeDb();
        const float ratio = std::max(1.0f, getRatio());
        const float slope = 1.0f - 1.0f / ratio;
        const float attCoeff = std::exp(-1.0f / (static_cast<float>(sampleRate) * (getAttackMs() * 0.001f)));
        const float relCoeff = std::exp(-1.0f / (static_cast<float>(sampleRate) * (getReleaseMs() * 0.001f)));
        const float freq = getFreqHz();
        const float q = getQ();
        const bool shelf = isShelf();
        const bool wide = isWideband();
        const bool audition = isAudition();
        const size_t delaySamples = isLookahead() ? std::min<size_t>(2048, static_cast<size_t>(sampleRate * 0.0025)) : 0;

        if (shelf)
            sidechainFilter.setHighPass(sampleRate, freq, std::max(0.5f, q * 0.45f));
        else
            sidechainFilter.setBandPass(sampleRate, freq, q);

        for (int32_t i = 0; i < frames; ++i) {
            float inL = inputs[0][i] * inGain;
            float inR = inputs[1][i] * inGain;

            float scL = sidechainFilter.process(inL, 0);
            float scR = sidechainFilter.process(inR, 1);

            if (audition) {
                outputs[0][i] = scL * 1.35f * outGain;
                outputs[1][i] = scR * 1.35f * outGain;
                continue;
            }

            delayL[delayWritePos] = inL;
            delayR[delayWritePos] = inR;
            size_t readPos = (delayWritePos + 4096 - delaySamples) & 4095;
            float dryL = delayL[readPos];
            float dryR = delayR[readPos];
            delayWritePos = (delayWritePos + 1) & 4095;

            float peak = std::max(std::abs(scL), std::abs(scR));
            float scDb = gainToDb(peak);

            float targetGr = 0.0f;
            if (scDb > thresh - 1.5f) {
                if (scDb < thresh + 1.5f) {
                    float d = scDb - thresh + 1.5f;
                    targetGr = slope * ((d * d) / 6.0f);
                } else {
                    targetGr = (scDb - thresh) * slope;
                }
            }
            targetGr = std::min(range, std::max(0.0f, targetGr));

            float coeff = (targetGr > envelopeDb) ? attCoeff : relCoeff;
            envelopeDb = targetGr + (envelopeDb - targetGr) * coeff;

            if (wide) {
                float g = dbToGain(-envelopeDb);
                float wetL = dryL * g;
                float wetR = dryR * g;
                outputs[0][i] = (wetL * mix + dryL * (1.0f - mix)) * outGain;
                outputs[1][i] = (wetR * mix + dryR * (1.0f - mix)) * outGain;
            } else {
                if ((i & 15) == 0) {
                    if (shelf)
                        dynamicEq.setHighShelf(sampleRate, freq, q, -envelopeDb);
                    else
                        dynamicEq.setPeaking(sampleRate, freq, q, -envelopeDb);
                }
                float wetL = dynamicEq.process(dryL, 0);
                float wetR = dynamicEq.process(dryR, 1);
                outputs[0][i] = (wetL * mix + dryL * (1.0f - mix)) * outGain;
                outputs[1][i] = (wetR * mix + dryR * (1.0f - mix)) * outGain;
            }
        }
        currentGrDb = envelopeDb;
    }

    static const char* paramName(int32_t idx) {
        static const char* names[kNumParams] = {
            "Threshold", "Range", "Ratio", "Freq", "Q",
            "Attack", "Release", "Input", "Mix", "Output",
            "Mode", "Filter", "Lookahead", "Audition", "Bypass"
        };
        return (idx >= 0 && idx < kNumParams) ? names[idx] : "";
    }

    static const char* paramLabel(int32_t idx) {
        switch (idx) {
            case kThreshold: case kRange: case kInputGain: case kOutputGain: return "dB";
            case kFrequency: return "Hz";
            case kAttack: case kRelease: return "ms";
            case kMix: return "%";
            case kRatio: return ":1";
            default: return "";
        }
    }

    void formatParamValue(int32_t idx, char* out) const {
        switch (idx) {
            case kThreshold:  std::snprintf(out, 24, "%.1f dB", getThresholdDb()); break;
            case kRange:      std::snprintf(out, 24, "%.1f dB", getRangeDb()); break;
            case kRatio:      std::snprintf(out, 24, "%.1f:1", getRatio()); break;
            case kFrequency:  std::snprintf(out, 24, "%.2f kHz", getFreqHz() / 1000.0f); break;
            case kBandwidth:  std::snprintf(out, 24, "%.2f", getQ()); break;
            case kAttack:     std::snprintf(out, 24, "%.1f ms", getAttackMs()); break;
            case kRelease:    std::snprintf(out, 24, "%.0f ms", getReleaseMs()); break;
            case kInputGain:  std::snprintf(out, 24, "%+.1f dB", getInputDb()); break;
            case kMix:        std::snprintf(out, 24, "%.0f%%", getMix() * 100.0f); break;
            case kOutputGain: std::snprintf(out, 24, "%+.1f dB", getOutputDb()); break;
            case kMode:       std::snprintf(out, 24, "%s", isWideband() ? "Wide" : "Split"); break;
            case kFilterType: std::snprintf(out, 24, "%s", isShelf() ? "Shelf" : "Bell"); break;
            case kLookahead:  std::snprintf(out, 24, "%s", isLookahead() ? "On" : "Off"); break;
            case kAudition:   std::snprintf(out, 24, "%s", isAudition() ? "On" : "Off"); break;
            case kBypass:     std::snprintf(out, 24, "%s", isBypassed() ? "Bypass" : "Active"); break;
            default: out[0] = 0; break;
        }
    }

    void drawTogglePill(HDC hdc, int x, int y, int w, int h, const char* txt, bool active, COLORREF activeColor) {
        RECT r{x, y, x + w, y + h};
        HBRUSH b = CreateSolidBrush(active ? activeColor : RGB(24, 28, 36));
        HPEN p = CreatePen(PS_SOLID, 1, active ? activeColor : RGB(45, 52, 66));
        SelectObject(hdc, b);
        SelectObject(hdc, p);
        RoundRect(hdc, r.left, r.top, r.right, r.bottom, 6, 6);
        DeleteObject(b);
        DeleteObject(p);
        SetTextColor(hdc, active ? RGB(10, 12, 16) : RGB(180, 186, 198));
        DrawTextA(hdc, txt, -1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    }

    void drawEditor(HDC screenHdc) {
        const int W = 760, H = 390;
        HDC hdc = CreateCompatibleDC(screenHdc);
        HBITMAP memBmp = CreateCompatibleBitmap(screenHdc, W, H);
        HGDIOBJ oldBmp = SelectObject(hdc, memBmp);

        RECT r{0, 0, W, H};
        HBRUSH bg = CreateSolidBrush(RGB(19, 21, 27));
        FillRect(hdc, &r, bg);
        DeleteObject(bg);

        // Top Header Bar
        RECT hdr{0, 0, W, 52};
        HBRUSH hbr = CreateSolidBrush(RGB(13, 15, 20));
        FillRect(hdc, &hdr, hbr);
        DeleteObject(hbr);

        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(245, 158, 11));
        HFONT titleFont = CreateFontA(20, 0, 0, 0, FW_BOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
        HGDIOBJ oldF = SelectObject(hdc, titleFont);
        TextOutA(hdc, 20, 15, "MBM DYNAMIC DS   |   SIGNATURE BY MBM", 39);
        SelectObject(hdc, oldF);
        DeleteObject(titleFont);

        HFONT btnFont = CreateFontA(13, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, "Segoe UI");
        SelectObject(hdc, btnFont);
        drawTogglePill(hdc, 430, 14, 72, 24, isWideband() ? "WIDE" : "SPLIT", true, RGB(245, 158, 11));
        drawTogglePill(hdc, 510, 14, 68, 24, isShelf() ? "SHELF" : "BELL", true, RGB(6, 182, 212));
        drawTogglePill(hdc, 586, 14, 76, 24, "LOOKAHEAD", isLookahead(), RGB(6, 182, 212));
        drawTogglePill(hdc, 670, 14, 70, 24, isBypassed() ? "BYPASS" : "ATIVO", !isBypassed(), RGB(16, 185, 129));

        // Gain Reduction Meter
        RECT grBg{20, 64, 740, 88};
        HBRUSH grBrushBg = CreateSolidBrush(RGB(10, 12, 16));
        FillRect(hdc, &grBg, grBrushBg);
        DeleteObject(grBrushBg);

        int grW = static_cast<int>(std::min(1.0f, currentGrDb / 24.0f) * 716.0f);
        if (grW > 0 && !isBypassed()) {
            RECT grFill{22, 66, 22 + grW, 86};
            HBRUSH grB = CreateSolidBrush(RGB(245, 158, 11));
            FillRect(hdc, &grFill, grB);
            DeleteObject(grB);
        }

        char grText[56];
        std::snprintf(grText, sizeof(grText), "GAIN REDUCTION: -%.1f dB   |   FL STUDIO VST2", currentGrDb);
        SetTextColor(hdc, RGB(229, 231, 235));
        TextOutA(hdc, 30, 68, grText, static_cast<int>(std::strlen(grText)));

        // 10 Rotary Knobs (2 rows x 5 cols)
        for (int i = 0; i < 10; ++i) {
            int col = i % 5;
            int row = i / 5;
            int cx = 86 + col * 147;
            int cy = 158 + row * 126;
            int rad = 28;

            HBRUSH kBrush = CreateSolidBrush(RGB(34, 38, 48));
            HPEN kPen = CreatePen(PS_SOLID, 2, (i == 3 || i == 4) ? RGB(6, 182, 212) : RGB(245, 158, 11));
            SelectObject(hdc, kBrush);
            SelectObject(hdc, kPen);
            Ellipse(hdc, cx - rad, cy - rad, cx + rad, cy + rad);
            DeleteObject(kBrush);
            DeleteObject(kPen);

            float angleDeg = -135.0f + params[i] * 270.0f;
            float angleRad = (angleDeg - 90.0f) * (kPi / 180.0f);
            int px = cx + static_cast<int>(std::cos(angleRad) * (rad - 5));
            int py = cy + static_cast<int>(std::sin(angleRad) * (rad - 5));

            HPEN pPen = CreatePen(PS_SOLID, 3, RGB(253, 230, 138));
            SelectObject(hdc, pPen);
            MoveToEx(hdc, cx, cy, nullptr);
            LineTo(hdc, px, py);
            DeleteObject(pPen);

            SetTextColor(hdc, RGB(156, 163, 175));
            RECT lr{cx - 55, cy - rad - 20, cx + 55, cy - rad - 2};
            DrawTextA(hdc, paramName(i), -1, &lr, DT_CENTER | DT_SINGLELINE);

            char valBuf[24];
            formatParamValue(i, valBuf);
            SetTextColor(hdc, RGB(229, 231, 235));
            RECT vr{cx - 55, cy + rad + 4, cx + 55, cy + rad + 22};
            DrawTextA(hdc, valBuf, -1, &vr, DT_CENTER | DT_SINGLELINE);
        }
        DeleteObject(btnFont);

        BitBlt(screenHdc, 0, 0, W, H, hdc, 0, 0, SRCCOPY);
        SelectObject(hdc, oldBmp);
        DeleteObject(memBmp);
        DeleteDC(hdc);
    }

    static LRESULT CALLBACK wndProc(HWND h, UINT msg, WPARAM wParam, LPARAM lParam) {
        auto* self = reinterpret_cast<MBMDynamicDSPlugin*>(GetWindowLongPtrA(h, GWLP_USERDATA));
        if (!self) return DefWindowProcA(h, msg, wParam, lParam);

        switch (msg) {
            case WM_ERASEBKGND:
                return 1;
            case WM_PAINT: {
                PAINTSTRUCT ps;
                HDC hdc = BeginPaint(h, &ps);
                self->drawEditor(hdc);
                EndPaint(h, &ps);
                return 0;
            }
            case WM_LBUTTONDOWN: {
                int mx = static_cast<int>(static_cast<short>(LOWORD(lParam)));
                int my = static_cast<int>(static_cast<short>(HIWORD(lParam)));
                // Check header toggles
                if (my >= 14 && my <= 38) {
                    int toggleParam = -1;
                    if (mx >= 430 && mx <= 502) toggleParam = kMode;
                    else if (mx >= 510 && mx <= 578) toggleParam = kFilterType;
                    else if (mx >= 586 && mx <= 662) toggleParam = kLookahead;
                    else if (mx >= 670 && mx <= 740) toggleParam = kBypass;
                    if (toggleParam >= 0) {
                        float next = self->params[toggleParam] > 0.5f ? 0.0f : 1.0f;
                        self->params[toggleParam] = next;
                        if (self->host)
                            self->host(&self->effect, audioMasterAutomate, toggleParam, 0, nullptr, next);
                        InvalidateRect(h, nullptr, FALSE);
                        return 0;
                    }
                }
                // Check 10 rotary knobs
                for (int i = 0; i < 10; ++i) {
                    int cx = 86 + (i % 5) * 147;
                    int cy = 158 + (i / 5) * 126;
                    if ((mx - cx) * (mx - cx) + (my - cy) * (my - cy) <= 34 * 34) {
                        self->draggingKnob = i;
                        self->dragStartY = my;
                        self->dragStartVal = self->params[i];
                        SetCapture(h);
                        break;
                    }
                }
                return 0;
            }
            case WM_MOUSEMOVE: {
                if (self->draggingKnob >= 0) {
                    int my = static_cast<int>(static_cast<short>(HIWORD(lParam)));
                    float next = std::min(1.0f, std::max(0.0f, self->dragStartVal + (self->dragStartY - my) / 140.0f));
                    self->params[self->draggingKnob] = next;
                    if (self->host)
                        self->host(&self->effect, audioMasterAutomate, self->draggingKnob, 0, nullptr, next);
                    InvalidateRect(h, nullptr, FALSE);
                }
                return 0;
            }
            case WM_LBUTTONUP: {
                if (self->draggingKnob >= 0) {
                    self->draggingKnob = -1;
                    ReleaseCapture();
                }
                return 0;
            }
        }
        return DefWindowProcA(h, msg, wParam, lParam);
    }

    static intptr_t VSTCALLBACK dispatcherStatic(AEffect* e, int32_t op, int32_t idx, intptr_t val, void* ptr, float opt) {
        auto* self = static_cast<MBMDynamicDSPlugin*>(e->object);
        switch (op) {
            case effClose:
                delete self;
                return 1;
            case effSetSampleRate:
                self->sampleRate = (opt > 1000.0f) ? static_cast<double>(opt) : 48000.0;
                self->updateFilters();
                return 1;
            case effMainsChanged:
                if (val == 0) {
                    self->sidechainFilter.reset();
                    self->dynamicEq.reset();
                    std::fill(self->delayL.begin(), self->delayL.end(), 0.0f);
                    std::fill(self->delayR.begin(), self->delayR.end(), 0.0f);
                }
                return 1;
            case effGetPlugCategory:
                return kPlugCategEffect;
            case effGetEffectName:
            case effGetProductString:
                std::strncpy(static_cast<char*>(ptr), "MBM Dynamic DS", 31);
                return 1;
            case effGetVendorString:
                std::strncpy(static_cast<char*>(ptr), "MBM Audio Labs", 63);
                return 1;
            case effGetVendorVersion:
                return 1000;
            case effGetVstVersion:
                return 2400;
            case effGetParamName:
                std::strncpy(static_cast<char*>(ptr), paramName(idx), 15);
                return 1;
            case effGetParamLabel:
                std::strncpy(static_cast<char*>(ptr), paramLabel(idx), 7);
                return 1;
            case effGetParamDisplay:
                self->formatParamValue(idx, static_cast<char*>(ptr));
                return 1;
            case effEditGetRect:
                *static_cast<ERect**>(ptr) = &self->editorRect;
                return 1;
            case effEditOpen: {
                static bool registered = false;
                HINSTANCE hInst = g_hInstance ? g_hInstance : GetModuleHandleA(nullptr);
                if (!registered) {
                    WNDCLASSA wc{};
                    wc.lpfnWndProc = wndProc;
                    wc.hInstance = hInst;
                    wc.lpszClassName = "MBMDynamicDSClass_v1";
                    wc.hCursor = LoadCursorA(nullptr, IDC_ARROW);
                    RegisterClassA(&wc);
                    registered = true;
                }
                self->hwnd = CreateWindowA("MBMDynamicDSClass_v1", "MBM Dynamic DS", WS_CHILD | WS_VISIBLE,
                                           0, 0, 760, 390, static_cast<HWND>(ptr), nullptr, hInst, nullptr);
                SetWindowLongPtrA(self->hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
                return 1;
            }
            case effEditClose:
                if (self->hwnd) { DestroyWindow(self->hwnd); self->hwnd = nullptr; }
                return 1;
            case effEditIdle:
                if (self->hwnd) InvalidateRect(self->hwnd, nullptr, FALSE);
                return 1;
            case effCanDo:
                return 1;
        }
        return 0;
    }

    static void VSTCALLBACK processStatic(AEffect* e, float** in, float** out, int32_t frames) {
        static_cast<MBMDynamicDSPlugin*>(e->object)->processBlock(in, out, frames);
    }

    static void VSTCALLBACK setParamStatic(AEffect* e, int32_t idx, float val) {
        auto* self = static_cast<MBMDynamicDSPlugin*>(e->object);
        if (idx >= 0 && idx < kNumParams) {
            self->params[idx] = std::min(1.0f, std::max(0.0f, val));
            if (self->hwnd) InvalidateRect(self->hwnd, nullptr, FALSE);
        }
    }

    static float VSTCALLBACK getParamStatic(AEffect* e, int32_t idx) {
        auto* self = static_cast<MBMDynamicDSPlugin*>(e->object);
        return (idx >= 0 && idx < kNumParams) ? self->params[idx] : 0.0f;
    }
};
} // namespace

VST_EXPORT AEffect* VSTPluginMain(audioMasterCallback audioMaster) {
    if (audioMaster && !audioMaster(nullptr, audioMasterVersion, 0, 0, nullptr, 0))
        return nullptr;
    auto* plugin = new MBMDynamicDSPlugin(audioMaster);
    return &plugin->effect;
}

VST_EXPORT AEffect* main(audioMasterCallback audioMaster) {
    return VSTPluginMain(audioMaster);
}
