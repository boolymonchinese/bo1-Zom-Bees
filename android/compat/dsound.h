// DirectSound, used only by voice chat (groupvoice). Voice chat is not supported on Android: the create functions
// report "no driver" (bo1/win32/audio_unavailable.cpp), which the engine handles by leaving voice chat off.
#pragma once
#include <windows.h>
#include "bo1_waveformat.h"

#define DS_OK 0
#define DSERR_NODRIVER ((HRESULT)0x88780078)
#define DSERR_INVALIDPARAM ((HRESULT)0x80070057)
#define DSERR_INVALIDCALL ((HRESULT)0x88780032)
#define DSERR_PRIOLEVELNEEDED ((HRESULT)0x88780046)
#define DSERR_BUFFERLOST ((HRESULT)0x88780096)
#define DSSCL_NORMAL 1
#define DSSCL_PRIORITY 2
#define DSBPLAY_LOOPING 0x00000001
#define DSBLOCK_ENTIREBUFFER 0x00000002
#define DSCBSTART_LOOPING 0x00000001
#define DSCBLOCK_ENTIREBUFFER 0x00000001

typedef struct _DSBUFFERDESC {
    DWORD dwSize, dwFlags, dwBufferBytes, dwReserved;
    LPWAVEFORMATEX lpwfxFormat;
    GUID guid3DAlgorithm;
} DSBUFFERDESC, *LPDSBUFFERDESC;

typedef struct _DSCBUFFERDESC {
    DWORD dwSize, dwFlags, dwBufferBytes, dwReserved;
    LPWAVEFORMATEX lpwfxFormat;
    DWORD dwFXCount;
    void *lpDSCFXDesc;
} DSCBUFFERDESC, *LPDSCBUFFERDESC;

struct IDirectSoundBuffer : public IUnknown {
    virtual HRESULT GetCurrentPosition(DWORD *play, DWORD *write) = 0;
    virtual HRESULT Lock(DWORD offset, DWORD bytes, void **p1, DWORD *n1, void **p2, DWORD *n2, DWORD flags) = 0;
    virtual HRESULT Play(DWORD reserved1, DWORD priority, DWORD flags) = 0;
    virtual HRESULT SetCurrentPosition(DWORD position) = 0;
    virtual HRESULT Stop() = 0;
    virtual HRESULT Unlock(void *p1, DWORD n1, void *p2, DWORD n2) = 0;
};
typedef IDirectSoundBuffer *LPDIRECTSOUNDBUFFER;

struct IDirectSound8 : public IUnknown {
    virtual HRESULT CreateSoundBuffer(const DSBUFFERDESC *desc, LPDIRECTSOUNDBUFFER *buffer, IUnknown *outer) = 0;
    virtual HRESULT SetCooperativeLevel(HWND window, DWORD level) = 0;
};
typedef IDirectSound8 *LPDIRECTSOUND8;

struct IDirectSoundCaptureBuffer : public IUnknown {
    virtual HRESULT GetCurrentPosition(DWORD *capture, DWORD *read) = 0;
    virtual HRESULT Lock(DWORD offset, DWORD bytes, void **p1, DWORD *n1, void **p2, DWORD *n2, DWORD flags) = 0;
    virtual HRESULT Start(DWORD flags) = 0;
    virtual HRESULT Stop() = 0;
    virtual HRESULT Unlock(void *p1, DWORD n1, void *p2, DWORD n2) = 0;
};
typedef IDirectSoundCaptureBuffer *LPDIRECTSOUNDCAPTUREBUFFER;

struct IDirectSoundCapture : public IUnknown {
    virtual HRESULT CreateCaptureBuffer(const DSCBUFFERDESC *desc, LPDIRECTSOUNDCAPTUREBUFFER *buffer,
                                        IUnknown *outer) = 0;
};
typedef IDirectSoundCapture *LPDIRECTSOUNDCAPTURE;

HRESULT DirectSoundCreate8(const GUID *device, LPDIRECTSOUND8 *out, IUnknown *outer);
HRESULT DirectSoundCaptureCreate(const GUID *device, LPDIRECTSOUNDCAPTURE *out, IUnknown *outer);
