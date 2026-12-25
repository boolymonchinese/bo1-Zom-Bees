// Android build replacement for src/win32/win_voice.cpp.
//
// Voice chat is not supported: no microphone is opened (the app asks for no permission) and incoming voice packets are
// dropped. Solo Zombies does not need it. The dvars are still registered so menus that read them keep working.
#include <win32/win_voice.h>

#include <live/live_sessions_win.h>
#include <universal/dvar.h>

#include "../app/src/main/cpp/bo1/log.h"

float voice_current_scaler = 1.0f;  // read by groupvoice/record.cpp

bool __cdecl Voice_Init()
{
    _Dvar_RegisterBool("winvoice_mic_mute", 1, 1u, "Mute the microphone");
    _Dvar_RegisterFloat("winvoice_mic_reclevel", 65535.0, 0.0, 65535.0, 1u, "Microphone recording level");
    _Dvar_RegisterBool("winvoice_save_voice", 0, 1u, "Write voice data to a file");
    _Dvar_RegisterFloat("winvoice_mic_scaler", 1.0, 0.25, 2.0, 1u, "Microphone scaler value");
    BO1_LOGI("voice", "voice chat is not supported on Android");
    return false;  // the Windows version also returns false
}

void __cdecl Voice_StopClientSamples() {}
void __cdecl Voice_Shutdown() {}
double __cdecl Voice_GetVoiceLevel() { return 0.0; }
void __cdecl Voice_Playback() {}
int __cdecl Voice_GetLocalVoiceData() { return 0; }
void __cdecl Voice_IncomingVoiceData(unsigned __int8, unsigned __int8 *, int) {}
bool __cdecl Voice_IsClientTalking(unsigned int) { return false; }
char __cdecl Voice_StartRecording() { return 0; }
char __cdecl Voice_StopRecording() { return 0; }

// Not voice related, but defined in win_voice.cpp.
int __cdecl Live_GetClientNumForXuid(const SessionData_s *session, unsigned __int64 xuid)
{
    return Session_FindRegisteredUser(session, xuid);
}
