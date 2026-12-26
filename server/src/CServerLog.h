#pragma once

// The console of the server and server_log.txt next to it
class CServerLog
{
public:
    static void Write(const char* format, ...);
};
