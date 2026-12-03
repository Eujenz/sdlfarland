/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Dev tool: measure what the default Windows playback device is actually rendering (WASAPI shared-mode loopback).
 * Used to prove that the game's music / SFX reach the speakers, not just that the API calls returned success.
 *
 *   gcc -O2 -o audio_loopback.exe tools/audio_loopback.c -lole32 -luuid
 *   audio_loopback.exe [seconds=10] [window_ms=500] [pid]
 *
 * With a pid the tool reads the per-process session meter of the default playback device instead (the peak the Windows mixer
 * sees from that process only), so other programs playing at the same time do not matter.
 *
 * Prints one line per window: peak and RMS in dBFS, then a summary line "LOOPBACK windows=N loud=M maxrms_db=X".
 * A window counts as "loud" when its RMS is above -60 dBFS. Exit code 0 = at least one loud window, 2 = silence. */
#define COBJMACROS
#include <audioclient.h>
#include <audiopolicy.h>
#include <math.h>
#include <mmdeviceapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <windows.h>

static const CLSID CLSID_MMDeviceEnumerator_ = {0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};
static const IID IID_IMMDeviceEnumerator_ = {0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}};
static const IID IID_IAudioClient_ = {0x1CB9AD4C, 0xDBFA, 0x4C32, {0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2}};
static const IID IID_IAudioCaptureClient_ = {0xC8ADBD64, 0xE71E, 0x48A0, {0xA4, 0xDE, 0x18, 0x5C, 0x39, 0x5C, 0xD3, 0x17}};

static const IID IID_IAudioSessionManager2_ = {0x77AA99A0, 0x1BD6, 0x484F, {0x8B, 0xC7, 0x2C, 0x65, 0x4C, 0x9A, 0x9B, 0x6F}};
static const IID IID_IAudioSessionControl2_ = {0xBFB7FF88, 0x7239, 0x4FC9, {0x8F, 0xA2, 0x07, 0xC9, 0x50, 0xBE, 0x9C, 0x6D}};
static const IID IID_IAudioMeterInformation_ = {0xC02216F6, 0x8C67, 0x4B5B, {0x9D, 0x00, 0xD0, 0x08, 0xE7, 0x3E, 0x00, 0x64}};

/* IAudioMeterInformation: declared by hand, the MinGW header only forward-declares it */
typedef struct MeterInfo MeterInfo;
typedef struct {
    HRESULT(STDMETHODCALLTYPE *QueryInterface)(MeterInfo *, REFIID, void **);
    ULONG(STDMETHODCALLTYPE *AddRef)(MeterInfo *);
    ULONG(STDMETHODCALLTYPE *Release)(MeterInfo *);
    HRESULT(STDMETHODCALLTYPE *GetPeakValue)(MeterInfo *, float *);
} MeterVtbl;
struct MeterInfo {
    const MeterVtbl *lpVtbl;
};

/* peak (0..1) over all sessions of process `pid` right now */
static float session_peak(IAudioSessionManager2 *mgr, DWORD pid)
{
    IAudioSessionEnumerator *se = NULL;
    float best = 0;
    int cnt = 0;
    if (FAILED(IAudioSessionManager2_GetSessionEnumerator(mgr, &se)))
        return 0;
    IAudioSessionEnumerator_GetCount(se, &cnt);
    for (int i = 0; i < cnt; i++) {
        IAudioSessionControl *c = NULL;
        IAudioSessionControl2 *c2 = NULL;
        MeterInfo *mi = NULL;
        DWORD p = 0;
        if (FAILED(IAudioSessionEnumerator_GetSession(se, i, &c)))
            continue;
        if (SUCCEEDED(IAudioSessionControl_QueryInterface(c, &IID_IAudioSessionControl2_, (void **)&c2))) {
            IAudioSessionControl2_GetProcessId(c2, &p);
            if (p == pid && SUCCEEDED(IAudioSessionControl_QueryInterface(c, &IID_IAudioMeterInformation_, (void **)&mi))) {
                float v = 0;
                mi->lpVtbl->GetPeakValue(mi, &v);
                if (v > best)
                    best = v;
                mi->lpVtbl->Release(mi);
            }
            IAudioSessionControl2_Release(c2);
        }
        IAudioSessionControl_Release(c);
    }
    IAudioSessionEnumerator_Release(se);
    return best;
}

static int run_session(int secs, int win_ms, DWORD pid)
{
    IMMDeviceEnumerator *en = NULL;
    IMMDevice *dev = NULL;
    IAudioSessionManager2 *mgr = NULL;
    if (FAILED(CoCreateInstance(&CLSID_MMDeviceEnumerator_, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator_, (void **)&en)) ||
        FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eConsole, &dev)) ||
        FAILED(IMMDevice_Activate(dev, &IID_IAudioSessionManager2_, CLSCTX_ALL, NULL, (void **)&mgr))) {
        fprintf(stderr, "SESSION init failed\n");
        return 1;
    }
    DWORD t0 = GetTickCount(), tw = t0;
    float peak = 0;
    int windows = 0, loud = 0;
    double maxdb = -200;
    while (GetTickCount() - t0 < (DWORD)secs * 1000) {
        Sleep(20);
        float v = session_peak(mgr, pid);
        if (v > peak)
            peak = v;
        if (GetTickCount() - tw >= (DWORD)win_ms) {
            double db = peak > 1e-6 ? 20 * log10(peak) : -200;
            printf("t=%5.1fs pid=%lu session peak=%7.1f dBFS\n", (GetTickCount() - t0) / 1000.0, (unsigned long)pid, db);
            windows++;
            if (db > -60)
                loud++;
            if (db > maxdb)
                maxdb = db;
            peak = 0;
            tw = GetTickCount();
        }
    }
    printf("LOOPBACK windows=%d loud=%d maxpeak_db=%.1f\n", windows, loud, maxdb);
    return loud ? 0 : 2;
}

int main(int argc, char **argv)
{
    int secs = argc > 1 ? atoi(argv[1]) : 10, win_ms = argc > 2 ? atoi(argv[2]) : 500;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (argc > 3)
        return run_session(secs, win_ms, (DWORD)atoi(argv[3]));
    IMMDeviceEnumerator *en = NULL;
    IMMDevice *dev = NULL;
    IAudioClient *ac = NULL;
    IAudioCaptureClient *cc = NULL;
    WAVEFORMATEX *wf = NULL;
    if (FAILED(CoCreateInstance(&CLSID_MMDeviceEnumerator_, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator_, (void **)&en)) ||
        FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(en, eRender, eConsole, &dev)) ||
        FAILED(IMMDevice_Activate(dev, &IID_IAudioClient_, CLSCTX_ALL, NULL, (void **)&ac)) ||
        FAILED(IAudioClient_GetMixFormat(ac, &wf)) ||
        FAILED(IAudioClient_Initialize(ac, AUDCLNT_SHAREMODE_SHARED, AUDCLNT_STREAMFLAGS_LOOPBACK, 10000000, 0, wf, NULL)) ||
        FAILED(IAudioClient_GetService(ac, &IID_IAudioCaptureClient_, (void **)&cc))) {
        fprintf(stderr, "LOOPBACK init failed\n");
        return 1;
    }
    int is_float = wf->wFormatTag == WAVE_FORMAT_IEEE_FLOAT ||
                   (wf->wFormatTag == WAVE_FORMAT_EXTENSIBLE && wf->wBitsPerSample == 32);
    int ch = wf->nChannels;
    IAudioClient_Start(ac);
    DWORD t0 = GetTickCount(), tw = t0;
    double sum = 0, peak = 0;
    unsigned long n = 0;
    int windows = 0, loud = 0;
    double maxdb = -200;
    while (GetTickCount() - t0 < (DWORD)secs * 1000) {
        Sleep(10);
        UINT32 pkt = 0;
        while (SUCCEEDED(IAudioCaptureClient_GetNextPacketSize(cc, &pkt)) && pkt) {
            BYTE *d;
            UINT32 fr;
            DWORD fl;
            if (FAILED(IAudioCaptureClient_GetBuffer(cc, &d, &fr, &fl, NULL, NULL)))
                break;
            if (!(fl & AUDCLNT_BUFFERFLAGS_SILENT))
                for (UINT32 i = 0; i < fr * (UINT32)ch; i++) {
                    double v = is_float ? ((float *)d)[i] : ((short *)d)[i] / 32768.0;
                    sum += v * v;
                    if (fabs(v) > peak)
                        peak = fabs(v);
                    n++;
                }
            else
                n += fr * ch;
            IAudioCaptureClient_ReleaseBuffer(cc, fr);
        }
        if (GetTickCount() - tw >= (DWORD)win_ms) {
            double rms = n ? sqrt(sum / n) : 0;
            double db = rms > 1e-9 ? 20 * log10(rms) : -200, pdb = peak > 1e-9 ? 20 * log10(peak) : -200;
            printf("t=%5.1fs peak=%7.1f dBFS rms=%7.1f dBFS\n", (GetTickCount() - t0) / 1000.0, pdb, db);
            windows++;
            if (db > -60)
                loud++;
            if (db > maxdb)
                maxdb = db;
            sum = peak = 0;
            n = 0;
            tw = GetTickCount();
        }
    }
    printf("LOOPBACK windows=%d loud=%d maxrms_db=%.1f\n", windows, loud, maxdb);
    IAudioClient_Stop(ac);
    return loud ? 0 : 2;
}
