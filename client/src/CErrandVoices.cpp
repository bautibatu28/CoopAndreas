#include "stdafx.h"
#include "CErrandVoices.h"
#include "CChaosActors.h"
#include "CChaosFiles.h"
#include "CSceneTools.h"
#include "CSound.h"

struct SVoice
{
    const wchar_t* who;
    const wchar_t* text;
};

static constexpr SVoice aVoices[VOICE_COUNT] = {
    {L"Vagabundo", L"Eh, muchachos... \u00BFquieren ganarse unos mangos?"},
    {L"Vagabundo", L"Son unas entregas, nada m\u00E1s. Nada ilegal... creo."},
    {L"Vagabundo", L"Tengo milanesas reci\u00E9n hechas y clientes en todos los cementerios de San Andreas."},
    {L"Vagabundo", L"Busquen la tumba que larga humo, hagan un pozo y enti\u00E9rrenlas bien."},
    {L"Vagabundo", L"Apuren, que a mis clientes no les gusta la comida fr\u00EDa."},
    {L"Vagabundo", L"Y no prueben ninguna. Ellos se dan cuenta."},
    {L"Una voz", L"Ya comieron todos... Vuelvan a Las Brujas, que les falta cobrar."},
    {L"Vagabundo", L"Llegaron justo. Ya est\u00E1n todos servidos."},
    {L"Vagabundo", L"\u00BFQu\u00E9 cre\u00EDan, que eran para los vivos?"},
    {L"Vagabundo", L"Cien a\u00F1os sin probar una milanesa. Se despertaron con hambre."},
    {L"Vagabundo", L"El pan rallado ya est\u00E1. Ahora falta la carne."},
    {L"Vagabundo", L"Mmm... a ver c\u00F3mo quedaron..."},
    {L"Vagabundo", L"No. Todav\u00EDa les falta un poco de fritura."},
    {L"Vecino", L"\u00A1Ey! \u00BFQu\u00E9 est\u00E1n enterrando? \u00BFEso es una milanesa? \u00A1Est\u00E1n enfermos!"},
    {L"Cura", L"\u00A1Ac\u00E1 se viene a rezar, no a cocinar!"},
    {L"Cura", L"\u00A1Saquen esa fritanga de la casa del Se\u00F1or!"},
    {L"Hippie", L"Hermano... eso huele a milanesa."},
    {L"Hippie", L"\u00A1La comida es de todos, loco!"},
    {L"Reportero", L"Estamos en vivo desde el cementerio de Vinewood, con un fuerte olor a ajo y perejil."},
    {L"Reportero", L"Las autoridades piden no comer nada que encuentren enterrado."},
    {L"Reportero", L"Los vecinos hablan de gente con bolsas. Con bolsas y con repasadores."},
    {L"Reportero", L"\u00BFSe\u00F1or? Se\u00F1or, \u00BFqu\u00E9 lleva en esa bolsa? \u00BFEs milanesa o napolitana?"},
    {L"Guardia", L"\u00A1Ey, vos! \u00BFQu\u00E9 est\u00E1s cavando ah\u00ED?"},
    {L"El de la soja", L"\u00A1Este pozo es nuestro! \u00A1El futuro es de soja, abuelo!"},
    {L"El de la soja", L"\u00A1Llevate esa vaca muerta de ac\u00E1!"},
    {L"La radio", L"\u00DAltimo momento: el cementerio de Las Brujas amaneci\u00F3 con todas las tumbas abiertas."},
    {L"La radio", L"Adentro no encontraron a nadie. Solo miga de pan y medio lim\u00F3n."},
    {L"La radio", L"La polic\u00EDa busca a un hombre con delantal y a sus repartidores."},
    {L"La radio", L"Si los ven, no acepten nada empanado. Seguimos con m\u00E1s m\u00FAsica."},
};

static eChaosFile GetFile(eVoice voice)
{ return static_cast<eChaosFile>(FILE_VOICE_FIRST + voice); }

// whoever plays can change it in the .txt of the recording: "@quien ..." and "@texto ..."
static std::wstring GetText(eVoice voice)
{
    const std::wstring who = CChaosFiles::GetWords(GetFile(voice), "quien");
    const std::wstring text = CChaosFiles::GetWords(GetFile(voice), "texto");
    return L"~y~" + (who.empty() ? aVoices[voice].who : who) + L": ~w~" + (text.empty() ? aVoices[voice].text : text);
}

static_assert(FILE_VOICE_LAST - FILE_VOICE_FIRST + 1 == VOICE_COUNT, "each line has a file");

static int nHandle = 0;
static int nSpeaker = 0;  // the handle of whoever is speaking
static bool bEverywhere = true;
static uint32_t nEndsAt = 0;

float CErrandVoices::GetLength(eVoice voice)
{
    if (const ClipPtr pClip = CChaosFiles::GetClip(GetFile(voice)))
    {
        return pClip->GetLength();
    }
    // as long as it takes to read it
    return 1.3f + wcslen(aVoices[voice].text) / 17.0f;
}

void CErrandVoices::Say(eVoice voice, CPed* pWho)
{
    Stop();
    const float length = GetLength(voice);
    bEverywhere = pWho == nullptr;
    nSpeaker = pWho ? CPools::GetPedRef(pWho) : 0;
    nEndsAt = std::max<uint32_t>(GetTickCount() + static_cast<uint32_t>(length * 1000.0f), 1);
    if (const ClipPtr pClip = CChaosFiles::GetClip(GetFile(voice)))
    {
        nHandle = CSound::PlayClip(pClip, bEverywhere ? 1.0f : 0.0f);
    }
    const float distance = pWho ? (pWho->GetPosition() - TheCamera.GetPosition()).Magnitude() : 0.0f;
    if (distance < 45.0f)
    {
        SceneTools::ShowSubtitle(GetText(voice), length + 0.3f);
    }
}

bool CErrandVoices::IsTalking()
{ return nEndsAt != 0 && static_cast<int32_t>(GetTickCount() - nEndsAt) < 0; }

void CErrandVoices::Process()
{
    if (nEndsAt == 0)
    {
        return;
    }
    if (!IsTalking())
    {
        Stop();
        return;
    }
    CPed* pPed = nSpeaker != 0 ? CPools::GetPed(nSpeaker) : nullptr;
    if (!bEverywhere && pPed && pPed->m_matrix)
    {
        CChaosActors::PlaceSound(nHandle, pPed->GetPosition(), 60.0f, 1.0f);
    }
}

void CErrandVoices::Stop()
{
    CSound::StopClip(nHandle);
    nHandle = 0;
    nEndsAt = 0;
    nSpeaker = 0;
}
