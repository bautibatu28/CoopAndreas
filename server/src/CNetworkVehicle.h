#pragma once

#include <iostream>
#include <vector>
#include <algorithm>

#include "CVector.h"
#include "CNetworkPlayerManager.h"
#include <CDamageManager.h>
#include <network/packets/players.h>
#include <network/packets/vehicles.h>

class CNetworkVehicle
{
public:
    CNetworkVehicle(vehicleid_t vehicleid, unsigned short model, CVector pos, float rot);

    vehicleid_t m_vehicleId;
    CNetworkPlayer* m_pSyncer = nullptr;
    unsigned short m_nModelId;
    CVector m_vecPosition;
    CVector m_vecRotation;  // where its front points to
    CVector m_vecVelocity;
    CNetworkPlayer* m_pPlayers[8] = {nullptr};
    unsigned char m_nPrimaryColor = 0;
    unsigned char m_nSecondaryColor = 0;
    CDamageManager m_damageManager{};
    bool m_bHasDamage = false;  // somebody has sent it
    std::vector<int> m_pComponents;
    uint8_t m_nCreatedBy = 0;
    bool m_bUsedByPed = false;
    vehicleid_t m_trailerId{};
    bool m_bIsTrain = false;
    Packets::Vehicles::STrainSnapshot m_train{};
    uint8_t m_nRadioStation = 0;  // 0 - nobody has announced it yet
    uint32_t m_nRadioRevision = 0;

    void ReassignSyncer(CNetworkPlayer* newSyncer);
    void SetOccupant(int8_t seatid, CNetworkPlayer* player);
    CNetworkPlayer* GetAnyOccupant() const;
    float GetHeading() const;

    ~CNetworkVehicle() {}
};