#ifndef OPENNEOUA_GAME_YW_BOT_H
#define OPENNEOUA_GAME_YW_BOT_H

// Bots in the engine: see world/bot.h.

#include <cstdint>

class NC_STACK_ypaworld;
class UserData;

namespace Bot
{

// Reads the command line. Returns false if it asks for a bot that cannot be. Has to run
// before the window and the log are made, because a bot has its own.
bool Init();

// Once per frame. Returns false when a bot has finished and the program can end.
bool Update(NC_STACK_ypaworld *world);

// The code of the button a bot presses on the network screens in this frame, or 0.
uint16_t NetworkButton(UserData *shell);

}

#endif
