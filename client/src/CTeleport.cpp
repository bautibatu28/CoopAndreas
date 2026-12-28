#include "stdafx.h"
#include "CTeleport.h"
#include "CAutoCoop.h"
#include "CChaosAbduction.h"
#include "CChaosGames.h"
#include "CChaosHunt.h"
#include "CChaosPong.h"
#include "CChaosTools.h"
#include "CEmoteSync.h"
#include "CModLog.h"
#include "CSound.h"

using namespace ChaosTools;

static constexpr uint32_t PAUSE_MS = 3000;
static uint32_t nLastAt = 0;

static void Say(const std::string& text)
{ CChat::AddMessage("{8ad8ff}[TP] {ffffff}" + text); }

static std::string GetPlainName(const playerid_t& playerid)
{ return CUnicode::ConvertUtf16ToUtf8(GetName(playerid)); }

std::vector<playerid_t> CTeleport::GetOthers()
{
    std::vector<playerid_t> aIds = GetEverybody();
    aIds.erase(std::remove_if(aIds.begin(), aIds.end(), [](const playerid_t& id) { return IsMe(id); }), aIds.end());
    return aIds;
}

// nobody runs away from a mission or from a game
bool CTeleport::IsPossible()
{
    const char* pProblem = nullptr;
    CPlayerPed* pPed = GetPlayer();
    if (!CNetwork::m_bAuthenticated || !pPed)
    {
        pProblem = "Ahora no se puede";
    }
    else if (CTheScripts::IsPlayerOnAMission() || CCutsceneMgr::ms_running)
    {
        pProblem = "En las misiones no se puede";
    }
    else if (CChaosHunt::IsHappening())
    {
        pProblem = "Mientras hay alguien buscado no se puede";
    }
    else if (CChaosPong::IsPlaying() || CChaosGames::IsPlaying() || CChaosAbduction::IsHappening())
    {
        pProblem = "Primero termin\xC3\xA1 lo que est\xC3\xA1s haciendo";
    }
    else if (CGame::currArea != 0 || !IsOutside(pPed))
    {
        pProblem = "Sal\xC3\xAD a la calle primero";
    }
    else if (nLastAt != 0 && GetTickCount() - nLastAt < PAUSE_MS)
    {
        pProblem = "Esper\xC3\xA1 un poquito";
    }
    if (pProblem)
    {
        Say(pProblem);
        CSound::Play(SOUND_WRONG, 0.6f);
        return false;
    }
    return true;
}

void CTeleport::Move(const CVector& position, bool hasGround)
{
    CPlayerPed* pPed = GetPlayer();
    nLastAt = std::max<uint32_t>(GetTickCount(), 1);
    CEmoteSync::Stop();
    if (IsInVehicle(pPed))
    {
        const CVector now = pPed->GetPosition();
        Command<Commands::WARP_CHAR_FROM_CAR_TO_COORD>(CPools::GetPedRef(pPed), now.x, now.y, now.z + 1.5f);
    }
    Command<Commands::REQUEST_COLLISION>(position.x, position.y);
    Command<Commands::LOAD_SCENE>(position.x, position.y, position.z);
    Teleport(pPed, position);
    ProtectFromFall(hasGround ? 4000 : 9000);
    if (!hasGround)
    {
        GiveWeapon(pPed, WEAPON_PARACHUTE, 1);
    }
    CSound::Play(SOUND_GOOD, 0.7f);
}

void CTeleport::GoTo(const playerid_t& playerid)
{
    if (!IsPossible())
    {
        return;
    }
    CPlayerPed* pOther = IsMe(playerid) ? nullptr : FindPed(playerid);
    if (!pOther || !pOther->IsAlive())
    {
        Say("Ese jugador no est\xC3\xA1 o est\xC3\xA1 muerto");
        return;
    }
    if (!IsOutside(pOther))
    {
        Say(GetPlainName(playerid) + " est\xC3\xA1 adentro de un edificio, esper\xC3\xA1 a que salga");
        return;
    }
    CVector place = pOther->GetPosition();
    const CVector side = pOther->m_matrix->right;
    const float distance = IsInVehicle(pOther) ? 3.4f : 1.3f;
    place.x += side.x * distance;
    place.y += side.y * distance;
    place.z += 0.6f;
    Move(place, true);
    Say("Fuiste con " + GetPlainName(playerid));
    CModLog::Note("tp: a un jugador");
}

void CTeleport::GoToMark()
{
    if (!IsPossible())
    {
        return;
    }
    const int blip = FrontEndMenuManager.m_nTargetBlipIndex;
    const int index = blip != 0 ? CRadar::GetActualBlipArrayIndex(blip) : -1;
    if (index < 0)
    {
        Say("Primero pon\xC3\xA9 una marca en el mapa (Esc, Mapa, clic derecho)");
        return;
    }
    CVector place = CRadar::ms_RadarTrace[index].m_vecPos;
    // the ground is known only when that part of the city has been loaded
    Command<Commands::REQUEST_COLLISION>(place.x, place.y);
    Command<Commands::LOAD_SCENE>(place.x, place.y, 40.0f);
    bool isFound = false;
    float ground = CWorld::FindGroundZFor3DCoord(place.x, place.y, 900.0f, &isFound, nullptr);
    float water = 0.0f;
    float bigWaves = 0.0f;
    float smallWaves = 0.0f;
    if (CWaterLevel::GetWaterLevelNoWaves(place.x, place.y, 5.0f, &water, &bigWaves, &smallWaves) && (!isFound || water > ground))
    {
        ground = water;
        isFound = true;
    }
    place.z = isFound ? ground + 1.2f : 260.0f;
    Move(place, isFound);
    Say(isFound ? "Fuiste a la marca del mapa" : "Fuiste a la marca: abr\xC3\xAD el paraca\xC3\xAD" "das");
}

void CTeleport::GoHome()
{
    if (!IsPossible())
    {
        return;
    }
    CVector place(2492.5f, -1667.5f, 13.9f);
    place.x += 1.4f * (CNetworkPlayerManager::m_localPlayerId.value() % 4);
    Move(place, true);
    Say("Fuiste a Grove Street");
}

bool CTeleport::SendForHim(const playerid_t& playerid, int index)
{
    CPlayerPed* pOther = FindPed(playerid);
    if (!pOther || !pOther->IsAlive() || !IsOutside(pOther))
    {
        Say("A " + GetPlainName(playerid) + " no se lo puede traer ahora");
        return false;
    }
    CVector place = GetPlayer()->GetPosition();
    const float angle = 0.9f + index * 1.05f;
    const float distance = IsInVehicle(GetPlayer()) ? 3.6f : 1.8f;
    place.x += cosf(angle) * distance;
    place.y += sinf(angle) * distance;
    place.z += 0.5f;
    Packets::Scripts::TeleportPlayerScripted packet{};
    packet.playerid = playerid;
    packet.pos = place;
    packet.bSetArea = true;
    GetPacketFactory().Send(packet);
    return true;
}

static bool CanBring()
{
    if (!CLocalPlayer::m_bIsHost)
    {
        Say("Traer gente lo hace el anfitri\xC3\xB3n");
        return false;
    }
    if (GetPlayer() && !CAutoCoop::IsSafePlace(GetPlayer()))
    {
        Say("Bajate a un lugar seguro: ni en el agua ni en el aire");
        return false;
    }
    return true;
}

void CTeleport::Bring(const playerid_t& playerid)
{
    if (CanBring() && IsPossible() && SendForHim(playerid, 0))
    {
        nLastAt = std::max<uint32_t>(GetTickCount(), 1);
        CSound::Play(SOUND_GOOD, 0.7f);
        Say("Trajiste a " + GetPlainName(playerid));
    }
}

void CTeleport::BringEverybody()
{
    if (!CanBring() || !IsPossible())
    {
        return;
    }
    int count = 0;
    for (const playerid_t& playerid : GetOthers())
    {
        count += SendForHim(playerid, count) ? 1 : 0;
    }
    if (count > 0)
    {
        nLastAt = std::max<uint32_t>(GetTickCount(), 1);
        CSound::Play(SOUND_GOOD, 0.7f);
        Say("Trajiste a todos");
    }
}

static std::wstring GetLowerCase(std::wstring text)
{
    for (wchar_t& letter : text)
    {
        letter = static_cast<wchar_t>(towlower(letter));
    }
    return text;
}

// the whole name isn't needed
static bool FindByName(const std::wstring& name, playerid_t& found)
{
    for (const playerid_t& playerid : CTeleport::GetOthers())
    {
        if (!name.empty() && GetLowerCase(GetName(playerid)).find(name) != std::wstring::npos)
        {
            found = playerid;
            return true;
        }
    }
    Say("No hay nadie que se llame as\xC3\xAD");
    return false;
}

bool CTeleport::HandleChatMessage(const std::wstring& text)
{
    const std::wstring lower = GetLowerCase(text);
    const size_t space = lower.find(L' ');
    const std::wstring command = lower.substr(0, space);
    std::wstring name = space == std::wstring::npos ? L"" : lower.substr(space + 1);
    while (!name.empty() && name.back() == L' ')
    {
        name.pop_back();
    }
    playerid_t playerid{};
    if (command == L"/tp")
    {
        if (name.empty())
        {
            Say("/tp nombre: vas con \xC3\xA9l. /tp mapa: a tu marca. /tp casa: a Grove Street");
            Say("/traer nombre o /traer todos (el anfitri\xC3\xB3n). Tambi\xC3\xA9n est\xC3\xA1 en la B");
        }
        else if (name == L"mapa")
        {
            GoToMark();
        }
        else if (name == L"casa")
        {
            GoHome();
        }
        else if (FindByName(name, playerid))
        {
            GoTo(playerid);
        }
        return true;
    }
    if (command == L"/traer")
    {
        if (name == L"todos" || name.empty())
        {
            BringEverybody();
        }
        else if (FindByName(name, playerid))
        {
            Bring(playerid);
        }
        return true;
    }
    return false;
}
