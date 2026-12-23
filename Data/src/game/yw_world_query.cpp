// World queries: ray and sphere intersections, sector lookups and collision tests.
#include <inttypes.h>
#include <string.h>
#include <math.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include "common/includes.h"
#include "game/yw.h"
#include "game/yw_internal.h"
#include "nucleus/loaders.h"
#include "gui/button.h"
#include "nucleus/amesh.h"
#include "gui/font.h"
#include "game/yparobo.h"
#include "platform/windp.h"
#include "platform/wav.h"
#include "game/yw_net.h"
#include "gui/uacommon.h"
#include "gui/root.h"
#include "gui/uamsgbox.h"
#include "common/env.h"
#include "system/inivals.h"
#include "system/gametime.h"
#include "system/framepacer.h"
#include "system/system.h"
#include "locale/locale.h"
#include "common/utils.h"
#include "common/crashdiag.h"
#include "world/energyfx.h"
#include "world/tools.h"
#include "game/yw_impl.h"
#include "game/yw_parts.h"

void NC_STACK_ypaworld::ypaworld_func136(ypaworld_arg136 *arg)
{
    arg->tVal = 2.0;
    arg->isect = 0;
    arg->hitCell = Common::Point(-1, -1);
    arg->hitCollisionType = 0;
    arg->hitSkelPos = vec3d(0.0, 0.0, 0.0);

    vec3d stpos = arg->stPos;

    float pos_xx = stpos.x + arg->vect.x;
    float pos_zz = stpos.z + arg->vect.z;

    int dx = (stpos.x + 150) / 300;
    int dxx = (pos_xx + 150) / 300;

    int dz = (-stpos.z + 150) / 300;

    int dzz = (-pos_zz + 150) / 300;

    int elems = 0;
    TSectorCollision a6[4];

    if ( dx == dxx && dz == dzz )
    {
        elems = 1;
        a6[0] = sub_44DBF8(dx, dz, dx, dz, arg->flags);
    }
    else if ( dx == dxx || dz == dzz )
    {
        elems = 2;
        a6[0] = sub_44DBF8(dx, dz, dx,  dz,  arg->flags);
        a6[1] = sub_44DBF8(dx, dz, dxx, dzz, arg->flags);
    }
    else
    {
        elems = 4;
        a6[0] = sub_44DBF8(dx, dz, dx,  dz,  arg->flags);
        a6[1] = sub_44DBF8(dx, dz, dx,  dzz, arg->flags);
        a6[2] = sub_44DBF8(dx, dz, dxx, dz,  arg->flags);
        a6[3] = sub_44DBF8(dx, dz, dxx, dzz, arg->flags);
    }

    for (int i = 0; i < elems; i++)
    {
        if ( a6[i].CollisionType )
        {
            if ( a6[i].CollisionType != 1)
                sub_44E07C(a6[i]);

            arg->stPos = stpos - a6[i].pos;

            sub_44D8B8(arg, a6[i]);

            if ( arg->isect )
                break;
        }
    }

    // OpenNeoUA custom: next to a dent the ground of a neighbouring square can
    // lie over this one (see TerrainCraterSpill). A ray that found nothing
    // also tries the dug surfaces of the squares around.
    if ( !arg->isect )
    {
        const int ring = std::max(TerrainCraterSpill(dx, dz), TerrainCraterSpill(dxx, dzz));
        if ( ring > 0 )
        {
            const vec3d unchanged = arg->stPos;
            for (int nz = std::min(dz, dzz) - ring; nz <= std::max(dz, dzz) + ring && !arg->isect; ++nz)
                for (int nx = std::min(dx, dxx) - ring; nx <= std::max(dx, dxx) + ring && !arg->isect; ++nx)
                {
                    // The ray's own squares were tried above.
                    if ( (nx == dx || nx == dxx) && (nz == dz || nz == dzz) )
                        continue;
                    TSectorCollision around = sub_44DBF8(dx, dz, nx, nz, arg->flags);
                    if ( !around.CollisionType )
                        continue;
                    if ( around.CollisionType != 1 )
                        sub_44E07C(around);
                    // Only a dug surface can have moved.
                    if ( !around.craterGrid )
                        continue;
                    arg->stPos = stpos - around.pos;
                    sub_44D8B8(arg, around);
                }
            if ( !arg->isect )
                arg->stPos = unchanged;
        }
    }
}

void NC_STACK_ypaworld::ypaworld_func137(ypaworld_arg137 *arg)
{
    arg->coll_count = 0;

    vec3d pos = arg->pos;

    int dxx = (pos.x + 150) / 300;
    int dzz = (-pos.z + 150) / 300;
    int xxmr = (pos.x - arg->radius + 150) / 300;
    int zzmr = (-(pos.z - arg->radius) + 150) / 300;
    int xxpr = (pos.x + arg->radius + 150) / 300;
    int zzpr = (-(pos.z + arg->radius) + 150) / 300;

    TSectorCollision a6;

    for (int i = 0; i < 9; i++)
    {
        a6.CollisionType = 0;

        switch ( i )
        {
        case 0:
            a6 = sub_44DBF8(dxx, dzz, dxx, dzz, arg->field_30);
            break;

        case 1:
            if ( dxx != xxmr )
                a6 = sub_44DBF8(dxx, dzz, xxmr, dzz, arg->field_30);
            break;

        case 2:
            if ( dxx != xxpr )
                a6 = sub_44DBF8(dxx, dzz, xxpr, dzz, arg->field_30);
            break;

        case 3:
            if ( dzz != zzmr )
                a6 = sub_44DBF8(dxx, dzz, dxx, zzmr, arg->field_30);
            break;

        case 4:
            if ( dzz != zzpr )
                a6 = sub_44DBF8(dxx, dzz, dxx, zzpr, arg->field_30);
            break;

        case 5:
            if ( dxx != xxmr && dzz != zzmr )
                a6 = sub_44DBF8(dxx, dzz, xxmr, zzmr, arg->field_30);
            break;

        case 6:
            if ( dxx != xxpr && dzz != zzmr )
                a6 = sub_44DBF8(dxx, dzz, xxpr, zzmr, arg->field_30);
            break;

        case 7:
            if ( dxx != xxpr && dzz != zzpr )
                a6 = sub_44DBF8(dxx, dzz, xxpr, zzpr, arg->field_30);
            break;

        case 8:
            if ( dxx != xxmr && dzz != zzpr )
                a6 = sub_44DBF8(dxx, dzz, xxmr, zzpr, arg->field_30);
            break;
        }

        if ( a6.CollisionType )
        {
            if ( a6.CollisionType != 1 )
                sub_44E07C(a6);

            arg->pos = pos - a6.pos;

            ypaworld_func137__sub0(arg, a6);
        }
    }
}

void NC_STACK_ypaworld::ypaworld_func138(void *arg)
{
    dprintf("MAKE ME %s\n","ypaworld_func138");
}

void NC_STACK_ypaworld::ypaworld_func139(GuiBase *lstvw)
{
    if ( !(lstvw->flags & GuiBase::FLAG_WITH_ICON) )
        lstvw->flags &= ~GuiBase::FLAG_ICONIFED;

    if ( lstvw->flags & GuiBase::FLAG_IN_LIST )
        ypaworld_func140(lstvw);

    lstvw->Attach(_guiActive);

    lstvw->flags |= GuiBase::FLAG_IN_LIST;

    if ( lstvw->flags & GuiBase::FLAG_WITH_ICON )
        lstvw->iconBox.pobject = lstvw;

    lstvw->pobject = lstvw;

    if ( lstvw->flags & GuiBase::FLAG_ICONIFED )
        Input::Engine.AddClickBoxFront(&lstvw->iconBox);
    else if ( lstvw->IsOpen() )
        Input::Engine.AddClickBoxFront(lstvw);
}

void NC_STACK_ypaworld::ypaworld_func140(GuiBase *lstvw)
{
    if ( lstvw->flags & GuiBase::FLAG_IN_LIST )
    {
        lstvw->Detach();

        lstvw->flags &= ~GuiBase::FLAG_IN_LIST;

        if ( lstvw->flags & GuiBase::FLAG_ICONIFED )
            Input::Engine.RemClickBox(&lstvw->iconBox);
        else if ( lstvw->IsOpen() )
            Input::Engine.RemClickBox(lstvw);
    }
}

void NC_STACK_ypaworld::ypaworld_func143(void *arg)
{
    dprintf("MAKE ME %s\n","ypaworld_func143");
}

void NC_STACK_ypaworld::ypaworld_func144(NC_STACK_ypabact *bacto)
{
    if ( bacto->_bact_type == BACT_TYPES_MISSLE )
    {
        if ( bacto->_primTtype )
            ypa_log_out("OH NO! The DEATH CACHE BUG is back!\n");
        if ( bacto->_secndTtype == BACT_TGT_TYPE_UNIT )
        {
            setTarget_msg clear;
            clear.tgt_type = BACT_TGT_TYPE_NONE;
            clear.priority = 1;
            bacto->SetTarget(&clear);
        }
    }

    SFXEngine::SFXe.StopCarrier(&bacto->_soundcarrier);

    newMaster_msg cache;
    cache.bact = nullptr;
    cache.list = &_deadCacheList;

    bacto->SetNewMaster(&cache);

    bact_arg80 v6;
    v6.pos.x = 600.0;
    v6.pos.y = -50000.0;
    v6.pos.z = -600.0;
    v6.field_C = 2;

    bacto->SetPosition(&v6);

    bacto->_status_flg |= BACT_STFLAG_NORENDER;
}

size_t NC_STACK_ypaworld::ypaworld_func145(NC_STACK_ypabact *bact)
{
    if ( _viewerBact )
    {
        Common::Point dist = _viewerBact->_cellId.AbsDistance( bact->_cellId );
        if ( dist.x + dist.y <= (_renderSectors - 1) / 2 )
            return 1;
    }

    for ( NC_STACK_ypabact* &station : _unitsList ) //Robos
    {
        if ( station->_status_flg & BACT_STFLAG_ISVIEW )
        {
            Common::Point dist = station->_cellId.AbsDistance( bact->_cellId );
            if ( dist.x + dist.y <= (_renderSectors - 1) / 2 )
                return 1;
        }


        for ( NC_STACK_ypabact* &comm : station->_kidList ) // Squad comms
        {
            if ( comm->_status_flg & BACT_STFLAG_ISVIEW )
            {
                Common::Point dist = comm->_cellId.AbsDistance( bact->_cellId );
                if ( dist.x + dist.y <= (_renderSectors - 1) / 2 )
                    return 1;
            }


            for ( NC_STACK_ypabact* &unit : comm->_kidList ) // Squad units
            {
                if ( unit->_status_flg & BACT_STFLAG_ISVIEW )
                {
                    Common::Point dist = unit->_cellId.AbsDistance( bact->_cellId );
                    if ( dist.x + dist.y <= (_renderSectors - 1) / 2 )
                        return 1;
                }
            }
        }
    }

    return 0;
}

size_t NC_STACK_ypaworld::ypaworld_func148(ypaworld_arg148 *arg)
{
    if (  !arg->field_C
       && !_allowMultiBuildLevel
       && IsAnyBuildingProcess(arg->owner))
            return false;

    cellArea &cell = _cells(arg->CellId);

    bool UserInSec = false;

    for ( NC_STACK_ypabact* &node : cell.unitsList )
    {

        if ( _userUnit == node || node->_bact_type == BACT_TYPES_ROBO)
        {
            UserInSec = true;
            break;
        }
    }

    if ( _userUnit  &&  &cell == _userUnit->_pSector )
        UserInSec = true;

    if (cell.IsBorder())
        return 0;

    // Capture the Flag: nobody builds on a flag's home.
    if ( !arg->field_C && ArenaIsFlagHome(arg->CellId) )
        return 0;

    if ( cell.PurposeType == cellArea::PT_CONSTRUCTING )
        return 0;
    else if ( UserInSec  && !arg->field_C )
        return 0;
    else if ( cell.PurposeType == cellArea::PT_POWERSTATION )
        PowerStationErase(&cell);
    else if ( (cell.PurposeType == cellArea::PT_TECHUPGRADE || cell.PurposeType == cellArea::PT_GATECLOSED || cell.PurposeType == cellArea::PT_GATEOPENED) && !arg->field_C )
        return 0;
    else if ( cell.PurposeType == cellArea::PT_TECHDEACTIVE && _isNetGame )
        return 0;

    if ( arg->field_C )
    {
        sb_0x456384(arg->CellId, arg->owner, arg->blg_ID, arg->field_18 & 1);
    }
    else
    {
        DestroyAllGunsInSector(&cell);

        if ( !BuildingConstructBegin(&cell, arg->blg_ID, arg->owner, World::CVBuildConstructTime) )
            return 0;
    }

    return 1;
}

void NC_STACK_ypaworld::ypaworld_func149(ypaworld_arg136 *arg)
{
    arg->tVal = 2.0;
    arg->isect = 0;

    vec3d stpos = arg->stPos;

    int v33 = (stpos.x + 150.0) / 75.0 * 16384.0;
    int v34 = (stpos.z - 150.0) / 75.0 * 16384.0;

    float v36 = fabs(arg->vect.x);
    float v39 = fabs(arg->vect.z);

    int v31;
    int v32;
    float v37;

    if ( v36 != 0.0 || v39 != 0.0 )
    {
        if ( v36 <= v39 )
        {
            v32 = (v36 / v39 * 16384.0);

            if ( arg->vect.x < 0.0 )
                v32 = -v32;

            if ( arg->vect.z >= 0.0 )
                v31 = 16384;
            else
                v31 = -16384;

            v37 = v39;
        }
        else
        {
            if ( arg->vect.x >= 0.0 )
                v32 = 16384;
            else
                v32 = -16384;

            v31 = (v39 / v36 * 16384.0);

            if ( arg->vect.z < 0.0 )
                v31 = -v31;

            v37 = v36;
        }
    }
    else
    {
        v31 = 0;
        v37 = 0.0;
        v32 = 0;
    }

    int a2a = v33 >> 16;
    int a3a = -v34 >> 16;

    TSectorCollision a6;
    int v10, v11;

    do // Don't like this :E
    {
        v10 = v33 >> 16;
        v11 = -v34 >> 16;

        a6 = sub_44DBF8(a2a, a3a, v10, v11, arg->flags);

        if ( a6.CollisionType )
        {
            if ( a6.CollisionType != 1 )
                sub_44E07C(a6);

            arg->stPos = stpos - a6.pos;

            sub_44D8B8(arg, a6);

            if ( arg->isect )
                return;
        }

        do // Don't like this :E
        {
            v37 -= 75.0;
            v33 += v32;
            v34 += v31;
        }
        while ( v33 >> 16 == v10 && -v34 >> 16 == v11 && v37 > 0.0 );

    }
    while( v37 > 0.0 );

    int v24 = ((int)((arg->vect.x + stpos.x + 150.0) / 75.0 * 16384.0)) >> 16;
    int v27 = ((int)((arg->vect.z + stpos.z - 150.0) / 75.0 * 16384.0)) >> 16;

    if ( v24 != v10 || -v27 != v11 )
    {
        a6 = sub_44DBF8(a2a, a3a, v24, -v27, arg->flags);

        if ( a6.CollisionType )
        {
            if ( a6.CollisionType != 1 )
                sub_44E07C(a6);

            arg->stPos = stpos - a6.pos;

            sub_44D8B8(arg, a6);
        }
    }
}

void NC_STACK_ypaworld::ypaworld_func150(yw_arg150 *arg)
{
    arg->field_24 = nullptr;
    const double range = arg->field_18.length();
    arg->field_28 = 0.0f;
    if (!arg->pos.IsFinite() || !arg->field_18.IsFinite() ||
        !std::isfinite(range) || range <= 0.0 || range > std::numeric_limits<float>::max())
        return;

    arg->field_28 = static_cast<float>(range);
    const vec3d direction = arg->field_18 / range;
    const vec3d end = arg->pos + arg->field_18;
    if (!end.IsFinite()) return;

    // Finite ray/sphere entry, in double precision. Using the perpendicular
    // vector avoids cancellation for small targets far from the camera.
    const auto sphereHit = [&](const vec3d &center, double radius, float *distance)
    {
        if (!center.IsFinite() || !std::isfinite(radius) || radius <= 0.0)
            return false;
        const vec3d delta = center - arg->pos;
        if (!delta.IsFinite()) return false;
        const double radiusSq = radius * radius;
        double entry = 0.0;
        if (delta.square() > radiusSq)
        {
            const double along = delta.dot(direction);
            if (along < 0.0 || along - radius > range)
                return false;
            const double perpendicularSq = (delta - direction * along).square();
            if (!std::isfinite(perpendicularSq) || perpendicularSq > radiusSq)
                return false;
            entry = std::max(0.0, along - std::sqrt(radiusSq - perpendicularSq));
            if (!std::isfinite(entry) || entry > range)
                return false;
        }
        if (distance) *distance = static_cast<float>(entry);
        return true;
    };

    std::vector<NC_STACK_ypabact::TCollisionSphereWorld> spheres;
    const auto hitDistance = [&](NC_STACK_ypabact *actor, float &distance)
    {
        // Match the actual active hull (including wait/fire variants), not the
        // legacy centre radius. Never accept its enclosing sphere as a hit.
        if (_collisionScene && actor->HasCollisionShape() && !actor->CollisionsDisabled())
        {
            const double radius = actor->_collisionShape->radius;
            // A small outward allowance avoids floating-point edge rejection.
            if (!sphereHit(actor->GetBodyPosition(), radius + 0.01, nullptr))
                return false;
            Collision::Contact hit;
            if (!_collisionScene->Trace(actor, arg->pos, end, 0.0, &hit) ||
                !std::isfinite(hit.fraction) || hit.fraction < 0.0 || hit.fraction > 1.0)
                return false;
            distance = static_cast<float>(hit.fraction * range);
            return true;
        }

        // Non-physical actors remain selectable, as in vanilla. A missing
        // hull falls back to the authored compound spheres / legacy radius.
        if (actor->CollisionsDisabled() || !actor->getBACT_collNodes())
            return sphereHit(actor->_position, actor->_radius, &distance);

        // If a loaded hull has no scene, the compound broad radius is not
        // available through GetCollisionBroadRadius (it returns the hull radius).
        if (!actor->HasCollisionShape())
        {
            const double bound = std::max(actor->_radius, actor->GetCollisionBroadRadius());
            if (!sphereHit(actor->_position, bound + 0.01, nullptr))
                return false;
        }
        actor->GetCollisionSpheres(spheres, actor->_position, actor->_rotation, false);
        bool found = false;
        // Keep the legacy centre volume for Host Stations in addition to
        // their native robo_coll_* volumes; other compounds follow their
        // authored radius/compound rules.
        if (spheres.empty() || actor->_bact_type == BACT_TYPES_ROBO)
            found = sphereHit(actor->_position, actor->_radius, &distance);
        for (const auto &sphere : spheres)
        {
            float entry;
            if (sphereHit(sphere.center, sphere.radius, &entry) && (!found || entry < distance))
            {
                distance = entry;
                found = true;
            }
        }
        return found;
    };

    // Sector lists contain every active actor, including detached/preplaced
    // units. A hull or offset sphere can extend into a neighbouring sector:
    // looking only at sectors traversed by the ray loses those hits. The
    // cheap sphere rejection above limits detailed tests to nearby candidates.
    for (cellArea &cell : _cells)
    {
        for (NC_STACK_ypabact *actor : cell.unitsList)
        {
            if (!actor || actor == arg->unit || actor->_isDummy ||
                actor->_status == BACT_STATUS_DEAD || actor->_status == BACT_STATUS_CREATE ||
                actor->_status == BACT_STATUS_BEAM || actor->_bact_type == BACT_TYPES_MISSLE)
                continue;
            if (arg->unit == _userUnit && _playerInHSGun && actor == _userRobo)
                continue;

            float entry;
            if (!hitDistance(actor, entry)) continue;

            NC_STACK_ypabact *best = arg->field_24;
            bool take = !best || entry < arg->field_28;
            // Preserve the existing mounted-module selection priority.
            if (best && actor->IsRoboGunOf(best)) take = true;
            else if (best && best->IsRoboGunOf(actor)) take = false;
            if (take)
            {
                arg->field_24 = actor;
                arg->field_28 = entry;
            }
        }
    }

    // Hidden, non-enterable or collisionless mounts use their carrier's HUD.
    // An explicitly exposed module remains a distinct target for mouse orders.
    NC_STACK_ypabact *picked = arg->field_24;
    for (int depth = 0; picked && depth < 8 && picked->_isUnitGunChild &&
                        !picked->IsExposedModule() &&
                        (picked->_unitGunNoSwitch || picked->CollisionsDisabled()); ++depth)
    {
        NC_STACK_ypabact *parent = picked->_parent;
        if (!parent || parent == picked || parent->_isDummy ||
            parent->_status == BACT_STATUS_DEAD || parent->_status == BACT_STATUS_CREATE ||
            parent->_status == BACT_STATUS_BEAM)
            break;
        picked = parent;
    }
    arg->field_24 = picked;
}
