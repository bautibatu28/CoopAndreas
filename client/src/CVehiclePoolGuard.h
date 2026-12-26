#pragma once

// The game frees a vehicle without checking the pointer. Freeing an invalid one (e.g. a null pointer) leaves a negative
// index in the vehicle pool, and the next vehicle is created at an address outside of the pool, which is a crash at a
// random moment later. The guard ignores such pointers and writes down who has done it
class CVehiclePoolGuard
{
public:
    static void Init();
};
