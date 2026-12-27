#pragma once

#include "CRadioProgram.h"

// Plays the program so that everybody hears the same part of it at the same moment.
//
// The game asks for a piece of sound a couple of seconds before it is heard. It is known when that will be and where the program
// has to be then. A small difference is removed by playing almost imperceptibly faster or slower, a big one by a jump
class CRadioPlayer
{
public:
    explicit CRadioPlayer(const SRadioProgram& program) : m_reader(program), m_program(program) {}

    // Returns how far it was from `positionMs`, > 0 - it was late
    double Fill(int16_t* pStereo, int count, double positionMs, bool isFirst);

private:
    CRadioReader m_reader;
    const SRadioProgram& m_program;
};
