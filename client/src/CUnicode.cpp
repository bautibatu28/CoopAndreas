#include "stdafx.h"
#include "CUnicode.h"

std::wstring CUnicode::ConvertWideCharToUtf16Char(wchar_t wideChr)
{
    return std::wstring(1, wideChr);
}

std::wstring CUnicode::ConvertUtf8ToUtf16(const std::string& str)
{
    // It throws an exception with the bad ones and the game is closed. A long message is cut anywhere, so it can end in the
    // middle of a letter with an accent
    std::string valid;
    utf8::replace_invalid(str.begin(), str.end(), std::back_inserter(valid), '?');

    std::wstring wstr;
    utf8::utf8to16(valid.begin(), valid.end(), std::back_inserter(wstr));
    return wstr;
}

std::string CUnicode::ConvertUtf16ToUtf8(const std::wstring& wstr)
{
    // half of an emoji isn't valid either
    std::wstring valid;
    for (size_t i = 0; i < wstr.size(); i++)
    {
        bool isHigh = wstr[i] >= 0xD800 && wstr[i] <= 0xDBFF;
        bool isLow = wstr[i] >= 0xDC00 && wstr[i] <= 0xDFFF;
        if (isHigh && i + 1 < wstr.size() && wstr[i + 1] >= 0xDC00 && wstr[i + 1] <= 0xDFFF)
        {
            valid += wstr[i++];
            valid += wstr[i];
        }
        else
        {
            valid += isHigh || isLow ? L'?' : wstr[i];
        }
    }

    std::string str;
    utf8::utf16to8(valid.begin(), valid.end(), std::back_inserter(str));
    return str;
}