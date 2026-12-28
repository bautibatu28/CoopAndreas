#pragma once

#include <string>
#include "network/packets/account.h"

class CNetworkPlayer;

// The money and the skills of the players, by their names, in cuentas.txt next to the server. Everybody begins with the same
// money when the server sees him for the first time. To begin again from zero, close the server and delete the file
class CAccounts
{
public:
    static void SendTo(CNetworkPlayer* pNetworkPlayer);
    static void Handle(const Packets::Players::PlayerAccount& packet, CNetworkPlayer* pNetworkPlayer);
    static void Process();  // writes the file from time to time
    static void Save();
};
