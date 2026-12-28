#pragma once

#include <string>
#include <vector>

// The pages of the menu of the B which don't always have the same lines: to go from one place to another one, and the shop
class CMenuPages
{
public:
    enum ePage
    {
        PAGE_FIRST = -100,
        PAGE_TELEPORT = PAGE_FIRST,
        PAGE_GO,
        PAGE_BRING,
        PAGE_SHOP,
        PAGE_WEAPONS,
        PAGE_HEAVY,
        PAGE_PROTECTION,
        PAGE_AIM,
        PAGE_BODY,
        PAGE_PRANK_WHO,
        PAGE_PRANKS,
        PAGE_LAST
    };
    static constexpr int STAY = 1000;
    static constexpr int CLOSE = 1001;
    static constexpr int ROOT = 1002;

    struct SRow
    {
        int key = 0;
        std::wstring name;
        std::wstring detail;  // on the right
        int icon = -1;
        float hue = 0.6f;
        bool isOff = false;
    };

    struct SContent
    {
        std::wstring title;
        std::wstring footer;
        int icon = -1;
        float hue = 0.6f;
        std::vector<SRow> aRows;
    };

    static bool Has(int page) { return page >= PAGE_FIRST && page < PAGE_LAST; }
    static SContent Get(int page);
    // the next page, or one of the three above
    static int Choose(int page, int number);
};
