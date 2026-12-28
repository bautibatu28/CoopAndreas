#pragma once

// The game has got a shop which nobody can enter: a place with tables, a counter and a till, but no door leads to it and nobody
// works there. This opens it: the doors in the street, whoever serves and what he sells. It works like the other shops of the
// game: the red circle, the camera, the same menus and keys. Only with the files of CoopAndreas\locales
class CBakery
{
public:
    static void Init();
    static void Process();
    static void Reset();
    static bool IsBuying();
};
