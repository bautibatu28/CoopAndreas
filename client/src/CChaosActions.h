#pragma once

#include "network/packets/chaos.h"

// What a player does in the chaos mode and everybody has to see
class CChaosActions
{
public:
    // it is done by whoever moves the vehicle
    static void PushVehicle(CVehicle* pVehicle, const CVector& speed, const CVector& turn);
    static void Explode(const CVector& position);
    static void ExplodeVehicle(CVehicle* pVehicle);
    static void OnMissionFailed();  // of the host, somebody laughs at everybody

    static void HandlePacket(const Packets::Chaos::ChaosAction& packet);

    // the most wanted level is put back when nobody looks for the player anymore
    static void SetWanted(int level);
    static void Process();
};
