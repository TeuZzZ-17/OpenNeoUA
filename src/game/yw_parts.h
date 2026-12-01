// Internal declarations shared by yw.cpp and the files split from it.
// Not a public interface: include it only from those files.
#ifndef GAME_YW_PARTS_INCLUDED
#define GAME_YW_PARTS_INCLUDED

// Included after the full include list of those files, so it carries no includes of its own.


int yw_GetAutomaticGenesisPitch(int energy);
float yw_ReadNonNegativeDistance(Common::Ini::Key &key, float fallback);
TimedGameplayScaleProfile yw_GetRoboDeathScaleProfile();
void yw_UpdateKamikazeFireLatch(NC_STACK_ypaworld *yw, TInputState *inpt);
float yw_GetActiveGameplayTimeScale(NC_STACK_ypaworld *yw);
void yw_ApplyDebugHostStationResources(NC_STACK_ypaworld *yw);
void yw_UpdateKamikazeFireTimeScaleHpDrain(NC_STACK_ypaworld *yw, int32_t frameTime);
int yw_SelectMimicVehicleID(const std::vector<World::TVhclProto> &protos, int shellVehicleId);
int32_t yw_ClampRenderSectors(int32_t sectors);
int32_t yw_RenderSectorsToNormalVizLimit(int32_t sectors);
void yw_ApplyNucleusViewDistanceOverrides(NC_STACK_ypaworld *yw);
void sub_47C29C(NC_STACK_ypaworld *yw, cellArea *cell, int a3);

#endif // GAME_YW_PARTS_INCLUDED
