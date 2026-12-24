/* Written by tools/gen_d3d_hooks.py from symbols/graphics.csv. Do not edit. */
#include "d3d_trace.h"

const D3DFunction d3d_functions[] = {
    { "D3DXGetErrorStringA", 3, 0, 0 },
    { "D3DXCreateTexture", 8, 0, 0 },
    { "D3DXCreateTextureFromFileInMemoryEx", 15, 0, 0 },
    { "XGBytesPerPixelFromFormat", 1, 0, 0 },
    { "XGSwizzleRect", 8, 0, 0 },
    { "XGSetTextureHeader", 9, 0, 0 },
    { "D3DDevice_SetRenderState_FogColor", 1, 0, 0 },
    { "D3DDevice_SetRenderState_CullMode", 1, 0, 0 },
    { "D3DDevice_SetRenderState_ZEnable", 1, 0, 0 },
    { "D3DDevice_SetRenderState_StencilEnable", 1, 0, 0 },
    { "D3DDevice_SetRenderState_StencilFail", 1, 0, 0 },
    { "D3DDevice_SetRenderState_YuvEnable", 1, 0, 0 },
    { "D3DDevice_SetRenderState_MultiSampleAntiAlias", 1, 0, 0 },
    { "D3DDevice_SetRenderState_FillMode", 1, 0, 0 },
    { "D3DDevice_SetRenderState_Simple", 0, 1, 1 },
    { "D3DDevice_SetTextureState_TexCoordIndex", 2, 0, 0 },
    { "D3DDevice_SetStreamSource", 3, 0, 0 },
    { "D3DDevice_CreateVertexShader", 4, 0, 0 },
    { "D3DDevice_DeleteVertexShader", 1, 0, 0 },
    { "D3DDevice_SetVertexShader", 1, 0, 0 },
    { "D3DDevice_SetVertexShaderConstant1", 0, 1, 1 },
    { "D3DDevice_SetVertexShaderConstant4", 0, 1, 1 },
    { "D3DDevice_SetVertexShaderConstantNotInline", 1, 1, 1 },
    { "D3DDevice_GetDisplayMode", 1, 0, 0 },
    { "D3DDevice_SetRenderTarget", 2, 0, 0 },
    { "D3DDevice_GetBackBuffer2", 1, 0, 0 },
    { "D3DDevice_SetGammaRamp", 2, 0, 0 },
    { "D3DDevice_GetDepthStencilSurface2", 0, 0, 0 },
    { "D3DDevice_SetViewport", 1, 0, 0 },
    { "D3DDevice_SetTexture", 2, 0, 0 },
    { "D3DDevice_SetPalette", 2, 0, 0 },
    { "D3DDevice_SetIndices", 2, 0, 0 },
    { "D3DDevice_Release", 0, 0, 0 },
    { "D3DDevice_BeginVisibilityTest", 0, 0, 0 },
    { "D3DDevice_EndVisibilityTest", 1, 0, 0 },
    { "D3DDevice_GetVisibilityTestResult", 3, 0, 0 },
    { "D3DDevice_SetSwapCallback", 1, 0, 0 },
    { "D3DDevice_CreateVertexBuffer2", 1, 0, 0 },
    { "D3DVertexBuffer_Lock2", 2, 0, 0 },
    { "D3DDevice_CreateIndexBuffer2", 1, 0, 0 },
    { "D3DDevice_CreatePalette2", 1, 0, 0 },
    { "D3DPalette_Lock2", 2, 0, 0 },
    { "D3DResource_Release", 1, 0, 0 },
    { "D3DDevice_Clear", 6, 0, 0 },
    { "D3DSurface_GetDesc", 2, 0, 0 },
    { "D3DSurface_LockRect", 4, 0, 0 },
    { "Direct3D_CreateDevice", 6, 0, 0 },
    { "D3DDevice_Swap", 1, 0, 0 },
    { "Direct3DCreate8", 1, 0, 0 },
    { "Direct3D_CheckDeviceFormat", 6, 0, 0 },
    { "Direct3D_GetDeviceCaps", 3, 0, 0 },
    { "D3DDevice_DrawVertices", 3, 0, 0 },
    { "D3DDevice_DrawIndexedVertices", 3, 0, 0 },
    { "D3DDevice_SetVertexData2f", 3, 0, 0 },
    { "D3DDevice_SetVertexData4f", 5, 0, 0 },
    { "D3DDevice_SetVertexData4ub", 5, 0, 0 },
    { "D3DDevice_Begin", 1, 0, 0 },
    { "D3DDevice_End", 0, 0, 0 },
    { "D3DDevice_CreateTexture2", 7, 0, 0 },
    { "D3DTexture_GetLevelDesc", 3, 0, 0 },
    { "D3DTexture_GetSurfaceLevel2", 2, 0, 0 },
    { "D3DTexture_LockRect", 5, 0, 0 },
    { "D3DDevice_CreatePixelShader", 2, 0, 0 },
    { "D3DDevice_SetPixelShader", 1, 0, 0 },
};
const int d3d_function_count = 64;

void sub_00171B80_enter(void) { D3DTrace_Call(0); }
void sub_001722D4_enter(void) { D3DTrace_Call(1); }
void sub_001725C4_enter(void) { D3DTrace_Call(2); }
void sub_0018EB98_enter(void) { D3DTrace_Call(3); }
void sub_0018F40A_enter(void) { D3DTrace_Call(4); }
void sub_0019048C_enter(void) { D3DTrace_Call(5); }
void sub_00193150_enter(void) { D3DTrace_Call(6); }
void sub_001931B0_enter(void) { D3DTrace_Call(7); }
void sub_001932D0_enter(void) { D3DTrace_Call(8); }
void sub_00193370_enter(void) { D3DTrace_Call(9); }
void sub_00193400_enter(void) { D3DTrace_Call(10); }
void sub_001935D0_enter(void) { D3DTrace_Call(11); }
void sub_00193880_enter(void) { D3DTrace_Call(12); }
void sub_00193A20_enter(void) { D3DTrace_Call(13); }
void sub_00193BC0_enter(void) { D3DTrace_Call(14); }
void sub_00193BF0_enter(void) { D3DTrace_Call(15); }
void sub_00194C30_enter(void) { D3DTrace_Call(16); }
void sub_001953D0_enter(void) { D3DTrace_Call(17); }
void sub_00195520_enter(void) { D3DTrace_Call(18); }
void sub_00195660_enter(void) { D3DTrace_Call(19); }
void sub_001957C0_enter(void) { D3DTrace_Call(20); }
void sub_00195820_enter(void) { D3DTrace_Call(21); }
void sub_001959B0_enter(void) { D3DTrace_Call(22); }
void sub_00195A50_enter(void) { D3DTrace_Call(23); }
void sub_00195B50_enter(void) { D3DTrace_Call(24); }
void sub_00195B70_enter(void) { D3DTrace_Call(25); }
void sub_00195BC0_enter(void) { D3DTrace_Call(26); }
void sub_00195C40_enter(void) { D3DTrace_Call(27); }
void sub_00195D90_enter(void) { D3DTrace_Call(28); }
void sub_00195F00_enter(void) { D3DTrace_Call(29); }
void sub_001960C0_enter(void) { D3DTrace_Call(30); }
void sub_00196160_enter(void) { D3DTrace_Call(31); }
void sub_001961F0_enter(void) { D3DTrace_Call(32); }
void sub_00196230_enter(void) { D3DTrace_Call(33); }
void sub_001962E0_enter(void) { D3DTrace_Call(34); }
void sub_00196350_enter(void) { D3DTrace_Call(35); }
void sub_001963F0_enter(void) { D3DTrace_Call(36); }
void sub_00196840_enter(void) { D3DTrace_Call(37); }
void sub_00196890_enter(void) { D3DTrace_Call(38); }
void sub_00196920_enter(void) { D3DTrace_Call(39); }
void sub_00196960_enter(void) { D3DTrace_Call(40); }
void sub_001969C0_enter(void) { D3DTrace_Call(41); }
void sub_00197CB0_enter(void) { D3DTrace_Call(42); }
void sub_001985B0_enter(void) { D3DTrace_Call(43); }
void sub_0019BBC0_enter(void) { D3DTrace_Call(44); }
void sub_0019BBE0_enter(void) { D3DTrace_Call(45); }
void sub_0019F1F0_enter(void) { D3DTrace_Call(46); }
void sub_001A02B0_enter(void) { D3DTrace_Call(47); }
void sub_001A0460_enter(void) { D3DTrace_Call(48); }
void sub_001A0470_enter(void) { D3DTrace_Call(49); }
void sub_001A04F0_enter(void) { D3DTrace_Call(50); }
void sub_001A0530_enter(void) { D3DTrace_Call(51); }
void sub_001A0600_enter(void) { D3DTrace_Call(52); }
void sub_001A08D0_enter(void) { D3DTrace_Call(53); }
void sub_001A0910_enter(void) { D3DTrace_Call(54); }
void sub_001A0980_enter(void) { D3DTrace_Call(55); }
void sub_001A09E0_enter(void) { D3DTrace_Call(56); }
void sub_001A0A20_enter(void) { D3DTrace_Call(57); }
void sub_001A0A70_enter(void) { D3DTrace_Call(58); }
void sub_001A0B40_enter(void) { D3DTrace_Call(59); }
void sub_001A0B60_enter(void) { D3DTrace_Call(60); }
void sub_001A0BB0_enter(void) { D3DTrace_Call(61); }
void sub_001A0BE0_enter(void) { D3DTrace_Call(62); }
void sub_001A0C30_enter(void) { D3DTrace_Call(63); }

/* the menus: a page being made, and a game mode starting */
#include "custom_tracks.h"
void sub_00037010_enter(void) { CustomTracks_Page(); }
void sub_0004FAD0_enter(void) { CustomTracks_PageMade(); }
void sub_000AC190_enter(void) { CustomTracks_OffRoute(); }
void sub_0011E860_enter(void) { CustomTracks_Mode(); }
void sub_000BBEE0_enter(void) { CustomTracks_BeforeRace(); }
void sub_00019100_enter(void) { CustomTracks_ObjectStretch(); }
#include "custom_records.h"
void sub_00012B50_enter(void) { CustomRecords_Serialize(); }
void sub_00014E40_enter(void) { CustomRecords_Serialize(); }
void sub_00017DF0_enter(void) { CustomRecords_Serialize(); }
void sub_00017BE0_enter(void) { CustomRecords_Serialize(); }
void sub_00012B10_enter(void) { CustomRecords_Reset(); }
void MenuGfx_Button(void);
void MenuGfx_AddChild(void);
void MenuGfx_Handler(void);
void MenuGfx_Factory(void);
void MenuGfx_Route(void);
void sub_000BCBD0_enter(void) { MenuGfx_Route(); }
void sub_00037920_enter(void) { MenuGfx_Factory(); }
void sub_00035E90_enter(void) { MenuGfx_Button(); }
void sub_0010FAA0_enter(void) { MenuGfx_AddChild(); }
void sub_000BA860_enter(void) { MenuGfx_Handler(); }
void Vehicles_Alloc(void);
void sub_0012B267_enter(void) { Vehicles_Alloc(); }
void Vehicles_FreePictures(void);
void Vehicles_RingCount(void);
void sub_00065030_enter(void) { Vehicles_FreePictures(); }
void sub_00039DA0_enter(void) { Vehicles_RingCount(); }
void Vehicles_CarouselCount(void);
void sub_00057B40_enter(void) { Vehicles_CarouselCount(); }
void Vehicles_Wheel(void);
void sub_000358B0_enter(void) { Vehicles_Wheel(); }
void Vehicles_LockedText(void);
void sub_0010FCF0_enter(void) { Vehicles_LockedText(); }
void Riders_PageInit(void);
void sub_0005F310_enter(void) { Riders_PageInit(); }
void Riders_RingAngle(void);
void Riders_RingPlace(void);
void sub_00038B20_enter(void) { Riders_RingAngle(); }
void sub_00038B90_enter(void) { Riders_RingPlace(); }
void sub_00038EA0_enter(void) { Riders_RingPlace(); }
void Riders_ProfilePage(void);
void Riders_ProfileChosen(void);
void sub_0005D4D0_enter(void) { Riders_ProfilePage(); }
void sub_000BB150_enter(void) { Riders_ProfileChosen(); }

/* the game's sound calls, for the project's mixer */
#include "audio_game.h"
void sub_0013EDD5_enter(void) { AudioGame_SetFormat(); }
void sub_0013F5A5_enter(void) { AudioGame_SetData(); }
void sub_0013EEE7_enter(void) { AudioGame_SetPlayRegion(); }
void sub_0013E2C9_enter(void) { AudioGame_SetLoopRegion(); }
void sub_0013E24D_enter(void) { AudioGame_Play(); }
void sub_0013E271_enter(void) { AudioGame_Stop(); }
void sub_0013E289_enter(void) { AudioGame_Stop(); }
void sub_0013E2AD_enter(void) { AudioGame_Pause(); }
void sub_0013E1F9_enter(void) { AudioGame_SetVolume(); }
void sub_0013E215_enter(void) { AudioGame_SetPitch(); }
void sub_0013E231_enter(void) { AudioGame_SetHeadroom(); }
void sub_0013EE39_enter(void) { AudioGame_SetMode(); }
void sub_0013EE15_enter(void) { AudioGame_SetMinDistance(); }
void sub_0013EDF1_enter(void) { AudioGame_SetMaxDistance(); }
void sub_0013EE59_enter(void) { AudioGame_SetPosition(); }
void sub_0013FAFF_enter(void) { AudioGame_StreamCreate(); }
void sub_000897C0_enter(void) { AudioGame_StreamPump(); }
void sub_000895C0_enter(void) { AudioGame_StreamPacket(); }
void sub_00089980_enter(void) { AudioGame_StreamNextSong(); }
void sub_0013E30A_enter(void) { AudioGame_StreamPitch(); }
void sub_00089130_enter(void) { AudioGame_StreamDestroy(); }

/* the game's music functions, for the log of how it chooses songs */
void MusicExtra_Race(void);
void Music_DebugSetup(void);
void sub_000B04C0_enter(void) { MusicExtra_Race(); Music_DebugSetup(); }
void Music_DebugStart(void);
void sub_000B0290_enter(void) { Music_DebugStart(); }
void Music_DebugStop(void);
void sub_000B03E0_enter(void) { Music_DebugStop(); }
void Music_DebugTrack(void);
void sub_000AE610_enter(void) { Music_DebugTrack(); }
void Music_DebugOpen(void);
void sub_00089C50_enter(void) { Music_DebugOpen(); }
void Music_DebugList(void);
void sub_000AE300_enter(void) { Music_DebugList(); }
