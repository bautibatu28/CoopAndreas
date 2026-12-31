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
    {L"Presidente", L"\u00A1Ciudadanos de San Andreas! Gracias por venir a esta hora, y sin que les paguemos el micro."},
    {L"Presidente", L"Me preguntan por qu\u00E9 hago el acto en un observatorio. Y yo les contesto: porque desde ac\u00E1 se ve el futuro."},
    {L"Presidente", L"Y el futuro, se\u00F1ores, viene de arriba. De muy arriba."},
    {L"Presidente", L"\u00BFMe dieron? \u00BFEstoy muerto? \u00BFQui\u00E9n paga el traje?"},
    {L"Presidente", L"\u00A1Cuidado con el peinado, che!"},
    {L"Presidente", L"Al \u00C1rea 51. No pregunten, es una reuni\u00F3n de trabajo."},
    {L"Presidente", L"\u00BFFalta mucho? Tengo que ir al ba\u00F1o."},
    {L"Presidente", L"\u00A1Nos siguen! \u00A1Aceler\u00E1, que yo te perdono la multa!"},
    {L"Presidente", L"Pongan m\u00FAsica. Algo nacional."},
    {L"Presidente", L"\u00A1Este auto es del pueblo! \u00A1Cu\u00EDdenlo!"},
    {L"Presidente", L"Gracias, muchachos. Hace cuarenta a\u00F1os que quiero volver a casa."},
    {L"Presidente", L"No me extra\u00F1en. El que viene tambi\u00E9n es de los nuestros."},
    {L"Presidente", L"D\u00EDganle a mi secretaria... que cancele todo."},
    {L"Presidente", L"Y mientras tengamos las riendas... \u00A1No tenemos que dejarnos derribar por problemas ajenos! \u00A1Ni por ese peque\u00F1o grupo de mercenarios al servicio de un plato volador! \u00A1Esos imberbes que pretenden que San Andreas delire con ellos!"},
    {L"Custodio", L"Atentos, veo un reflejo en la c\u00FApula. Repito: un reflejo en la c\u00FApula."},
    {L"Custodio", L"\u00A1Francotirador! \u00A1Todos al piso!"},
    {L"Custodio", L"Le peg\u00F3 en el chaleco, est\u00E1 vivo. \u00A1Ll\u00E9venlo a la limusina, ya!"},
    {L"Custodio", L"Son los Hijos del Plato. Creen que los ovnis les hablan. No negocien."},
    {L"Custodio", L"\u00A1Vienen dos camionetas! \u00A1No dejen que se acerquen!"},
    {L"Custodio", L"\u00A1Corte en la ruta! \u00A1Pasen por arriba si hace falta!"},
    {L"Custodio", L"Llegamos. Abran el port\u00F3n."},
    {L"Custodio", L"Ustedes no vieron nada. Ac\u00E1 tienen su plata."},
    {L"Custodio", L"\u00A1Perdimos al presidente! \u00A1Vuelvan al Observatorio, empezamos de nuevo!"},
    {L"L\u00EDder de la secta", L"\u00A1El elegido no puede llegar al desierto! \u00A1Det\u00E9nganlo, hermanos!"},
    {L"L\u00EDder de la secta", L"\u00A1Entr\u00E9guenlo y les prometemos un lugar en la nave!"},
    {L"L\u00EDder de la secta", L"\u00A1Ustedes no saben a qui\u00E9n est\u00E1n llevando!"},
    {L"L\u00EDder de la secta", L"Se los dijimos... No vino a gobernar. Vino a irse."},
    {L"La radio", L"El presidente dej\u00F3 un acto a los tiros y fue visto entrando al desierto."},
};

static eChaosFile GetFile(eVoice voice)
{ return static_cast<eChaosFile>(FILE_VOICE_FIRST + voice); }

// whoever plays can change it in the .txt of the recording: "@quien ..." and "@texto ..."
static std::wstring GetWho(eVoice voice)
{
    const std::wstring who = CChaosFiles::GetWords(GetFile(voice), "quien");
    return L"~y~" + (who.empty() ? aVoices[voice].who : who) + L": ~w~";
}

static std::wstring GetText(eVoice voice)
{
    const std::wstring text = CChaosFiles::GetWords(GetFile(voice), "texto");
    return text.empty() ? aVoices[voice].text : text;
}

static_assert(FILE_VOICE_LAST - FILE_VOICE_FIRST + 1 == VOICE_COUNT, "each line has a file");

// What is too long is read in parts, like the subtitles of the game: two or three lines at the same time

struct SPart
{
    std::wstring text;
    uint32_t beginsAt = 0;
};

static std::vector<SPart> aParts;
static size_t nPart = 0;  // the next one
static bool bShown = false;

static std::vector<std::wstring> Split(const std::wstring& text)
{
    static constexpr size_t LONGEST = 125;
    static constexpr size_t SHORTEST = 45;
    std::vector<std::wstring> aTexts;
    std::wstring rest = text;
    while (rest.size() > LONGEST)
    {
        // where a sentence ends, or a comma, or at least between two words
        size_t end = std::wstring::npos;
        for (const wchar_t* pEnds : {L".!?", L",;:", L""})
        {
            for (size_t i = LONGEST; i >= SHORTEST && end == std::wstring::npos; i--)
            {
                if (rest[i] == L' ' && (*pEnds == 0 || wcschr(pEnds, rest[i - 1])))
                {
                    end = i;
                }
            }
            if (end != std::wstring::npos)
            {
                break;
            }
        }
        if (end == std::wstring::npos)
        {
            end = LONGEST;
        }
        aTexts.push_back(rest.substr(0, end));
        rest.erase(0, rest.find_first_not_of(L' ', end));
    }
    if (!rest.empty() || aTexts.empty())
    {
        aTexts.push_back(rest);
    }
    return aTexts;
}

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
    return 1.3f + GetText(voice).size() / 17.0f;
}

static void ShowParts()
{
    const uint32_t now = GetTickCount();
    while (nPart < aParts.size() && static_cast<int32_t>(now - aParts[nPart].beginsAt) >= 0)
    {
        const uint32_t end = nPart + 1 < aParts.size() ? aParts[nPart + 1].beginsAt : nEndsAt + 300;
        const std::wstring& text = aParts[nPart].text;
        nPart++;
        if (bShown && static_cast<int32_t>(end - now) > 0)
        {
            SceneTools::ShowSubtitle(text, (end - now) / 1000.0f);
        }
    }
}

void CErrandVoices::Say(eVoice voice, CPed* pWho)
{
    Stop();
    const float length = GetLength(voice);
    const uint32_t now = GetTickCount();
    bEverywhere = pWho == nullptr;
    nSpeaker = pWho ? CPools::GetPedRef(pWho) : 0;
    nEndsAt = std::max<uint32_t>(now + static_cast<uint32_t>(length * 1000.0f), 1);
    if (const ClipPtr pClip = CChaosFiles::GetClip(GetFile(voice)))
    {
        nHandle = CSound::PlayClip(pClip, bEverywhere ? 1.0f : 0.0f);
    }
    const float distance = pWho ? (pWho->GetPosition() - TheCamera.GetPosition()).Magnitude() : 0.0f;
    bShown = distance < 45.0f;

    const std::wstring who = GetWho(voice);
    const std::wstring text = GetText(voice);
    size_t read = 0;
    for (const std::wstring& part : Split(text))
    {
        aParts.push_back({who + part, now + static_cast<uint32_t>(length * 1000.0f * read / std::max<size_t>(text.size(), 1))});
        read += part.size() + 1;
    }
    ShowParts();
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
    ShowParts();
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
    aParts.clear();
    nPart = 0;
}
