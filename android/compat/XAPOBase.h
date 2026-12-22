// XAPO base class (XAudio2 audio processing objects), declarations as in the DirectX SDK (June 2010) XAPOBase.h.
//
// The game's DSP effects (reverb, master EQ/limiter, "no voice" bus) derive from CXAPOBase and are driven through
// IXAPO::Process by the XAudio2 engine. On Android that engine is implemented by android/audio (software mixer + AAudio);
// this header only has to give the effects the interface they were written against.
#pragma once

#include <XAudio2.h>

#ifndef _CLSID_DEFINED
#define _CLSID_DEFINED
typedef GUID CLSID;
#endif

#ifndef XAPO_BUFFER_SILENT
typedef enum XAPO_BUFFER_FLAGS { XAPO_BUFFER_SILENT = 0, XAPO_BUFFER_VALID = 1 } XAPO_BUFFER_FLAGS;
#endif

#define XAPO_MIN_CHANNELS 1
#define XAPO_MAX_CHANNELS 64
#define XAPO_MIN_FRAMERATE 1000
#define XAPO_MAX_FRAMERATE 200000
#define XAPO_REGISTRATION_STRING_LENGTH 256

#define XAPO_FLAG_CHANNELS_MUST_MATCH 0x00000001
#define XAPO_FLAG_FRAMERATE_MUST_MATCH 0x00000002
#define XAPO_FLAG_BITSPERSAMPLE_MUST_MATCH 0x00000004
#define XAPO_FLAG_BUFFERCOUNT_MUST_MATCH 0x00000008
#define XAPO_FLAG_INPLACE_REQUIRED 0x00000020
#define XAPO_FLAG_INPLACE_SUPPORTED 0x00000010

#pragma pack(push, 1)
typedef struct XAPO_REGISTRATION_PROPERTIES {
    CLSID clsid;
    WCHAR FriendlyName[XAPO_REGISTRATION_STRING_LENGTH];
    WCHAR CopyrightInfo[XAPO_REGISTRATION_STRING_LENGTH];
    UINT32 MajorVersion;
    UINT32 MinorVersion;
    UINT32 Flags;
    UINT32 MinInputBufferCount;
    UINT32 MaxInputBufferCount;
    UINT32 MinOutputBufferCount;
    UINT32 MaxOutputBufferCount;
} XAPO_REGISTRATION_PROPERTIES;
#pragma pack(pop)

typedef struct XAPO_LOCKFORPROCESS_BUFFER_PARAMETERS {
    const WAVEFORMATEX* pFormat;
    UINT32 MaxFrameCount;
} XAPO_LOCKFORPROCESS_BUFFER_PARAMETERS;

typedef struct XAPO_PROCESS_BUFFER_PARAMETERS {
    void* pBuffer;
    XAPO_BUFFER_FLAGS BufferFlags;
    UINT32 ValidFrameCount;
} XAPO_PROCESS_BUFFER_PARAMETERS;

// IXAPO. The method order is the COM vtable order the engine relies on.
struct IXAPO : public IUnknown {
    virtual HRESULT STDMETHODCALLTYPE GetRegistrationProperties(XAPO_REGISTRATION_PROPERTIES** ppRegistrationProperties) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsInputFormatSupported(const WAVEFORMATEX* pOutputFormat, const WAVEFORMATEX* pRequestedInputFormat,
                                                             WAVEFORMATEX** ppSupportedInputFormat) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsOutputFormatSupported(const WAVEFORMATEX* pInputFormat, const WAVEFORMATEX* pRequestedOutputFormat,
                                                              WAVEFORMATEX** ppSupportedOutputFormat) = 0;
    virtual HRESULT STDMETHODCALLTYPE Initialize(const void* pData, UINT32 DataByteSize) = 0;
    virtual void STDMETHODCALLTYPE Reset() = 0;
    virtual HRESULT STDMETHODCALLTYPE LockForProcess(UINT32 InputLockedParameterCount,
                                                     const XAPO_LOCKFORPROCESS_BUFFER_PARAMETERS* pInputLockedParameters,
                                                     UINT32 OutputLockedParameterCount,
                                                     const XAPO_LOCKFORPROCESS_BUFFER_PARAMETERS* pOutputLockedParameters) = 0;
    virtual void STDMETHODCALLTYPE UnlockForProcess() = 0;
    virtual void STDMETHODCALLTYPE Process(UINT32 InputProcessParameterCount, const XAPO_PROCESS_BUFFER_PARAMETERS* pInputProcessParameters,
                                           UINT32 OutputProcessParameterCount, XAPO_PROCESS_BUFFER_PARAMETERS* pOutputProcessParameters,
                                           BOOL IsEnabled) = 0;
    virtual UINT32 STDMETHODCALLTYPE CalcInputFrames(UINT32 OutputFrameCount) = 0;
    virtual UINT32 STDMETHODCALLTYPE CalcOutputFrames(UINT32 InputFrameCount) = 0;
};

struct IXAPOParameters : public IUnknown {
    virtual void STDMETHODCALLTYPE SetParameters(const void* pParameters, UINT32 ParameterByteSize) = 0;
    virtual void STDMETHODCALLTYPE GetParameters(void* pParameters, UINT32 ParameterByteSize) = 0;
};

// CXAPOBase: reference counting, registration data and format validation shared by all effects.
class CXAPOBase : public IXAPO {
public:
    explicit CXAPOBase(const XAPO_REGISTRATION_PROPERTIES* pRegProperties);
    virtual ~CXAPOBase();

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppInterface) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;

    HRESULT STDMETHODCALLTYPE GetRegistrationProperties(XAPO_REGISTRATION_PROPERTIES** ppRegistrationProperties) override;
    HRESULT STDMETHODCALLTYPE IsInputFormatSupported(const WAVEFORMATEX* pOutputFormat, const WAVEFORMATEX* pRequestedInputFormat,
                                                     WAVEFORMATEX** ppSupportedInputFormat) override;
    HRESULT STDMETHODCALLTYPE IsOutputFormatSupported(const WAVEFORMATEX* pInputFormat, const WAVEFORMATEX* pRequestedOutputFormat,
                                                      WAVEFORMATEX** ppSupportedOutputFormat) override;
    HRESULT STDMETHODCALLTYPE Initialize(const void* pData, UINT32 DataByteSize) override;
    void STDMETHODCALLTYPE Reset() override;
    HRESULT STDMETHODCALLTYPE LockForProcess(UINT32 InputLockedParameterCount, const XAPO_LOCKFORPROCESS_BUFFER_PARAMETERS* pInputLockedParameters,
                                             UINT32 OutputLockedParameterCount,
                                             const XAPO_LOCKFORPROCESS_BUFFER_PARAMETERS* pOutputLockedParameters) override;
    void STDMETHODCALLTYPE UnlockForProcess() override;
    UINT32 STDMETHODCALLTYPE CalcInputFrames(UINT32 OutputFrameCount) override { return OutputFrameCount; }
    UINT32 STDMETHODCALLTYPE CalcOutputFrames(UINT32 InputFrameCount) override { return InputFrameCount; }

protected:
    const WAVEFORMATEX* GetInputFormat() { return m_pInputFormat; }
    const WAVEFORMATEX* GetOutputFormat() { return m_pOutputFormat; }
    HRESULT ValidateFormatDefault(WAVEFORMATEX* pFormat, BOOL fOverwrite);
    HRESULT ValidateFormatPair(const WAVEFORMATEX* pSupportedFormat, WAVEFORMATEX* pRequestedFormat, BOOL fOverwrite);
    void ProcessThru(void* pInputBuffer, FLOAT32* pvOutputBuffer, UINT32 FrameCount, WORD InputChannelCount, WORD OutputChannelCount, BOOL MixWithOutput);

    XAPO_REGISTRATION_PROPERTIES* m_pRegistrationProperties = nullptr;
    void* m_pfnMatrixMixFunction = nullptr;
    float* m_pfl32MatrixCoefficients = nullptr;
    UINT32 m_nSrcFormatType = 0;
    BOOL m_fIsScratchMixer = FALSE;
    const WAVEFORMATEX* m_pInputFormat = nullptr;
    const WAVEFORMATEX* m_pOutputFormat = nullptr;
    volatile LONG m_lReferenceCount = 1;
    BOOL m_fIsLocked = FALSE;
};
