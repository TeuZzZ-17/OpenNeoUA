// Internal declarations shared by ypabact_damage.cpp and the files split from it.
// Not a public interface: include it only from those files.
#ifndef GAME_YPABACT_DAMAGE_PARTS_INCLUDED
#define GAME_YPABACT_DAMAGE_PARTS_INCLUDED

// Included after the full include list of those files, so it carries no includes of its own.


bool ypabact_HasGroundDecalSupport(NC_STACK_ypabact *unit);
bool ypabact_HasProgressiveWeaponFireRate(const NC_STACK_ypabact *bact, const World::TWeapProto &proto);

#endif // GAME_YPABACT_DAMAGE_PARTS_INCLUDED
