#pragma once

#include <string>
#include <vector>

// Things for the money, without going to any shop: weapons, protection and skills which get a bit better with each purchase. It
// is opened with the menu of the B
class CShop
{
public:
    struct SItem
    {
        std::wstring name;
        std::wstring detail;  // the price, or why it can't be bought
        int icon = 0;
        float hue = 0.0f;
        bool isPossible = true;
    };

    enum eSection
    {
        SECTION_WEAPONS,
        SECTION_HEAVY,
        SECTION_PROTECTION,
        SECTION_AIM,
        SECTION_BODY,
        SECTION_COUNT
    };

    static std::vector<SItem> GetItems(int section);
    static void Buy(int section, int index);
};
