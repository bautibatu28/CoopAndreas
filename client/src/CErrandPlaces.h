#pragma once

#include "network/packets/errand.h"

// Where everything of the errand is. The heights are looked for when somebody is there
struct SErrandPlace
{
    const wchar_t* name;
    const wchar_t* clue;
    CVector centre;        // of the cemetery
    CVector grave;         // where it has to be buried
    float heading;         // of the grave, the player digs in front of it
    float reach;           // how far from the centre it is still the cemetery
    CVector aSpots[6];     // where somebody may come from
};

namespace ErrandPlaces
{
using namespace ErrandShared;

static const SErrandPlace aPlaces[PLACE_COUNT] = {
    {L"Las Brujas", L"Ac\u00E1 nom\u00E1s: el cementerio chiquito de Las Brujas, el del port\u00F3n de hierro",
        CVector(-332.0f, 2221.0f, 41.5f), CVector(-335.2f, 2224.7f, 41.5f), 3.1416f, 30.0f,
        {CVector(-335.2f, 2224.7f, 41.5f), CVector(-329.5f, 2221.9f, 41.6f), CVector(-331.9f, 2217.6f, 41.5f),
            CVector(-331.4f, 2215.3f, 41.5f), CVector(-330.2f, 2228.9f, 41.5f), CVector(-327.2f, 2216.6f, 42.4f)}},
    {L"Las Barrancas", L"En Las Barrancas, atr\u00E1s de la iglesia: un port\u00F3n que dice CEMETERY y ni una tumba. Todav\u00EDa",
        CVector(-772.0f, 1557.0f, 26.1f), CVector(-764.2f, 1558.0f, 26.0f), 0.0000f, 34.0f,
        {CVector(-781.0f, 1549.5f, 26.1f), CVector(-781.5f, 1566.0f, 26.1f), CVector(-785.0f, 1569.0f, 26.1f),
            CVector(-778.0f, 1547.0f, 26.1f), CVector(-786.0f, 1546.0f, 26.1f), CVector(-776.0f, 1570.0f, 26.0f)}},
    {L"San Fierro", L"En San Fierro, al lado del barrio de los hippies: tumbas blancas todas iguales, en escalones",
        CVector(-2562.0f, -14.0f, 11.6f), CVector(-2556.3f, -9.8f, 11.7f), 3.1416f, 40.0f,
        {CVector(-2561.0f, -34.0f, 11.6f), CVector(-2559.0f, 6.0f, 11.8f), CVector(-2559.0f, -33.0f, 11.6f),
            CVector(-2563.0f, 7.0f, 11.6f), CVector(-2562.0f, -30.0f, 11.6f), CVector(-2566.0f, 6.0f, 11.9f)}},
    {L"Vinewood", L"En Los Santos, el cementerio grande de Vinewood. Ojo, que hay guardias y c\u00E1maras de la tele",
        CVector(880.0f, -1093.0f, 23.3f), CVector(866.0f, -1089.6f, 23.3f), 0.0000f, 55.0f,
        {CVector(850.0f, -1079.7f, 23.3f), CVector(878.0f, -1088.5f, 23.3f), CVector(850.0f, -1099.5f, 23.3f),
            CVector(876.0f, -1099.5f, 23.3f), CVector(888.0f, -1088.0f, 23.3f), CVector(858.0f, -1116.0f, 23.1f)}},
    {L"Palomino Creek", L"En Palomino Creek: el cementerio con reja, atr\u00E1s de la iglesia",
        CVector(2240.0f, -75.0f, 25.5f), CVector(2241.0f, -76.6f, 25.5f), 3.1416f, 30.0f,
        {CVector(2239.5f, -66.0f, 25.5f), CVector(2239.7f, -70.5f, 25.5f), CVector(2239.7f, -73.5f, 25.5f),
            CVector(2240.0f, -80.5f, 25.5f), CVector(2239.6f, -83.0f, 25.5f), CVector(2235.9f, -77.5f, 25.5f)}},
    {L"Las Brujas", L"",
        CVector(-331.0f, 2221.5f, 41.5f), CVector(-335.2f, 2224.7f, 41.5f), 1.5708f, 30.0f,
        {CVector(-329.5f, 2221.9f, 41.6f), CVector(-328.4f, 2219.3f, 42.0f), CVector(-327.2f, 2216.6f, 42.4f),
            CVector(-330.2f, 2228.9f, 41.5f), CVector(-335.2f, 2224.7f, 41.5f), CVector(-327.5f, 2224.6f, 42.2f)}},
};

static const CVector HOBO = CVector(-333.8f, 2220.2f, 41.5f);
static constexpr float HOBO_HEADING = 1.5708f;  // towards the gate
static const CVector POT = CVector(-335.0f, 2219.0f, 41.5f);
static const CVector GATE_VIEW = CVector(-343.5f, 2219.6f, 44.1f);  // the graves with the gate
static constexpr int WITNESS_MODEL = 158;  // a farmer
static const CVector WITNESS = CVector(-343.5f, 2214.5f, 41.5f);
static const CVector WITNESS_GOES = CVector(-352.0f, 2196.0f, 41.5f);
static const CVector REPORTER = CVector(880.0f, -1099.5f, 23.3f);
static constexpr float REPORTER_HEADING = 1.5708f;
}  // namespace ErrandPlaces
