// Features that do not exist on Android. They fail with the error Windows uses for missing hardware.
#include <dsound.h>

HRESULT DirectSoundCreate8(const GUID*, LPDIRECTSOUND8* out, IUnknown*) {
    if (out)
        *out = nullptr;
    return DSERR_NODRIVER;
}

HRESULT DirectSoundCaptureCreate(const GUID*, LPDIRECTSOUNDCAPTURE* out, IUnknown*) {
    if (out)
        *out = nullptr;
    return DSERR_NODRIVER;
}
