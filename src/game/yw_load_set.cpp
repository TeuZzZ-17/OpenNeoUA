// Set loading: base lists, loose visprotos, lego/subsector/sector tables, mouse setup and yw_LoadSet.
#include "common/glyph_key.h"
// World helpers: base/level loading support, sky and miscellaneous ypaworld functions.
#include <inttypes.h>
#include <cctype>
#include <string.h>

#include "common/includes.h"
#include "system/movie.h"
#include "game/yw.h"
#include "game/yw_internal.h"
#include "gui/lstvw.h"
#include "gui/font.h"
#include "gui/button.h"
#include "platform/windp.h"
#include "common/env.h"
#include "nucleus/loaders.h"
#include "nucleus/ilbm.h"
#include "system/inivals.h"
#include "common/utils.h"

enum class BaseListParsePolicy
{
    LEGACY,
    STRICT_LOOSE
};

struct BaseListLoadResult
{
    NC_STACK_base *base = nullptr;
    size_t entryCount = 0;
    size_t errorSlot = 0;
    size_t errorLine = 0;
    std::string errorToken;
    std::string errorReason;
};

struct SetLooseVisprotoCandidate
{
    NC_STACK_base *base = nullptr;
    size_t entryCount = 0;
    IFFile::SetLooseOverride overrideInfo;
};

static BaseListLoadResult LoadBaseList(FSMgr::FileHandle *fil, BaseListParsePolicy policy)
{
    BaseListLoadResult result;
    if ( !fil )
    {
        result.errorToken = "<list>";
        result.errorReason = "could not open list file";
        return result;
    }

    NC_STACK_base *obj = Nucleus::CInit<NC_STACK_base>();
    if ( !obj )
    {
        result.errorToken = "<container>";
        result.errorReason = "could not create BASE list container";
        return result;
    }

    bool terminated = false;
    size_t lineNumber = 0;
    std::string line;

    while ( fil->ReadLine(&line) )
    {
        lineNumber++;
        std::string token;

        if ( policy == BaseListParsePolicy::STRICT_LOOSE )
        {
            std::string parsedLine = StrTrim(line);
            if ( parsedLine.empty() || parsedLine[0] == ';' || parsedLine[0] == '#' )
                continue;

            if ( parsedLine[0] == '>' )
            {
                std::string trailing = StrTrim(parsedLine.substr(1));
                if ( !trailing.empty() && trailing[0] != ';' && trailing[0] != '#' )
                {
                    result.errorSlot = result.entryCount;
                    result.errorLine = lineNumber;
                    result.errorToken = parsedLine;
                    result.errorReason = "unexpected content after list terminator";
                    obj->Delete();
                    return result;
                }

                terminated = true;
                continue;
            }

            if ( terminated )
            {
                result.errorSlot = result.entryCount;
                result.errorLine = lineNumber;
                result.errorToken = parsedLine;
                result.errorReason = "unexpected content after list terminator";
                obj->Delete();
                return result;
            }

            size_t pos = parsedLine.find_first_of(" \t;#\n\r");
            token = parsedLine.substr(0, pos);
        }
        else
        {
            if ( line.empty() || line[0] == '>' )
                break;

            size_t pos = line.find_first_of(" ;#\n\r");
            if ( pos != std::string::npos )
                line.erase(pos);

            if ( line.empty() )
                continue;

            token = line;
        }

        NC_STACK_base *kid = nullptr;
        if ( !StriCmp(token, "dummy.base") )
        {
            // VISPROTO uses dummy.base as an intentional empty slot.  It is not
            // a filesystem resource and must still occupy one VP index.  An
            // empty BASE mirrors that semantic without inventing an asset.
            kid = Nucleus::CInit<NC_STACK_base>();
        }
        else
        {
            std::string basName = fmt::sprintf("rsrc:objects/%s", token);
            kid = Utils::ProxyLoadBase(basName);
        }

        if ( !kid )
        {
            result.errorSlot = result.entryCount;
            result.errorLine = lineNumber;
            result.errorToken = token;
            result.errorReason = !StriCmp(token, "dummy.base")
                ? "could not create dummy VP placeholder"
                : "referenced BASE is missing or malformed";
            obj->Delete();
            return result;
        }

        obj->AddKid(kid);
        result.entryCount++;
    }

    if ( policy == BaseListParsePolicy::STRICT_LOOSE )
    {
        if ( !terminated )
        {
            result.errorSlot = result.entryCount;
            result.errorLine = lineNumber + 1;
            result.errorToken = "<end-of-file>";
            result.errorReason = "missing '>' list terminator";
            obj->Delete();
            return result;
        }

        if ( result.entryCount == 0 )
        {
            result.errorSlot = 0;
            result.errorLine = lineNumber;
            result.errorToken = "<none>";
            result.errorReason = "list contains no BASE entries";
            obj->Delete();
            return result;
        }
    }

    result.base = obj;
    return result;
}

NC_STACK_base * sub_44AD8C(const std::string &fname)
{
    FSMgr::FileHandle *fil = uaOpenFileAlloc(fname, "r");
    if ( !fil )
        return nullptr;

    BaseListLoadResult result = LoadBaseList(fil, BaseListParsePolicy::LEGACY);
    delete fil;

    if ( !result.base && !result.errorToken.empty() && result.errorToken[0] != '<' )
    {
        std::string basName = fmt::sprintf("rsrc:objects/%s", result.errorToken);
        ypa_log_out("init: Could not load %s.\n", basName.c_str());
    }

    return result.base;
}

static SetLooseVisprotoCandidate LoadSetLooseVisprotoCandidate()
{
    SetLooseVisprotoCandidate candidate;
    if ( !IFFile::FindSetLooseVisprotoListOverride("r",
                                                   &candidate.overrideInfo,
                                                   "load_set_base") )
        return candidate;

    FSMgr::FileHandle fil = FSMgr::iDir::openFile(candidate.overrideInfo.resolvedPath, "r");
    BaseListLoadResult result;
    if ( fil.OK() )
        result = LoadBaseList(&fil, BaseListParsePolicy::STRICT_LOOSE);
    else
    {
        result.errorToken = "<list>";
        result.errorReason = "could not open resolved loose list";
    }

    if ( !result.base )
    {
        std::string reason = fmt::sprintf("slot %zu, line %zu, token '%s': %s",
                                          result.errorSlot,
                                          result.errorLine,
                                          result.errorToken.c_str(),
                                          result.errorReason.c_str());
        IFFile::ReportSetLooseOverrideFailed(candidate.overrideInfo, reason);
        ypa_log_out("VP table: loose override invalid at slot %zu; keeping vanilla SET.BAS fallback.\n",
                    result.errorSlot);
        ypa_log_out("WARNING: OpenNeoUA SET loose VISPROTO rejected for Set %d (%s): %s; embedded SET.BAS fallback retained.\n",
                    candidate.overrideInfo.setId,
                    candidate.overrideInfo.resolvedPath.c_str(),
                    reason.c_str());
        return candidate;
    }

    candidate.base = result.base;
    candidate.entryCount = result.entryCount;
    return candidate;
}

static void ReportSetLooseVisprotoUsed(const SetLooseVisprotoCandidate &candidate)
{
    IFFile::ReportSetLooseOverrideUsed(candidate.overrideInfo);
    ypa_log_out("VP table: using loose VISPROTO.LST for Set%d.\n",
                candidate.overrideInfo.setId);
    ypa_log_out("OpenNeoUA SET loose VISPROTO used for Set %d: %s (%zu BASE entries).\n",
                candidate.overrideInfo.setId,
                candidate.overrideInfo.resolvedPath.c_str(),
                candidate.entryCount);
}

static bool ReplaceSetVisproto(NC_STACK_base *setBase, NC_STACK_base *replacement)
{
    if ( !setBase || !replacement )
        return false;

    BaseList &kids = setBase->GetKidList();
    if ( kids.empty() || !kids.front() )
        return false;

    NC_STACK_base *embeddedVisproto = kids.front();
    setBase->AddKid(replacement);

    BaseList::iterator replacementIt = kids.end();
    replacementIt--;
    kids.splice(kids.begin(), kids, replacementIt);

    embeddedVisproto->ChangeParentTo(nullptr, nullptr);
    embeddedVisproto->Delete();
    return true;
}

NC_STACK_base *load_set_base()
{
    // Retail/vanilla SET.BAS is authoritative when present.  OpenNeoUA may
    // replace only its VISPROTO child with a valid editable Loose/VISPROTO.LST;
    // a missing or invalid loose list must never make an otherwise valid SET
    // unloadable.  Scripts/VISPROTO.LST remains the legacy fragment fallback
    // used only when a complete set.base is unavailable.
    NC_STACK_base *base = NC_STACK_base::LoadBaseFromFile("rsrc:objects/set.base");
    SetLooseVisprotoCandidate looseVisproto = LoadSetLooseVisprotoCandidate();

    const bool usingLooseVisproto = looseVisproto.base != nullptr;
    NC_STACK_base *visproto = looseVisproto.base;
    looseVisproto.base = nullptr;

    if ( base )
    {
        if ( !visproto )
        {
            ypa_log_out("VP table: using embedded visproto.base from SET.BAS.\n");
            return base;
        }

        if ( ReplaceSetVisproto(base, visproto) )
        {
            ReportSetLooseVisprotoUsed(looseVisproto);
            return base;
        }

        // A structurally incomplete set.base cannot accept the loose override.
        // Keep the already-parsed loose table and continue through the original
        // fragment-load path instead of returning a broken SET container.
        ypa_log_out("WARNING: loaded SET has no replaceable VISPROTO child; trying fragment load.\n");
        base->Delete();
        base = nullptr;
    }

    ypa_log_out("init: no usable set.base, trying fragment load.\n");

    if ( !visproto )
    {
        ypa_log_out("VP table: trying legacy Scripts/VISPROTO.LST fragment fallback.\n");
        visproto = sub_44AD8C("rsrc:scripts/visproto.lst");
    }

    if ( !visproto )
        return nullptr;

    base = Nucleus::CInit<NC_STACK_base>();
    if ( !base )
    {
        visproto->Delete();
        return nullptr;
    }

    base->AddKid(visproto);

    NC_STACK_base *lego = NC_STACK_base::LoadBaseFromFile("rsrc:objects/lego.base");
    if ( !lego )
    {
        ypa_log_out("init: no lego.base, trying single load.\n");
        lego = sub_44AD8C("rsrc:scripts/set.sdf");
    }
    if ( !lego )
    {
        base->Delete();
        return nullptr;
    }
    base->AddKid(lego);

    NC_STACK_base *slurp = NC_STACK_base::LoadBaseFromFile("rsrc:objects/slurp.base");
    if ( !slurp )
    {
        ypa_log_out("init: no slurp.base, trying single load.\n");
        slurp = sub_44AD8C("rsrc:scripts/slurps.lst");
    }
    if ( !slurp )
    {
        base->Delete();
        return nullptr;
    }
    base->AddKid(slurp);

    if ( usingLooseVisproto )
        ReportSetLooseVisprotoUsed(looseVisproto);
    else
        ypa_log_out("VP table: using Scripts/VISPROTO.LST fragment fallback.\n");

    return base;
}

// Last-resort texture source of an external BASE: the SET.BAS of another set (Set1). It is
// loaded only when a texture is found nowhere else and released right after the lookup;
// the texture that was taken stays alive through its own reference.
static NC_STACK_base *g_fallbackArchive = nullptr;

static void yw_FallbackArchiveLoad(int setId)
{
    if ( g_fallbackArchive )
        return;

    const std::vector<std::string> scopes = IFFile::SuspendExternalBaseResourceScopes();
    const std::string previous = Common::Env.SetPrefix("rsrc", fmt::sprintf("data:set%d", setId));
    g_fallbackArchive = NC_STACK_base::LoadBaseFromFile("rsrc:objects/set.base");
    Common::Env.SetPrefix("rsrc", previous);
    IFFile::RestoreExternalBaseResourceScopes(scopes);
}

static void yw_FallbackArchiveRelease()
{
    if ( !g_fallbackArchive )
        return;

    g_fallbackArchive->Delete();
    g_fallbackArchive = nullptr;
}

static const bool g_fallbackArchiveHooks = []
{
    NC_STACK_rsrc::FallbackArchiveLoad = yw_FallbackArchiveLoad;
    NC_STACK_rsrc::FallbackArchiveRelease = yw_FallbackArchiveRelease;
    return true;
}();

int sub_44A12C(NC_STACK_ypaworld *yw, NC_STACK_base *base)
{
    for( NC_STACK_base * kd : base->GetKidList() )
    {
        yw->_vhclModels.push_back(kd);
        kd->SetVizLimit(yw->_normalVizLimit);
        kd->SetFadeLength(yw->_normalFadeLength);
    }

    return 1;
}

int yw_parse_lego(NC_STACK_ypaworld *yw, FSMgr::FileHandle *fil, NC_STACK_base *base)
{
    /* TODO:
     * Make base cache by names and search of set.sdf base by name, not by index
     */

    int id = 0;
    for( NC_STACK_base *& bs : base->GetKidList() )
    {
        if ( (size_t)id >= yw->_legoArray.size() )
        {
            ypa_log_out("Too many LEGO models in set.base (limit %u)!\n", (unsigned)yw->_legoArray.size());
            return 0;
        }
        yw->_legoArray[id].Base = bs;
        bs->SetVizLimit(yw->_normalVizLimit);
        bs->SetFadeLength(yw->_normalFadeLength);
        bs->SetStatic(true);
        id++;
    }
    yw->_setLegoCount = id;

    id = 0;
    std::string line;
    while ( fil->ReadLine(&line) && !line.empty() && line[0] != '>' )
    {
        size_t pos = line.find_first_of(";#\n\r");
        if ( pos != std::string::npos )
            line.erase(pos);

        Stok parse(line, " \t");
        std::string token;
        if ( parse.GetNext(&token) ) // base file name: only a label, kept for .sector lookups
        {
            if ( (size_t)id >= yw->_legoArray.size() )
            {
                ypa_log_out("Too many legos (limit %u)!\n", (unsigned)yw->_legoArray.size());
                return 0;
            }
            TLego &lego = yw->_legoArray[id];
            lego.Name = token;
            if ( !parse.GetNext(&token) )
                return 0;

            lego.CollisionName = token;
            NC_STACK_sklt *skelet = Nucleus::CInit<NC_STACK_sklt>({{NC_STACK_rsrc::RSRC_ATT_NAME, token}});
            if ( !skelet )
            {
                ypa_log_out("Couldn't load sklt (%s)\n", token.c_str());
                return 0;
            }

            lego.CollisionSkelet = skelet;

            if ( !parse.GetNext(&token) )
                return 0;

            // Not used

            if ( !parse.GetNext(&token) )
                return 0;

            lego.GUIElementID = std::stol(token, nullptr, 0);

            if ( !parse.GetNext(&token) )
                return 0;

            lego.Shield = std::stol(token, nullptr, 0);

            if ( !parse.GetNext(&token) )
                return 0;

            const long collisionMode = std::stol(token, nullptr, 0);
            lego.CollisionMode = collisionMode == 1 || collisionMode == 2 ? (uint8_t)collisionMode : 0;
            switch( collisionMode )
            {
            default:
            case 0:
                lego.UseCollisionSkelet = lego.CollisionSkelet;
                break;

            case 1:
                lego.UseCollisionSkelet = yw->_colsubSkeleton;
                break;

            case 2:
                lego.UseCollisionSkelet = yw->_colcompSkeleton;
                break;
            }

            lego.Explosions.clear();

            int fxindex = 0;
            while ( 1 )
            {
                if ( !parse.GetNext(&token) )
                    break;

                lego.Explosions.emplace_back();
                TLego::ExFX &fx = lego.Explosions.back();

                fx.Index = fxindex;
                const long effectId = std::stol(token, nullptr, 0);
                fx.ObjectID = effectId >= 0 && effectId <= 65535 ?
                    static_cast<uint16_t>(effectId) : 0;

                if ( parse.GetNext(&token) )
                    fx.Position.x = std::stof(token, 0);

                if ( parse.GetNext(&token) )
                    fx.Position.z = -std::stof(token, 0);

                if ( parse.GetNext(&token) )
                    fx.Position.y = -std::stof(token, 0);

                fxindex++;
            }

            id++;
        }
    }
    yw->_setLegoCount = std::max(yw->_setLegoCount, (size_t)id);
    return 1;
}

int yw_parse_subSect(NC_STACK_ypaworld *yw, FSMgr::FileHandle *fil)
{
    int id = 0;
    std::string line;
    while ( fil->ReadLine(&line) && !line.empty() && line[0] != '>' )
    {
        size_t pos = line.find_first_of(";#\n\r");
        if ( pos != std::string::npos )
            line.erase(pos);

        Stok parse(line, " \t");
        std::string token;
        if ( parse.GetNext(&token) )
        {
            if ( (size_t)id >= yw->_subSectorArray.size() )
            {
                ypa_log_out("Too many sub sector defs (limit %u)!\n", (unsigned)yw->_subSectorArray.size());
                return 0;
            }
            TSubSectorDesc *ssec = &yw->_subSectorArray[id];
            for (size_t state = 0; state < ssec->HPModels.size(); ++state)
            {
                try
                {
                    size_t end = 0;
                    const long model = std::stol(token, &end, 0);
                    if (end != token.size() || model < 0 || (size_t)model >= yw->_legoArray.size())
                        return 0;
                    ssec->HPModels[state] = (uint16_t)model;
                }
                catch (...)
                {
                    return 0;
                }
                if (state + 1 < ssec->HPModels.size() && !parse.GetNext(&token))
                    return 0;
            }

            if ( !parse.GetNext(&token) )
                return 0;

            if ( token.at(0) > '0' && token.at(0) == '1' )
                ssec->StartHealth = 255;
            else
                ssec->StartHealth = 0;
            id++;
        }
    }
    yw->_setPieceCount = id;
    return 1;
}

int yw_parse_sektor(NC_STACK_ypaworld *yw, FSMgr::FileHandle *fil)
{
    auto parseArrayIndex = [](const std::string &token, size_t limit, int *result) -> bool
    {
        try
        {
            size_t pos = 0;
            const long value = std::stol(token, &pos, 0);
            if ( token.find_first_not_of(" \t\r\n", pos) != std::string::npos ||
                 value < 0 || (size_t)value >= limit )
                return false;

            *result = (int)value;
            return true;
        }
        catch (...)
        {
            return false;
        }
    };

    std::string line;
    while ( fil->ReadLine(&line) && !line.empty() && line[0] != '>' )
    {
        std::string tmp = line;

        size_t pos = tmp.find_first_of(";#\n\r");
        if ( pos != std::string::npos )
            tmp.erase(pos);

        Stok parse(tmp, " \t");
        std::string token;
        if ( parse.GetNext(&token) )
        {
            int sectorId = -1;
            if ( !parseArrayIndex(token, yw->_secTypeArray.size(), &sectorId) )
            {
                ypa_log_out("Error reading '%s': sector id outside 0..255, line '%s'.\n",
                            "set.sdf", line.c_str());
                return 0;
            }

            TSectorDesc *sektp = &yw->_secTypeArray[sectorId];

            if ( !parse.GetNext(&token) )
            {
                ypa_log_out("Error reading '%s', line '%s'.\n", "set.sdf", line.c_str());
                return 0;
            }

            sektp->SectorType = std::stol(token, nullptr, 0);

            if ( !parse.GetNext(&token) )
            {
                ypa_log_out("Error reading '%s', line '%s'.\n", "set.sdf", line.c_str());
                return 0;
            }

            sektp->SurfaceType = std::stol(token, nullptr, 0);

            if ( !parse.GetNext(&token) )
            {
                ypa_log_out("Error reading '%s', line '%s'.\n", "set.sdf", line.c_str());
                return 0;
            }

            sektp->GUIElementID = std::stol(token, nullptr, 0);
            sektp->SubSectors.fill(nullptr);

            const int count = sektp->SectorType == 1 ? 1 : 9;
            for (int i = 0; i < count; i++)
            {
                if ( !parse.GetNext(&token) )
                {
                    ypa_log_out("Error reading '%s', line '%s'.\n", "set.sdf", line.c_str());
                    return 0;
                }

                int subSectorId = -1;
                if ( !parseArrayIndex(token, yw->_subSectorArray.size(), &subSectorId) )
                {
                    ypa_log_out("Error reading '%s': subsector id outside 0..%u, line '%s'.\n",
                                "set.sdf", (unsigned)yw->_subSectorArray.size() - 1, line.c_str());
                    return 0;
                }

                if ( count == 1 )
                {
                    sektp->SubSectors.At(0, 0) = &yw->_subSectorArray[subSectorId];
                }
                else
                {
                    const int xx = i % 3;
                    const int yy = i / 3;
                    sektp->SubSectors.At(xx, 2 - yy) = &yw->_subSectorArray[subSectorId];
                }
            }
        }
    }
    return 1;
}

int sub_44A97C(NC_STACK_ypaworld *yw, NC_STACK_base *base)
{
    BaseList &kid_list = base->GetKidList();
    BaseList::iterator it = kid_list.begin();

    for (int i = 0; i < 2; i++)
    {
        for (int j = 0; j < 6; j++)
        {
            for (int k = 0; k < 6; k++)
            {
                if ( it == kid_list.end() )
                {
                    ypa_log_out("Too few slurps in slurp child.\n");
                    return 0;
                }
                (*it)->SetVizLimit(yw->_normalVizLimit);
                (*it)->SetFadeLength(yw->_normalFadeLength);
                (*it)->SetStatic(true);

                if (i == 0)
                    yw->_fillersHorizontal(j, k) = *it;
                else if (i == 1)
                    yw->_fillersVertical(j, k) = *it;

                it++;
            }
        }
    }

    std::string oldRsrc = Common::Env.SetPrefix("rsrc", "data:mc2res");

    NC_STACK_skeleton *tmp_skel = Nucleus::CInit<NC_STACK_sklt>( {{NC_STACK_rsrc::RSRC_ATT_NAME, std::string("Skeleton/ColSide.sklt")}} );
    if ( !tmp_skel )
    {
        ypa_log_out("Couldn't create side collision sklt.\n");
        return 0;
    }

    yw->_fillerSide = tmp_skel;

    tmp_skel = Nucleus::CInit<NC_STACK_sklt>( {{NC_STACK_rsrc::RSRC_ATT_NAME, std::string("Skeleton/ColCross.sklt")}} );
    if ( !tmp_skel )
    {
        ypa_log_out("Couldn't create cross collision sklt.\n");
        return 0;
    }

    yw->_fillerCross = tmp_skel;

    Common::Env.SetPrefix("rsrc", oldRsrc);

    return 1;
}

int yw_InitMouseStuff(NC_STACK_ypaworld *yw)
{
    const std::array<std::string, 11> pointerFiles
    {
        "pointers/pointer.ilbm",
        "pointers/cancel.ilbm",
        "pointers/select.ilbm",
        "pointers/attack.ilbm",
        "pointers/goto.ilbm",
        "pointers/disk.ilbm",
        "pointers/new.ilbm",
        "pointers/add.ilbm",
        "pointers/control.ilbm",
        "pointers/beam.ilbm",
        "pointers/build.ilbm"
    };

    std::string oldRsrc = Common::Env.SetPrefix("rsrc", "data:mc2res");

    for (int i = 0; i < 11; i++)
    {
        if (yw->_mousePointers[i])
            yw->_mousePointers[i]->Delete();

        yw->_mousePointers[i] = Utils::ProxyLoadImage({
            {NC_STACK_rsrc::RSRC_ATT_NAME, pointerFiles.at(i)},
            {NC_STACK_bitmap::BMD_ATT_CONVCOLOR, (int32_t)1}});
        if ( !yw->_mousePointers[i] )
        {
            ypa_log_out("yw_select.c/yw_InitMouseStuff()\n");
            Common::Env.SetPrefix("rsrc", oldRsrc);
            return 0;
        }
    }

    GFX::displ_arg263 arg_263;

    arg_263.bitm = 0;
    arg_263.pointer_id = 0;
    GFX::Engine.SetCursor(arg_263.pointer_id, 0);

    if (yw->_mousePointers[0])
        arg_263.bitm = yw->_mousePointers[0]->GetBitmap();
    arg_263.pointer_id = 1;
    GFX::Engine.SetCursor(arg_263.pointer_id, 0);

    Common::Env.SetPrefix("rsrc", oldRsrc);
    return 1;
}

int NC_STACK_ypaworld::yw_LoadSet(int setID)
{
    _mouseGrabbed = false;

    std::string oldRsrc = Common::Env.SetPrefix("rsrc", "data:mc2res");

    GFX::Engine.display_func271(nullptr);

    _colsubSkeleton = Nucleus::CInit<NC_STACK_sklt>({{NC_STACK_rsrc::RSRC_ATT_NAME, std::string("skeleton/colsub.sklt")}});
    if ( !_colsubSkeleton )
    {
        ypa_log_out("Couldn't load <skeleton/colsub.sklt>, set %d.\n", setID);
        return 0;
    }

    _colcompSkeleton = Nucleus::CInit<NC_STACK_sklt>({{NC_STACK_rsrc::RSRC_ATT_NAME, std::string("skeleton/colcomp.sklt")}});
    if ( !_colcompSkeleton )
    {
        ypa_log_out("Couldn't load <skeleton/colcomp.sklt>, set %d.\n", setID);
        return 0;
    }

    Common::Env.SetPrefix("rsrc", fmt::sprintf("data:set%d", setID));

    if ( setID != _setId )
    {
        // External sectors hold SET textures too: release them before the SET changes.
        ClearExternalSectors();
        ClearSharedExternalBases();
        ClearSharedExternalMeshes();
    }

    if ( !GFX::Engine.LoadPalette("palette/standard.pal") )
        ypa_log_out("WARNING: Could not load set default palette!\n");

    if ( setID != _setId && setID != 46 )
    {
        if ( _setData )
        {
            ypa_log_out("yw_LoadSet(): killing set object %d\n", _setId);
            _setData->Delete();
            _setData = nullptr;
            _setId = 0;
        }

        _setData = load_set_base();
        if ( !_setData )
        {
            _setId = 0;
            ypa_log_out("yw_LoadSet(): loading set object %d failed\n", setID);
            Common::Env.SetPrefix("rsrc", oldRsrc);
            return 0;
        }

        _setData->MakeVBO();

        _setId = setID;
        ypa_log_out("yw_LoadSet(): loaded set object %d ok\n", setID);
    }


    if ( setID != 46 )
    {
        // Same SET already cleared above on mismatch: preserve loaded sector BASEs across reloads.
        ClearExternalSectors(true);
        FSMgr::FileHandle* fil = uaOpenFileAlloc("rsrc:scripts/set.sdf", "r");
        if ( !fil )
        {
            ypa_log_out("Couldn't open set description file, set %d!\n", setID);
            return 0;
        }

        int kid_id = 0;

        for( NC_STACK_base *& bs : _setData->GetKidList() )
        {
            if ( kid_id == 0 )
            {
                if ( !sub_44A12C(this, bs) )
                {
                    delete fil;
                    return 0;
                }
            }
            else if ( kid_id == 1 )
            {
                if ( !yw_parse_lego(this, fil, bs) )
                {
                    delete fil;
                    return 0;
                }

                if ( !yw_parse_subSect(this, fil) )
                {
                    delete fil;
                    return 0;
                }

                if ( !yw_parse_sektor(this, fil) )
                {
                    delete fil;
                    return 0;
                }
            }
            else if ( kid_id == 2 )
            {
                if ( !sub_44A97C(this, bs) )
                {
                    delete fil;
                    return 0;
                }
            }

            kid_id++;
        }

        delete fil;

        LoadOverrideModels();
        LoadExternalSectors();
    }

    _tracyBitmap = Utils::ProxyLoadImage( {{NC_STACK_rsrc::RSRC_ATT_NAME, std::string("remap/tracyrmp.ilbm")}} );
    if ( !_tracyBitmap )
    {
        ypa_log_out("Couldn't load tracy remap table, set %d.\n", setID);
        return 0;
    }

    _shadermpBitmap = Utils::ProxyLoadImage( {{NC_STACK_rsrc::RSRC_ATT_NAME, std::string("remap/shadermp.ilbm")}} );
    if ( !_shadermpBitmap )
    {
        ypa_log_out("Couldn't load shade remap table, set %d.\n", setID);
        return 0;
    }

    GFX::Engine.SetTracyRmp( _tracyBitmap->GetBitmap() );
    GFX::Engine.SetShadeRmp( _shadermpBitmap->GetBitmap() );

    _beeBox = NC_STACK_base::LoadBaseFromFile("rsrc:objects/beebox.base");
    if ( !_beeBox )
    {
        ypa_log_out("Couldn't load bbox object, set %d.\n", setID);
        return 0;
    }

    _beeBox->SetStatic(true);

    if ( setID == 46 || setID == 42 )
    {
        if ( load_fonts_and_icons() == 0 )
            return 0;
    }

    yw_InitMouseStuff(this);
    return 1;
}
