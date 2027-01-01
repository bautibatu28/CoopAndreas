#include "stdafx.h"
#include "CrashfixHooks.h"

// TODO: find the cause of those crashes, cuz they dont appear in the vanilla game

// i hope it will work
void __declspec(naked) CVehicleAnimGroup__ComputeAnimDoorOffsets_Hook()
{
    __asm
    {
        // ensure door id < 16
        mov edx, [esp + 8] // get door id
        cmp edx, 16 // compare
        jb cont // if lower than 16, good, exit the hook 

        // zero if out of range
        mov edx, 0
        mov[esp + 8], edx

        cont:
        // code cave
        mov     edx, [esp + 8]
        lea     eax, [edx + edx * 2]

        push 0x6E3D17
        ret
    }
}

static void __declspec(naked) CAnimManager__BlendAnimation_Hook()
{
    __asm
    {
        mov eax, [esp + 4] // get RpClump*
        test eax, eax // check for nullptr

        jnz cont // jump if ok

        retn // exit if not ok

        cont:
        // code cave
        sub esp, 0x14
        mov ecx, [esp + 0x14 + 0x4]

        push 0x4D4617
        ret
    }
}

// RpAnimBlendClumpUpdateAnimations. When the only movement of somebody ends in this very frame, there is nothing to put into his bones,
// and the game doesn't look
struct SMovements
{
    int hasOffset;
    void* aNodes[12];  // the last one is null
};

static void __fastcall CAnimBlendClumpData__ForAllFrames_Hook(void* This, SKIP_EDX, void* pCallback, SMovements* pMovements)
{
    if (pMovements->aNodes[0])
    {
        plugin::CallMethod<0x4CF190, void*, void*, SMovements*>(This, pCallback, pMovements);
    }
}

void CrashfixHooks::InjectHooks()
{
    for (uintptr_t address : {0x4D3664, 0x4D367A, 0x4D36D0, 0x4D36EB, 0x4D3706})
    {
        patch::RedirectCall(address, CAnimBlendClumpData__ForAllFrames_Hook);
    }
    patch::RedirectJump(0x6E3D10, CVehicleAnimGroup__ComputeAnimDoorOffsets_Hook);
    patch::RedirectJump(0x4D4610, CAnimManager__BlendAnimation_Hook);

    // CBoat::PreRender: with the invisible cars cheat it draws the radar of some boats while there is no camera
    patch::SetUChar(0x6F14C1, 0xEB);
}
