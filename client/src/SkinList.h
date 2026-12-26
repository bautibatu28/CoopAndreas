#pragma once

// Generated from data/peds.ide. The special models (290-299) are left out, the missions use them
struct SSkin
{
    int model;
    const wchar_t* name;
};

static const SSkin aSkins[] = {
    {0, L"CJ"},
    {7, L"Hombre"},  // MALE01
    {9, L"Mujer"},  // BFORI
    {10, L"Mujer"},  // BFOST
    {11, L"Mujer"},  // VBFYCRP
    {12, L"Mujer"},  // BFYRI
    {13, L"Mujer"},  // BFYST
    {14, L"Hombre"},  // BMORI
    {15, L"Hombre"},  // BMOST
    {16, L"Hombre"},  // BMYAP
    {17, L"Hombre"},  // BMYBU
    {18, L"Hombre"},  // BMYBE
    {19, L"Hombre"},  // BMYDJ
    {20, L"Hombre"},  // BMYRI
    {21, L"Criminal"},  // BMYCR
    {22, L"Hombre"},  // BMYST
    {23, L"Ciclista BMX"},  // WMYBMX
    {24, L"Hombre"},  // WBDYG1
    {25, L"Hombre"},  // WBDYG2
    {26, L"Hombre"},  // WMYBP
    {27, L"Obrero"},  // WMYCON
    {28, L"Criminal"},  // BMYDRUG
    {29, L"Criminal"},  // WMYDRUG
    {30, L"Criminal"},  // HMYDRUG
    {31, L"Mujer"},  // DWFOLC
    {32, L"Hombre"},  // DWMOLC1
    {33, L"Hombre"},  // DWMOLC2
    {34, L"Hombre"},  // DWMYLC1
    {35, L"Jardinero"},  // HMOGAR
    {36, L"Golfista"},  // WMYGOL1
    {37, L"Golfista"},  // WMYGOL2
    {38, L"Mujer"},  // HFORI
    {39, L"Mujer"},  // HFOST
    {40, L"Mujer"},  // HFYRI
    {41, L"Mujer"},  // HFYST
    {43, L"Hombre"},  // HMORI
    {44, L"Hombre"},  // HMOST
    {45, L"Hombre"},  // HMYBE
    {46, L"Hombre"},  // HMYRI
    {47, L"Criminal"},  // HMYCR
    {48, L"Hombre"},  // HMYST
    {49, L"Maestro de kung fu"},  // OMOKUNG
    {50, L"Mecanico"},  // WMYMECH
    {51, L"Hombre"},  // BMYMOUN
    {52, L"Hombre"},  // WMYMOUN
    {53, L"Mujer"},  // OFORI
    {54, L"Mujer"},  // OFOST
    {55, L"Mujer"},  // OFYRI
    {56, L"Mujer"},  // OFYST
    {57, L"Hombre"},  // OMORI
    {58, L"Hombre"},  // OMOST
    {59, L"Hombre"},  // OMYRI
    {60, L"Hombre"},  // OMYST
    {61, L"Piloto"},  // WMYPLT
    {62, L"Viejo en pijama"},  // WMOPJ
    {63, L"Mujer de la noche"},  // BFYPRO
    {64, L"Mujer de la noche"},  // HFYPRO
    {66, L"Hombre"},  // BMYPOL1
    {67, L"Hombre"},  // BMYPOL2
    {68, L"Cura"},  // WMOPREA
    {69, L"Mujer"},  // SBFYST
    {70, L"Cientifico"},  // WMOSCI
    {71, L"Guardia"},  // WMYSGRD
    {72, L"Hombre"},  // SWMYHP1
    {73, L"Hombre"},  // SWMYHP2
    {75, L"Mujer de la noche"},  // SWFOPRO
    {76, L"Mujer"},  // WFYSTEW
    {77, L"Hombre"},  // SWMOTR1
    {78, L"Hombre"},  // WMOTR1
    {79, L"Hombre"},  // BMOTR1
    {80, L"Boxeador"},  // VBMYBOX
    {81, L"Boxeador"},  // VWMYBOX
    {82, L"Elvis"},  // VHMYELV
    {83, L"Elvis"},  // VBMYELV
    {84, L"Elvis"},  // VIMYELV
    {85, L"Mujer de la noche"},  // VWFYPRO
    {87, L"Mujer"},  // VWFYST1
    {88, L"Mujer"},  // WFORI
    {89, L"Mujer"},  // WFOST
    {90, L"Mujer"},  // WFYJG
    {91, L"Mujer"},  // WFYRI
    {92, L"Patinadora"},  // WFYRO
    {93, L"Mujer"},  // WFYST
    {94, L"Hombre"},  // WMORI
    {95, L"Hombre"},  // WMOST
    {96, L"Hombre"},  // WMYJG
    {97, L"Guardavidas"},  // WMYLG
    {98, L"Hombre"},  // WMYRI
    {99, L"Patinador"},  // WMYRO
    {100, L"Criminal"},  // WMYCR
    {101, L"Hombre"},  // WMYST
    {102, L"Ballas"},  // BALLAS1
    {103, L"Ballas"},  // BALLAS2
    {104, L"Ballas"},  // BALLAS3
    {105, L"Grove Street"},  // FAM1
    {106, L"Grove Street"},  // FAM2
    {107, L"Grove Street"},  // FAM3
    {108, L"Vagos"},  // LSV1
    {109, L"Vagos"},  // LSV2
    {110, L"Vagos"},  // LSV3
    {111, L"Criminal"},  // MAFFA
    {112, L"Criminal"},  // MAFFB
    {113, L"Criminal"},  // MAFBOSS
    {114, L"Aztecas"},  // VLA1
    {115, L"Aztecas"},  // VLA2
    {116, L"Aztecas"},  // VLA3
    {117, L"Triadas"},  // TRIADA
    {118, L"Triadas"},  // TRIADB
    {120, L"Triadas"},  // TRIBOSS
    {121, L"Da Nang Boys"},  // DNB1
    {122, L"Da Nang Boys"},  // DNB2
    {123, L"Da Nang Boys"},  // DNB3
    {124, L"Mafia"},  // VMAFF1
    {125, L"Mafia"},  // VMAFF2
    {126, L"Mafia"},  // VMAFF3
    {127, L"Mafia"},  // VMAFF4
    {128, L"Hombre"},  // DNMYLC
    {129, L"Mujer"},  // DNFOLC1
    {130, L"Mujer"},  // DNFOLC2
    {131, L"Mujer"},  // DNFYLC
    {132, L"Hombre"},  // DNMOLC1
    {133, L"Hombre"},  // DNMOLC2
    {134, L"Hombre"},  // SBMOTR2
    {135, L"Hombre"},  // SWMOTR2
    {136, L"Hombre"},  // SBMYTR3
    {137, L"Hombre"},  // SWMOTR3
    {138, L"Mujer"},  // WFYBE
    {139, L"Mujer"},  // BFYBE
    {140, L"Mujer"},  // HFYBE
    {141, L"Mujer"},  // SOFYBU
    {142, L"Hombre"},  // SBMYST
    {143, L"Criminal"},  // SBMYCR
    {144, L"Criminal"},  // BMYCG
    {145, L"En ropa interior"},  // WFYCRK
    {146, L"En ropa interior"},  // HMYCM
    {147, L"Hombre"},  // WMYBU
    {148, L"Mujer"},  // BFYBU
    {150, L"Mujer"},  // WFYBU
    {151, L"Mujer"},  // DWFYLC1
    {152, L"Mujer de la noche"},  // WFYPRO
    {153, L"Obrero"},  // WMYCONB
    {154, L"Hombre"},  // WMYBE
    {155, L"Pizzero"},  // WMYPIZZ
    {156, L"Hombre"},  // BMOBAR
    {157, L"Mujer"},  // CWFYHB
    {158, L"Hombre"},  // CWMOFR
    {159, L"Hombre"},  // CWMOHB1
    {160, L"Hombre"},  // CWMOHB2
    {161, L"Hombre"},  // CWMYFR
    {162, L"Hombre"},  // CWMYHB1
    {163, L"Patovica"},  // BMYBOUN
    {164, L"Patovica"},  // WMYBOUN
    {165, L"Hombre de negro"},  // WMOMIB
    {166, L"Hombre de negro"},  // BMYMIB
    {167, L"Traje de pollo"},  // WMYBELL
    {168, L"Hombre"},  // BMOCHIL
    {169, L"Mujer"},  // SOFYRI
    {170, L"Hombre"},  // SOMYST
    {171, L"Hombre"},  // VWMYBJD
    {172, L"Mujer"},  // VWFYCRP
    {173, L"Rifa"},  // SFR1
    {174, L"Rifa"},  // SFR2
    {175, L"Rifa"},  // SFR3
    {176, L"Hombre"},  // BMYBAR
    {177, L"Hombre"},  // WMYBAR
    {178, L"Mujer"},  // WFYSEX
    {179, L"Hombre"},  // WMYAMMO
    {180, L"Hombre"},  // BMYTATT
    {181, L"Criminal"},  // VWMYCR
    {182, L"Hombre"},  // VBMOCD
    {183, L"Criminal"},  // VBMYCR
    {184, L"Criminal"},  // VHMYCR
    {185, L"Hombre"},  // SBMYRI
    {186, L"Hombre"},  // SOMYRI
    {187, L"Hombre"},  // SOMYBU
    {188, L"Hombre"},  // SWMYST
    {189, L"Hombre"},  // WMYVA
    {190, L"Mujer"},  // COPGRL3
    {191, L"Mujer"},  // GUNGRL3
    {192, L"Mujer"},  // MECGRL3
    {193, L"Mujer"},  // NURGRL3
    {194, L"Mujer"},  // CROGRL3
    {195, L"Mujer"},  // GANGRL3
    {196, L"Mujer"},  // CWFOFR
    {197, L"Mujer"},  // CWFOHB
    {198, L"Mujer"},  // CWFYFR1
    {199, L"Mujer"},  // CWFYFR2
    {200, L"Hombre"},  // CWMYHB2
    {201, L"Mujer"},  // DWFYLC2
    {202, L"Hombre"},  // DWMYLC2
    {203, L"Karateca"},  // OMYKARA
    {204, L"Karateca"},  // WMYKARA
    {205, L"Burger Shot"},  // WFYBURG
    {206, L"Hombre"},  // VWMYCD
    {207, L"Mujer de la noche"},  // VHFYPRO
    {209, L"Hombre"},  // OMONOOD
    {210, L"Hombre"},  // OMOBOAT
    {211, L"Mujer"},  // WFYCLOT
    {212, L"Hombre"},  // VWMOTR1
    {213, L"Hombre"},  // VWMOTR2
    {214, L"Mujer"},  // VWFYWAI
    {215, L"Mujer"},  // SBFORI
    {216, L"Mujer"},  // SWFYRI
    {217, L"Hombre"},  // WMYCLOT
    {218, L"Mujer"},  // SBFOST
    {219, L"Mujer"},  // SBFYRI
    {220, L"Hombre"},  // SBMOCD
    {221, L"Hombre"},  // SBMORI
    {222, L"Hombre"},  // SBMOST
    {223, L"Criminal"},  // SHMYCR
    {224, L"Mujer"},  // SOFORI
    {225, L"Mujer"},  // SOFOST
    {226, L"Mujer"},  // SOFYST
    {227, L"Hombre"},  // SOMOBU
    {228, L"Hombre"},  // SOMORI
    {229, L"Hombre"},  // SOMOST
    {230, L"Hombre"},  // SWMOTR5
    {231, L"Mujer"},  // SWFORI
    {232, L"Mujer"},  // SWFOST
    {233, L"Mujer"},  // SWFYST
    {234, L"Hombre"},  // SWMOCD
    {235, L"Hombre"},  // SWMORI
    {236, L"Hombre"},  // SWMOST
    {237, L"Mujer de la noche"},  // SHFYPRO
    {238, L"Mujer de la noche"},  // SBFYPRO
    {239, L"Hombre"},  // SWMOTR4
    {240, L"Hombre"},  // SWMYRI
    {241, L"Hombre"},  // SMYST
    {242, L"Hombre"},  // SMYST2
    {243, L"Mujer de la noche"},  // SFYPRO
    {244, L"Mujer"},  // VBFYST2
    {245, L"Mujer de la noche"},  // VBFYPRO
    {246, L"Mujer"},  // VHFYST3
    {247, L"Motoquero"},  // BIKERA
    {248, L"Motoquero"},  // BIKERB
    {249, L"Proxeneta"},  // BMYPIMP
    {250, L"Criminal"},  // SWMYCR
    {251, L"Guardavidas"},  // WFYLG
    {252, L"En ropa interior"},  // WMYVA2
    {253, L"Hombre"},  // BMOSEC
    {254, L"Motoquero"},  // BIKDRUG
    {255, L"Hombre"},  // WMYCH
    {256, L"Mujer"},  // SBFYSTR
    {257, L"Mujer"},  // SWFYSTR
    {258, L"Hombre"},  // HECK1
    {259, L"Hombre"},  // HECK2
    {260, L"Obrero"},  // BMYCON
    {261, L"Hombre"},  // WMYCD1
    {262, L"Hombre"},  // BMOCD
    {263, L"Mujer"},  // VWFYWA2
    {264, L"Heladero payaso"},  // WMOICE
    {274, L"Ambulancia"},  // LAEMT1
    {275, L"Ambulancia"},  // LVEMT1
    {276, L"Ambulancia"},  // SFEMT1
    {277, L"Bombero"},  // LAFD1
    {278, L"Bombero"},  // LVFD1
    {279, L"Bombero"},  // SFFD1
    {280, L"Policia"},  // LAPD1
    {281, L"Policia"},  // SFPD1
    {282, L"Policia"},  // LVPD1
    {283, L"Sheriff"},  // CSHER
    {284, L"Policia en moto"},  // LAPDM1
    {285, L"SWAT"},  // SWAT
    {286, L"FBI"},  // FBI
    {287, L"Militar"},  // ARMY
    {288, L"Sheriff"},  // DSHER
};
