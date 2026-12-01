// Internal declarations shared by ypatank.cpp and the files split from it.
// Not a public interface: include it only from those files.
#ifndef GAME_YPATANK_PARTS_INCLUDED
#define GAME_YPATANK_PARTS_INCLUDED

// Included after the full include list of those files, so it carries no includes of its own.


void ypatank_StartSoundOnce(NC_STACK_ypatank *tank, int soundId);
int32_t ypatank_PlayerTankBrakeTimeMs();

#endif // GAME_YPATANK_PARTS_INCLUDED
