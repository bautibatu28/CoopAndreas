#pragma once

#include <iterator>

// What has to be set to draw something of our own in the world, after the game has drawn everything. It is put back at the end
class C3dStates
{
public:
    C3dStates()
    {
        for (SState& state : m_aStates)
        {
            RwRenderStateGet(state.state, &state.pBefore);
            RwRenderStateSet(state.state, state.pWanted);
        }
    }

    ~C3dStates()
    {
        RwRenderStateSet(rwRENDERSTATETEXTURERASTER, nullptr);
        for (const SState& state : m_aStates)
        {
            RwRenderStateSet(state.state, state.pBefore);
        }
    }

    C3dStates(const C3dStates&) = delete;
    C3dStates& operator=(const C3dStates&) = delete;

private:
    struct SState
    {
        RwRenderState state;
        void* pWanted;
        void* pBefore;
    };
    SState m_aStates[8] = {{rwRENDERSTATEZTESTENABLE, reinterpret_cast<void*>(TRUE), reinterpret_cast<void*>(TRUE)},
        {rwRENDERSTATEZWRITEENABLE, reinterpret_cast<void*>(TRUE), reinterpret_cast<void*>(TRUE)},
        {rwRENDERSTATEVERTEXALPHAENABLE, reinterpret_cast<void*>(TRUE), reinterpret_cast<void*>(TRUE)},
        {rwRENDERSTATESRCBLEND, reinterpret_cast<void*>(rwBLENDSRCALPHA), reinterpret_cast<void*>(rwBLENDSRCALPHA)},
        {rwRENDERSTATEDESTBLEND, reinterpret_cast<void*>(rwBLENDINVSRCALPHA), reinterpret_cast<void*>(rwBLENDINVSRCALPHA)},
        {rwRENDERSTATECULLMODE, reinterpret_cast<void*>(rwCULLMODECULLNONE), reinterpret_cast<void*>(rwCULLMODECULLBACK)},
        {rwRENDERSTATETEXTUREFILTER, reinterpret_cast<void*>(rwFILTERLINEAR), reinterpret_cast<void*>(rwFILTERLINEAR)},
        {rwRENDERSTATETEXTUREADDRESS, reinterpret_cast<void*>(rwTEXTUREADDRESSCLAMP),
            reinterpret_cast<void*>(rwTEXTUREADDRESSWRAP)}};
};
