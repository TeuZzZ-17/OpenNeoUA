// Internal declarations shared by yw_brif.cpp and the files split from it.
// Not a public interface: include it only from those files.
#ifndef GAME_YW_BRIF_PARTS_INCLUDED
#define GAME_YW_BRIF_PARTS_INCLUDED

// Included after the full include list of those files, so it carries no includes of its own.


void yw_RenderBriefingLocations(NC_STACK_ypaworld *yw, TBriefengScreen *brf, bool debrief, int pass);

#endif // GAME_YW_BRIF_PARTS_INCLUDED
