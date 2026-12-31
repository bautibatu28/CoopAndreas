#pragma once

// The songs of a shop: whatever is in the folder which is written in the list of the places (zmusica), in the order of their
// names. The ones whose name begins with "propaganda" go between the songs. Like with the own radio, where it is now depends on
// the clock of the server, so everybody who is inside and has the same files hears the same thing
class CVenueMusic
{
public:
    static void Process();
};
