// NC_STACK_base: scene-graph node with kids, transform and polygon data (a model).
#include <algorithm>
#include <cmath>

#include "common/includes.h"

#include "nucleus/nucleas.h"

#include "common/utils.h"
#include "system/inpt.h"

#include "nucleus/bitmap.h"
#include "nucleus/base.h"
#include "nucleus/skeleton.h"
#include "nucleus/ade.h"
#include "nucleus/embed.h"

#include "system/gfx.h"
#include "system/inivals.h"
#include "nucleus/particle.h"

namespace
{
class SetLooseBaseObjectScope
{
public:
    explicit SetLooseBaseObjectScope(bool active) : _active(active)
    {
        if (_active)
            IFFile::BeginSetLooseBaseObjectScope();
    }

    ~SetLooseBaseObjectScope()
    {
        if (_active)
            IFFile::EndSetLooseBaseObjectScope();
    }

private:
    bool _active = false;
};
}

size_t NC_STACK_base::Init(IDVList &stak)
{
    if ( !NC_STACK_nucleus::Init(stak) )
        return 0;

    _ADES.clear();
    _KIDS.clear();

    _transform.Scale = vec3d(1.0, 1.0, 1.0);

    _transform.MakeScaleRotationMatrix();

    _visLimit = 4096;

    _renderMsg.fadeStart = 3496.0;
    _renderMsg.fadeLength = 600.0;
    _renderMsg.ambientLight = 255;

    ___svdFlags |= (FLAG_RENDERALL | FLAG_FOLLOWPARENT);
    _transform.flags |= TF::TForm3D::FLAG_FOLLOW_PARENT;

    return 1;
}

size_t NC_STACK_base::Deinit()
{
    if (_skeleton)
        _skeleton->Delete();

    while (!_ADES.empty())
    {
        NC_STACK_ade * ade = _ADES.front();
        _ADES.pop_front();

        ade->AttachedTo = nullptr; //Clear ade attached, because we do erase in this list
        ade->Delete();
    }

    if ( _parent )
        _parent->_KIDS.remove(this);

    while (!_KIDS.empty())
    {
        NC_STACK_base * kid = _KIDS.front();
        _KIDS.pop_front();

        kid->_parent = nullptr; //Clear kid parent field, because we do erase in this list
        kid->Delete();
    }

    if ( _embed )
        _embed->Delete();

    return NC_STACK_nucleus::Deinit();
}

int NC_STACK_base::ReadIFFTagSTRC(IFFile *mfile)
{
    int16_t readVersion;
    vec3d pos;
    vec3d scale;
    int16_t ax;
    int16_t ay;
    int16_t az;
    int32_t visLimit;
    int32_t ambientLight;

    readVersion = mfile->readS16B();

    pos.x = mfile->readFloatB();
    pos.y = mfile->readFloatB();
    pos.z = mfile->readFloatB();

    ___svdMove.x = mfile->readFloatB();
    ___svdMove.y = mfile->readFloatB();
    ___svdMove.z = mfile->readFloatB();

    scale.x = mfile->readFloatB();
    scale.y = mfile->readFloatB();
    scale.z = mfile->readFloatB();

    ax = mfile->readS16B();
    ay = mfile->readS16B();
    az = mfile->readS16B();

    ___svdRx = mfile->readS16B();
    ___svdRy = mfile->readS16B();
    ___svdRz = mfile->readS16B();

    ___svdFlags = mfile->readS16B();
    mfile->readS16B();

    visLimit = mfile->readS32B();
    ambientLight = mfile->readS32B();

    if (mfile->readErr())
        return 0;

    if ( readVersion >= 1 )
    {
        SetPosition(pos);
        SetScale(scale);
        SetEulerRotation(ax, ay, az);

        SetParentFollow( (___svdFlags & FLAG_FOLLOWPARENT) != 0 );

        SetVizLimit( visLimit );
        SetAmbientLight( ambientLight );
    }
    return 1;
}

int NC_STACK_base::ReadIFFTagADES(IFFile *mfile)
{
    while ( 1 )
    {
        int v5 = mfile->parse();
        if ( v5 == -2 )
            break;
        if ( v5 )
            return 0;

        const IFFile::Context &chunk = mfile->GetCurrentChunk();

        if ( chunk.Is(TAG_FORM, TAG_OBJT) )
        {
            NC_STACK_ade *ade = dynamic_cast<NC_STACK_ade *>(LoadObjectFromIFF(mfile));
            if ( !ade )
                return 0;

            SetAde(ade);
        }
        else
        {
            mfile->skipChunk();
        }
    }
    return 1;
}

int NC_STACK_base::ReadIFFTagKIDS(IFFile *mfile)
{
    while ( 1 )
    {
        int v5 = mfile->parse();
        if ( v5 == -2 )
            break;
        if ( v5 )
            return 0;

        const IFFile::Context &chunk = mfile->GetCurrentChunk();

        if ( chunk.Is(TAG_FORM, TAG_OBJT) )
        {
            NC_STACK_base *objt = dynamic_cast<NC_STACK_base *>( LoadObjectFromIFF(mfile) );
            if ( !objt )
            {
                return 0;
            }
            AddKid(objt);
        }
        else
        {
            mfile->skipChunk();
        }
    }
    return 1;
}


size_t NC_STACK_base::LoadingFromIFF(IFFile **file)
{
    IFFile *mfile = *file;
    int obj_ok = 0;
    int STRC_readed = 0;

    while ( 1 )
    {
        int iff_res = mfile->parse();

        if ( iff_res == IFFile::IFF_ERR_EOC )
            break;

        if ( iff_res )
        {
            if ( obj_ok )
                Deinit();
            return 0;
        }

        const IFFile::Context &chunk = mfile->GetCurrentChunk();

        if ( chunk.Is(TAG_FORM, TAG_ROOT) )
        {
            obj_ok = NC_STACK_nucleus::LoadingFromIFF(file);

            if ( !obj_ok )
                return 0;

            _ADES.clear();
            _KIDS.clear();

            _transform.Scale = vec3d(1.0, 1.0, 1.0);


            _transform.MakeScaleRotationMatrix();

            _visLimit = 4096;
            _renderMsg.fadeStart = 3496.0;
            _renderMsg.fadeLength = 600.0;
        }
        else if ( chunk.Is(TAG_STRC) )
        {
            STRC_readed = 1;

            if ( !ReadIFFTagSTRC(mfile) )
            {
                Deinit();
                return 0;
            }
            mfile->parse();
        }
        else if ( chunk.Is(TAG_FORM, TAG_OBJT) )
        {
            if ( obj_ok )
            {
                if ( STRC_readed )
                {
                    NC_STACK_skeleton *skel = dynamic_cast<NC_STACK_skeleton *>(LoadObjectFromIFF(mfile));
                    if ( !skel )
                    {
                        Deinit();
                        return 0;
                    }
                    SetSkeleton(skel);
                }
                else
                {
                    _embed = LoadObjectFromIFF(mfile);
                }
            }
        }
        else if ( chunk.Is(TAG_FORM, TAG_ADES) )
        {
            if ( !ReadIFFTagADES(mfile) )
            {
                Deinit();
                return 0;
            }
        }
        else if ( chunk.Is(TAG_FORM, TAG_KIDS) )
        {
            if ( !ReadIFFTagKIDS(mfile) )
            {
                Deinit();
                return 0;
            }
        }
        else
        {
            mfile->skipChunk();
        }
    }

    RecalcInternal();
    MakeCoordsCache();

    return obj_ok;
}

size_t NC_STACK_base::SavingIntoIFF(IFFile **file)
{
    IFFile *mfile = *file;

    if ( mfile->pushChunk(TAG_BASE, TAG_FORM, -1) )
        return 0;

    if ( !NC_STACK_nucleus::SavingIntoIFF(file) )
        return 0;

    mfile->pushChunk(0, TAG_STRC, -1);

    mfile->writeS16B(1); // version
    mfile->writeFloatB(_transform.Pos.x);
    mfile->writeFloatB(_transform.Pos.y);
    mfile->writeFloatB(_transform.Pos.z);

    mfile->writeFloatB(___svdMove.x);
    mfile->writeFloatB(___svdMove.y);
    mfile->writeFloatB(___svdMove.z);

    mfile->writeFloatB(_transform.Scale.x);
    mfile->writeFloatB(_transform.Scale.y);
    mfile->writeFloatB(_transform.Scale.z);

    mfile->writeS16B(_transform.ax);
    mfile->writeS16B(_transform.ay);
    mfile->writeS16B(_transform.az);

    mfile->writeS16B(___svdRx);
    mfile->writeS16B(___svdRy);
    mfile->writeS16B(___svdRz);

    mfile->writeS16B(___svdFlags);

    mfile->writeS16B(0); // _un1

    mfile->writeS32B(_renderMsg.fadeStart + _renderMsg.fadeLength); // visLimit
    mfile->writeS32B(_renderMsg.ambientLight); // ambientLight

    mfile->popChunk();

    if ( _skeleton )
    {
        if ( !_skeleton->SaveObjectIntoIFF(mfile) )
            return 0;

        if ( !_ADES.empty() )
        {
            mfile->pushChunk(TAG_ADES, TAG_FORM, -1);
            for (NC_STACK_ade *ade : _ADES)
            {
                if ( !ade->SaveObjectIntoIFF(mfile) )
                    return 0;
            }
            mfile->popChunk();
        }
    }

    if ( !_KIDS.empty() )
    {
        mfile->pushChunk(TAG_KIDS, TAG_FORM, -1);

        for (NC_STACK_base *kid : _KIDS)
        {
            if ( !kid->SaveObjectIntoIFF(mfile) )
                return 0;
        }
        mfile->popChunk();
    }

    return mfile->popChunk() == IFFile::IFF_ERR_OK;
}

// Push parent info to kid
void NC_STACK_base::AddKid(NC_STACK_base *kid)
{
    if ( _skeleton )
        kid->ChangeParentTo(this, &_transform);
    else
        kid->ChangeParentTo(this, nullptr);
}

// Add object to parent kids list
void NC_STACK_base::ChangeParentTo(NC_STACK_base *parent, TF::TForm3D *parentTForm)
{
    if ( _parent )
        _parent->_KIDS.remove(this);

    _parent = parent;

    if ( _parent )
        _parent->_KIDS.push_back(this);

    _transform.Parent = parentTForm;
}

void NC_STACK_base::SetPosition(const vec3d &v, int flag)
{
    if (flag)
    {
        if ( flag & UF_X )
            _transform.Pos.x = v.x;
        if ( flag & UF_Y )
            _transform.Pos.y = v.y;
        if ( flag & UF_Z )
            _transform.Pos.z = v.z;
    }
}

void NC_STACK_base::ChangePosition(const vec3d &v, int flag)
{
    if (flag)
    {
        if ( flag & UF_X )
            _transform.Pos.x += v.x;
        if ( flag & UF_Y )
            _transform.Pos.y += v.y;
        if ( flag & UF_Z )
            _transform.Pos.z += v.z;
    }
}

void NC_STACK_base::SetEulerRotation(int32_t x, int32_t y, int32_t z, int flag)
{
    if (flag)
    {
        if ( flag & UF_X )
            _transform.ax = x;
        if ( flag & UF_Y )
            _transform.ay = y;
        if ( flag & UF_Z )
            _transform.az = z;

        _transform.MakeScaleRotationMatrix();
    }
}

void NC_STACK_base::ChangeEulerRotation(int32_t x, int32_t y, int32_t z, int flag)
{
    if (flag)
    {
        if ( flag & UF_X )
            _transform.ax += x;
        if ( flag & UF_Y )
            _transform.ay += y;
        if ( flag & UF_Z )
            _transform.az += z;

        _transform.MakeScaleRotationMatrix();
    }
}


void NC_STACK_base::SetScale(const vec3d &v, int flag)
{
    if ( flag )
    {
        if ( flag & UF_X )
            _transform.Scale.x = v.x;
        if ( flag & UF_Y )
            _transform.Scale.y = v.y;
        if ( flag & UF_Z )
            _transform.Scale.z = v.z;

        _transform.MakeScaleRotationMatrix();
    }
}

void NC_STACK_base::ChangeScale(const vec3d &v, int flag)
{
    if ( flag )
    {
        if ( flag & UF_X )
            _transform.Scale.x *= v.x;
        if ( flag & UF_Y )
            _transform.Scale.y *= v.y;
        if ( flag & UF_Z )
            _transform.Scale.z *= v.z;

        _transform.MakeScaleRotationMatrix();
    }
}

size_t NC_STACK_base::Render(baseRender_msg *arg, Instance * inst, bool doCopy /* = false */)
{
    int isVisible = 0;

    if ( _skeleton )
    {
        _transform.CalcGlobal();

        TF::TForm3D *view = TF::Engine.GetViewPoint();

        skeleton_arg_132 skel132;
        skel132.minZ = arg->minZ;
        skel132.maxZ = arg->maxZ;
        skel132.tform = view->CalcSclRot;

        if ( !(_transform.flags & TF::TForm3D::FLAG_NO_WRLD_ROT) )
            skel132.tform *= (_transform.TForm - view->CalcPos);
        else
            skel132.tform *= mat4x4(_transform.CalcPos - view->CalcPos);


        _renderMsg.timeStamp = arg->globTime;
        _renderMsg.frameTime = arg->frameTime;
        _renderMsg.minZ = arg->minZ;
        _renderMsg.maxZ = arg->maxZ;
        _renderMsg.ViewTForm = view;
        _renderMsg.OwnerTForm = &_transform;
        _renderMsg.flags = arg->flags;
        _renderMsg.tint = arg->particleTint;
        _renderMsg.colorizeTint = arg->particleColorizeTint;
        _renderMsg.particleScale = arg->particleScale;
        _renderMsg.particleSpin = arg->particleSpin;
        _renderMsg.particleLifetimeScale = arg->particleLifetimeScale;
        _renderMsg.particleTintAlphaAffectsAdditive = arg->particleTintAlphaAffectsAdditive;
        _renderMsg.particleSystem = arg->particleSystem;
        _renderMsg.debugPlayerParticles = arg->debugPlayerParticles;

        if (!inst)
            isVisible = _skeleton->skeleton_func132(&skel132);
        else
            isVisible = 1;

        float distance = skel132.tform.getTranslate().length();

        auto queueMesh = [&](GFX::TMesh &msh, bool applyTint)
        {
            if (!(arg->flags & GFX::RFLAGS_SHADOW_ONLY))
                arg->adeCount += msh.Indixes.size() / 3;
            GFX::TRenderNode& rend = GFX::Engine.AllocRenderNode();
            rend = GFX::TRenderNode( GFX::TRenderNode::TYPE_MESH );

            rend.Distance = distance;
            rend.Color = msh.Mat.Color;
            rend.ColorMul = applyTint
                ? arg->tint
                : GFX::TColorF(1.0, 1.0, 1.0, 1.0);
            rend.Colorize = applyTint && arg->colorizeTint;
            rend.VPFadeFactor = arg->vpFadeFactor;
            rend.Flags = msh.Mat.Flags;

            if ((msh.Mat.Flags & GFX::RFLAGS_DYNAMIC_TEXTURE) && msh.Mat.TexSource)
            {
                msh.Mat.TexSource->SetTime(arg->globTime, arg->frameTime);
                uint32_t frameid = msh.Mat.TexSource->GetCurrentFrameID();

                if (frameid < msh.CoordsCache.size())
                {
                    rend.Tex = msh.CoordsCache.at(frameid).Tex;
                    rend.coordsID = frameid;
                }
            }
            else
                rend.Tex = msh.Mat.Tex;

            rend.Flags |= arg->flags;
            // Sector ground: shadow receiver only.
            if ((arg->flags & GFX::RFLAGS_DECAL_RECEIVER) && IsSectorTerrainMesh(msh))
                rend.Flags |= GFX::RFLAGS_NO_SHADOW_CAST;
            rend.ShadowGround = arg->shadowGround;

            if (doCopy)
            {
                rend.LocalMesh = msh;
                rend.Mesh = &rend.LocalMesh;
            }
            else
                rend.Mesh = &msh;

            rend.TForm = skel132.tform;
            rend.TimeStamp = arg->globTime;
            rend.FrameTime = arg->frameTime;
            rend.FogStart = _renderMsg.fadeStart;
            rend.FogLength = _renderMsg.fadeLength;

            GFX::GFXEngine::Instance.QueueRenderMesh(&rend);
        };

        for(GFX::TMesh &msh : GetRenderMeshes(inst, arg->genesisReference, arg->excludeSectorTerrainFromTint))
        {
            if ( inst && inst->skipGeometry )
                break;

            const bool applyTint =
                !arg->excludeSectorTerrainFromTint || !IsSectorTerrainMesh(msh);
            queueMesh(msh, applyTint);
        }

        if (inst && !arg->genesisReference && !(arg->flags & GFX::RFLAGS_SHADOW_ONLY))
        {
            for (NC_STACK_ade::InstanceOpts *ade : inst->Particles)
            {
                if (ade)
                    (static_cast<NC_STACK_particle*>(ade->Ade))->Emit(&_renderMsg, ade);
            }
        }
    }

    // Ordinary building tint excludes terrain only on the root. Construction
    // plasma must also preserve terrain embedded in child BASEs.
    const bool rootOnlyTerrainExclusion = arg->excludeSectorTerrainFromTint && !arg->genesisReference;
    if ( rootOnlyTerrainExclusion )
        arg->excludeSectorTerrainFromTint = false;

    if (!inst || inst->Bas != this)
    {
        for (NC_STACK_base *kd : _KIDS)
        {
            if ( kd->Render(arg) )
                isVisible = 1;
        }
    }
    else
    {
        for (NC_STACK_base::Instance *kd : inst->KidsOpts)
        {
            if ( kd->Bas->Render(arg, kd) )
                isVisible = 1;
        }
    }

    if ( rootOnlyTerrainExclusion )
        arg->excludeSectorTerrainFromTint = true;

    return isVisible;
}

size_t NC_STACK_base::RenderImmediately(baseRender_msg *arg, Instance * inst)
{
    int v12 = 0;

    if ( _skeleton )
    {
        _transform.CalcGlobal();

        TF::TForm3D *view = TF::Engine.GetViewPoint();

        skeleton_arg_132 skel132;
        skel132.minZ = arg->minZ;
        skel132.maxZ = arg->maxZ;
        skel132.tform = view->CalcSclRot;

        if ( !(_transform.flags & TF::TForm3D::FLAG_NO_WRLD_ROT) )
            skel132.tform *= (_transform.TForm - view->CalcPos);
        else
            skel132.tform *= mat4x4(_transform.CalcPos - view->CalcPos);

        _renderMsg.timeStamp = arg->globTime;
        _renderMsg.frameTime = arg->frameTime;
        _renderMsg.minZ = arg->minZ;
        _renderMsg.maxZ = arg->maxZ;
        _renderMsg.ViewTForm = view;
        _renderMsg.OwnerTForm = &_transform;
        _renderMsg.flags = arg->flags;
        _renderMsg.tint = arg->particleTint;
        _renderMsg.colorizeTint = arg->particleColorizeTint;
        _renderMsg.particleScale = arg->particleScale;
        _renderMsg.particleSpin = arg->particleSpin;
        _renderMsg.particleLifetimeScale = arg->particleLifetimeScale;
        _renderMsg.particleTintAlphaAffectsAdditive = arg->particleTintAlphaAffectsAdditive;
        _renderMsg.particleSystem = arg->particleSystem;

        float distance = skel132.tform.Transform( _transform.Pos ).length();

        auto renderMesh = [&](GFX::TMesh &msh, bool applyTint)
        {
            GFX::TRenderNode rend( GFX::TRenderNode::TYPE_MESH );
            rend.Distance = distance;
            rend.Color = msh.Mat.Color;
            rend.ColorMul = applyTint
                ? arg->tint
                : GFX::TColorF(1.0, 1.0, 1.0, 1.0);
            rend.Colorize = applyTint && arg->colorizeTint;
            rend.VPFadeFactor = arg->vpFadeFactor;
            rend.Flags = msh.Mat.Flags | arg->flags;
            if (arg->genesisReference)
            {
                // Animated construction plasma: same frame choice as Render().
                rend.Tex = msh.Mat.Tex;
                if ((msh.Mat.Flags & GFX::RFLAGS_DYNAMIC_TEXTURE) && msh.Mat.TexSource)
                {
                    msh.Mat.TexSource->SetTime(arg->globTime, arg->frameTime);
                    const uint32_t frameid = msh.Mat.TexSource->GetCurrentFrameID();
                    if (frameid < msh.CoordsCache.size())
                    {
                        rend.Tex = msh.CoordsCache[frameid].Tex;
                        rend.coordsID = frameid;
                    }
                }
            }

            rend.Mesh = &msh;
            rend.TForm = skel132.tform;
            rend.TimeStamp = arg->globTime;
            rend.FrameTime = arg->frameTime;
            rend.FogStart = _renderMsg.fadeStart;
            rend.FogLength = _renderMsg.fadeLength;

            GFX::GFXEngine::Instance.RenderNode(&rend);
        };

        for(GFX::TMesh &msh : GetRenderMeshes(inst, arg->genesisReference, arg->excludeSectorTerrainFromTint))
        {
            if ( inst && inst->skipGeometry )
                break;

            const bool applyTint =
                !arg->excludeSectorTerrainFromTint || !IsSectorTerrainMesh(msh);
            renderMesh(msh, applyTint);
        }

        if (inst && !arg->genesisReference && !(arg->flags & GFX::RFLAGS_SHADOW_ONLY))
        {
            for (NC_STACK_ade::InstanceOpts *ade : inst->Particles)
            {
                if (ade)
                    (static_cast<NC_STACK_particle*>(ade->Ade))->Emit(&_renderMsg, ade);
            }
        }
    }

    // Ordinary building tint excludes terrain only on the root. Construction
    // plasma must also preserve terrain embedded in child BASEs.
    const bool rootOnlyTerrainExclusion = arg->excludeSectorTerrainFromTint && !arg->genesisReference;
    if ( rootOnlyTerrainExclusion )
        arg->excludeSectorTerrainFromTint = false;

    if (!inst || inst->Bas != this)
    {
        for (NC_STACK_base *kd : _KIDS)
        {
            if ( kd->RenderImmediately(arg) )
                v12 = 1;
        }
    }
    else
    {
        for (NC_STACK_base::Instance *kd : inst->KidsOpts)
        {
            if ( kd->Bas->RenderImmediately(arg, kd) )
                v12 = 1;
        }
    }

    if ( rootOnlyTerrainExclusion )
        arg->excludeSectorTerrainFromTint = true;

    return v12;
}


void NC_STACK_base::SetSkeleton(NC_STACK_skeleton *skel)
{
    if (skel)
    {
        if ( _skeleton )
            _skeleton->Delete();

        _skeleton = skel;
        _renderMsg.sklt = skel->GetSkelet();
    }
}

void NC_STACK_base::SetAde(NC_STACK_ade *ade)
{
    if (ade)
        ade->ade_func64(_ADES);
}

void NC_STACK_base::SetParentFollow(bool follow)
{
    if ( follow )
    {
        ___svdFlags |= FLAG_FOLLOWPARENT;
        _transform.flags |= TF::TForm3D::FLAG_FOLLOW_PARENT;
    }
    else
    {
        ___svdFlags &= ~FLAG_FOLLOWPARENT;
        _transform.flags &= ~TF::TForm3D::FLAG_FOLLOW_PARENT;
    }
}

void NC_STACK_base::SetVizLimit(int32_t val)
{
    _visLimit = val;
    _renderMsg.fadeStart = val - _renderMsg.fadeLength;
}

void NC_STACK_base::SetAmbientLight(int32_t val)
{
    _renderMsg.ambientLight = val;
}

void NC_STACK_base::SetFadeLength(int32_t len)
{
    _renderMsg.fadeLength = len;
    _renderMsg.fadeStart = _visLimit - len;
}

void NC_STACK_base::SetStatic(bool stic)
{
    if (stic)
        _transform.flags |= TF::TForm3D::FLAG_NO_WRLD_ROT;
    else
        _transform.flags &= ~TF::TForm3D::FLAG_NO_WRLD_ROT;
}


NC_STACK_skeleton *NC_STACK_base::GetSkeleton()
{
    return _skeleton;
}

bool NC_STACK_base::IsParentFollow()
{
    return (_transform.flags & TF::TForm3D::FLAG_FOLLOW_PARENT) != 0;
}

int32_t NC_STACK_base::GetVisLimit()
{
    return _visLimit;
}

int32_t NC_STACK_base::GetAmbientLight()
{
    return _renderMsg.ambientLight;
}

vec3d NC_STACK_base::GetPos()
{
    return _transform.Pos;
}

vec3d NC_STACK_base::GetScale()
{
    return _transform.Scale;
}

float NC_STACK_base::GetVisualReach()
{
    if ( _visualReach >= 0.0f )
        return _visualReach;

    double reach = 0.0;
    if ( _skeleton && _skeleton->GetSkelet() )
        for (const UAskeleton::Vertex &point : _skeleton->GetSkelet()->POO)
            reach = std::max(reach, point.length());

    for (const GFX::TMesh &msh : Meshes)
    {
        if ( !msh.BoundBox.Inited )
            continue;
        const vec3d &lo = msh.BoundBox.Min;
        const vec3d &hi = msh.BoundBox.Max;
        reach = std::max(reach, vec3d(std::max(std::fabs(lo.x), std::fabs(hi.x)),
                                      std::max(std::fabs(lo.y), std::fabs(hi.y)),
                                      std::max(std::fabs(lo.z), std::fabs(hi.z))).length());
    }

    for (NC_STACK_base *kid : _KIDS)
    {
        const vec3d scale = kid->GetScale();
        const double kidScale = std::max(std::fabs(scale.x), std::max(std::fabs(scale.y), std::fabs(scale.z)));
        reach = std::max(reach, kid->GetPos().length() + kid->GetVisualReach() * kidScale);
    }

    // An object with nothing loaded yet is measured again next time.
    if ( reach > 0.0 )
        _visualReach = (float)reach;
    return (float)reach;
}

AdeList *NC_STACK_base::GetAdeList()
{
    return &_ADES;
}

TF::TForm3D &NC_STACK_base::TForm()
{
    return _transform;
}

BaseList &NC_STACK_base::GetKidList()
{
    return _KIDS;
}

area_arg_65 *NC_STACK_base::GetRenderParams()
{
    return &_renderMsg;
}

int32_t NC_STACK_base::GetFadeLength()
{
    return _renderMsg.fadeLength;
}

bool NC_STACK_base::IsStatic()
{
    return (_transform.flags & TF::TForm3D::FLAG_NO_WRLD_ROT) != 0;
}


class ExternalBaseResourceScope
{
public:
    explicit ExternalBaseResourceScope(const std::string &filename)
    {
        std::string normalized = filename;
        std::replace(normalized.begin(), normalized.end(), '\\', '/');

        // Only direct Data-relative BASE files own a local family root. rsrc: BASE
        // files keep the existing active-SET Loose/SET.BAS resolver unchanged.
        if (normalized.compare(0, 5, "Data/") == 0)
        {
            IFFile::BeginExternalBaseResourceScope(normalized);
            _active = IFFile::IsExternalBaseResourceScopeActive();
        }
    }

    ~ExternalBaseResourceScope()
    {
        if (_active)
            IFFile::EndExternalBaseResourceScope();
    }

private:
    bool _active = false;
};

static NC_STACK_base *LoadBaseFromIFFFile(IFFile *mfile)
{
    NC_STACK_base *result = nullptr;

    if ( !mfile->parse() )
    {
        if ( mfile->GetCurrentChunk().Is(TAG_FORM, TAG_MC2) && !mfile->parse() )
        {
            if ( mfile->GetCurrentChunk().Is(TAG_FORM, TAG_OBJT) )
                result = dynamic_cast<NC_STACK_base *>(NC_STACK_nucleus::LoadObjectFromIFF(mfile));
        }
    }

    return result;
}

NC_STACK_base *NC_STACK_base::LoadBaseFromFile(const std::string &fname)
{
    std::string scanName = fname;
    std::replace(scanName.begin(), scanName.end(), '\\', '/');
    bool isSetBas = !StriCmp(scanName, "rsrc:objects/set.base") || !StriCmp(scanName, "rsrc:objects/set.bas") ||
                       !StriCmp(scanName, "objects/set.base") || !StriCmp(scanName, "objects/set.bas");
    SetLooseBaseObjectScope baseObjectScope(isSetBas);
    ExternalBaseResourceScope externalResourceScope(fname);

    IFFile mfile = IFFile::UAOpenIFFile(fname, "rb", "NC_STACK_base::LoadBaseFromFile");
    if ( !mfile.OK() )
        return nullptr;

    NC_STACK_base *result = LoadBaseFromIFFFile(&mfile);
    if ( result )
    {
        mfile.ReportSetLooseOverrideUsed();
        return result;
    }

    if ( mfile.IsSetLooseOverride() )
    {
        mfile.ReportSetLooseOverrideFailed("loose file existed but failed to load; vanilla fallback used.");

        IFFile vanilla = IFFile::UAOpenIFFileVanilla(fname, "rb");
        if ( vanilla.OK() )
            result = LoadBaseFromIFFFile(&vanilla);
    }

    return result;
}


NC_STACK_base::Instance *NC_STACK_base::GenRenderInstance()
{
    Instance *tmp = new Instance(this);

    tmp->Particles.reserve(_ADES.size());
    tmp->KidsOpts.reserve(_KIDS.size());

    for(NC_STACK_base *bs : _KIDS)
        tmp->KidsOpts.emplace_back(bs->GenRenderInstance());

    for(NC_STACK_ade *ade : _ADES)
    {
        if (ade->IsParticle())
            tmp->Particles.emplace_back(ade->GenRenderInstance());
    }

    return tmp;
}

void NC_STACK_base::CheckOpts(Instance **vpOpts, NC_STACK_base *bas)
{
    if (vpOpts && bas)
    {
        if (!(*vpOpts))
        {
            *vpOpts = bas->GenRenderInstance();
            return;
        }

        if ((*vpOpts)->Bas != bas)
        {
            Common::DeleteAndNull(vpOpts);
            *vpOpts = bas->GenRenderInstance();
        }
    }
}

void NC_STACK_base::RecalcInternal(bool kids)
{
    FreeVBO();
    Meshes.clear();

    if (_skeleton)
    {
        for(NC_STACK_ade *ade : _ADES)
        {
            if (!ade->IsParticle())
                ade->GenMesh(&Meshes, _skeleton);
        }

        if (kids)
        {
            for(NC_STACK_base *bs : _KIDS)
                bs->RecalcInternal(true);
        }
    }
}

void NC_STACK_base::ComputeStaticFog()
{
    const float fend = _visLimit;
    const float fstrt = _renderMsg.fadeStart;

    for (GFX::TMesh &m : Meshes)
    {
        if (m.Mat.Flags & GFX::RFLAGS_FOG)
        {
            for (GFX::TVertex &v : m.Vertexes)
            {
                float dist = v.Pos.length();
                float f = (fend - dist) / (fend - fstrt);
                if (f > 1.0) f = 1.0;
                if (f < 0.0) f = 0.0;

                v.ComputedColor.a = v.Color.a;
                v.ComputedColor.r = v.Color.r * f;
                v.ComputedColor.g = v.Color.g * f;
                v.ComputedColor.b = v.Color.b * f;
            }
        }
        else
        {
            for (GFX::TVertex &v : m.Vertexes)
                v.ComputedColor = v.Color;
        }
    }
}


NC_STACK_base::Instance::~Instance()
{
    for(Instance *kd : KidsOpts)
        delete kd;

    for(NC_STACK_ade::InstanceOpts *opt : Particles)
        delete opt;
}

// OpenNeoUA: particle generation timing is absolute (NC_STACK_particle::Emit,
// Age = currentTime - TimeStamp, wrapped modulo max(genLifeTime, genEnd)) and
// TimeStamp is stamped once, on this Instance's first Emit() call, then kept
// for the Instance's whole lifetime (e.g. a vehicle's spawn-state visual,
// built once at vehicle creation and reused for every later spawn). Without a
// reset, only the very first time this Instance becomes relevant again lines
// up with its [genStart, genEnd) window by chance; every later time the
// wrapped Age has usually drifted outside it, so the particles silently stop
// firing. RearmParticles() restarts every particle's clock so it begins a
// fresh [genStart, genEnd) window from the next Emit() call, matching how it
// behaved the first time.
void NC_STACK_base::Instance::RearmParticles()
{
    for (NC_STACK_ade::InstanceOpts *opt : Particles)
    {
        if (!opt)
            continue;
        auto *spawn = static_cast<NC_STACK_particle::SpawnOpts *>(opt);
        spawn->TimeStamp = -1;
        spawn->Time = 0;
        spawn->Age = 0;
    }
    for (Instance *kd : KidsOpts)
    {
        if (kd)
            kd->RearmParticles();
    }
}

GFX::TMesh *NC_STACK_base::FindMeshByRenderParams(std::list<GFX::TMesh> *list, const GFX::TRenderParams &p)
{
    for(GFX::TMesh &m : *list)
    {
        if (m.Mat == p)
            return &m;
    }

    return nullptr;
}

bool NC_STACK_base::IsSectorTerrainMesh(const GFX::TMesh &mesh)
{
    // Vanilla UA sector surfaces embedded in LEGO/building BASEs consistently
    // use BODEN1..BODEN5. Match the material source, not vertex height: flat
    // foundations/ramps are building geometry and must still receive tint.
    if ( !mesh.Mat.TexSource )
        return false;

    std::string name = mesh.Mat.TexSource->getRsrc_name();
    const size_t slash = name.find_last_of("/\\");
    if ( slash != std::string::npos )
        name.erase(0, slash + 1);

    return name.size() >= 5 && !StriCmp(name.substr(0, 5), "BODEN");
}

std::list<GFX::TMesh> &NC_STACK_base::GetRenderMeshes(Instance *inst,
                                                       const GFX::TMesh *reference,
                                                       bool excludeTerrain)
{
    auto &source = (inst && inst->meshOverride) ? *inst->meshOverride : Meshes;
    if (!inst) return source;
    if (!reference)
    {
        inst->genesisMeshes.clear();
        inst->genesisReference = nullptr;
        inst->genesisSource = nullptr;
        return source;
    }
    if (inst->genesisReference == reference && inst->genesisSource == &source &&
        inst->genesisExcludesTerrain == excludeTerrain)
        return inst->genesisMeshes;

    inst->genesisMeshes = source;
    inst->genesisReference = reference;
    inst->genesisSource = &source;
    inst->genesisExcludesTerrain = excludeTerrain;

    // UV box of one Genesis frame (whole texture when the reference has no frames).
    struct TUVBox { float left = 0.0f, right = 1.0f, top = 0.0f, bottom = 1.0f; };
    const auto frameBox = [](const std::vector<tUtV> &uv)
    {
        TUVBox box;
        if (uv.empty()) return box;
        box.left = box.right = uv.front().tu; box.top = box.bottom = uv.front().tv;
        for (const auto &p : uv)
        {
            box.left = std::min(box.left, p.tu); box.right = std::max(box.right, p.tu);
            box.top = std::min(box.top, p.tv); box.bottom = std::max(box.bottom, p.tv);
        }
        return box;
    };
    const auto remap = [](const TUVBox &box, float u, float t)
    { return tUtV(box.left + u * (box.right - box.left), box.top + t * (box.bottom - box.top)); };

    // Animated like the vehicle Genesis: keep the reference texture source and
    // give every copied mesh one UV set per Genesis frame. Render() then picks
    // the current frame exactly as it does for the vehicle plasma.
    const bool animated = (reference->Mat.Flags & GFX::RFLAGS_DYNAMIC_TEXTURE) &&
                          reference->Mat.TexSource && !reference->CoordsCache.empty();
    std::vector<TUVBox> frames;
    for (const auto &frame : reference->CoordsCache)
        frames.push_back(frameBox(frame.Coords));
    const TUVBox first = frames.empty() ? TUVBox() : frames.front();

    for (auto &mesh : inst->genesisMeshes)
    {
        if (excludeTerrain && IsSectorTerrainMesh(mesh)) continue;
        mesh.Mat = reference->Mat;
        mesh.Mat.Flags &= ~GFX::RFLAGS_COMPUTED_COLOR;
        if (!animated)
        {
            mesh.Mat.Flags &= ~GFX::RFLAGS_DYNAMIC_TEXTURE;
            mesh.Mat.Tex = !reference->CoordsCache.empty() ? reference->CoordsCache.front().Tex
                : reference->Mat.TexSource ? reference->Mat.TexSource->GetBitmap(0) : reference->Mat.Tex;
            mesh.Mat.TexSource = nullptr;
        }
        mesh.CoordsCache.clear();
        if (mesh.Vertexes.empty()) continue;
        float minU = mesh.Vertexes.front().TexCoord.tu, maxU = minU;
        float minV = mesh.Vertexes.front().TexCoord.tv, maxV = minV;
        for (const auto &v : mesh.Vertexes)
        {
            minU = std::min(minU, v.TexCoord.tu); maxU = std::max(maxU, v.TexCoord.tu);
            minV = std::min(minV, v.TexCoord.tv); maxV = std::max(maxV, v.TexCoord.tv);
        }
        // Normalized position of each vertex inside its own UV box.
        std::vector<tUtV> unit(mesh.Vertexes.size());
        for (size_t i = 0; i < mesh.Vertexes.size(); i++)
        {
            const tUtV &tc = mesh.Vertexes[i].TexCoord;
            unit[i] = tUtV(maxU > minU ? (tc.tu - minU) / (maxU - minU) : 0.5f,
                           maxV > minV ? (tc.tv - minV) / (maxV - minV) : 0.5f);
        }
        for (size_t i = 0; i < mesh.Vertexes.size(); i++)
        {
            auto &v = mesh.Vertexes[i];
            v.TexCoord = remap(first, unit[i].tu, unit[i].tv);
            v.Color = reference->Vertexes.empty() ? reference->Mat.Color : reference->Vertexes.front().Color;
        }
        if (animated)
        {
            mesh.CoordsCache.resize(frames.size());
            for (size_t f = 0; f < frames.size(); f++)
            {
                mesh.CoordsCache[f].Tex = reference->CoordsCache[f].Tex;
                mesh.CoordsCache[f].Coords.resize(unit.size());
                for (size_t i = 0; i < unit.size(); i++)
                    mesh.CoordsCache[f].Coords[i] = remap(frames[f], unit[i].tu, unit[i].tv);
            }
        }
    }
    // Copies deliberately have no GPU buffers. Upload every copied mesh,
    // including unchanged terrain, before the VBO renderer can draw it.
    for (auto &mesh : inst->genesisMeshes)
        GFX::Engine.MeshMakeVBO(&mesh);
    return inst->genesisMeshes;
}

void NC_STACK_base::GenerateMeshCoordsCache(GFX::TMesh *mesh)
{
    if (!mesh)
        return;

    mesh->CoordsCache.clear();

    if ( !(mesh->Mat.Flags & GFX::RFLAGS_DYNAMIC_TEXTURE) || !mesh->Mat.TexSource )
        return;

    mesh->CoordsCache.resize( mesh->Mat.TexSource->GetFramesCount() );

    for (uint32_t i = 0; i < mesh->CoordsCache.size(); ++i)
    {
        mesh->CoordsCache[i].Tex = mesh->Mat.TexSource->GetBitmap(i);
        std::vector<tUtV> &srcCoords = mesh->Mat.TexSource->GetOutline(i);

        std::vector<tUtV> &cache = mesh->CoordsCache[i].Coords;
        cache.resize( mesh->Vertexes.size() );

        // Bad data (polygon with more corners than the animation outline) must not crash:
        // reuse the last outline point instead.
        for(uint32_t j = 0; j < cache.size(); ++j)
        {
            const size_t id = mesh->Vertexes[j].TexCoordId;
            if ( id < srcCoords.size() )
                cache[j] = srcCoords[id];
            else
            {
                if ( !srcCoords.empty() )
                    cache[j] = srcCoords.back();
                static bool warned = false;
                if ( !warned )
                {
                    warned = true;
                    ypa_log_out("WARNING: animated texture outline has %u points but a polygon needs point %u; check the model's .ANM files.\n",
                                 (unsigned)srcCoords.size(), (unsigned)id);
                }
            }
        }
    }
}

void NC_STACK_base::MakeCoordsCache()
{
    for(GFX::TMesh &m : Meshes)
        GenerateMeshCoordsCache( &m );
}

TObjectCache *NC_STACK_base::MakeCache()
{
    TObjectCache *cache = new TObjectCache();
    MakeCache(cache);
    return cache;
}

void NC_STACK_base::MakeCache(TObjectCache *cache)
{
    cache->Meshes = Meshes;
    cache->Transform = _transform;
    cache->Transform.Parent = nullptr;

    cache->fadeStart = _renderMsg.fadeStart;
    cache->fadeLength = _renderMsg.fadeLength;
}


void NC_STACK_base::FreeVBO()
{
    for (GFX::TMesh &m : Meshes)
        GFX::Engine.MeshFreeVBO(&m);

    for (NC_STACK_base * &kid : _KIDS)
        kid->FreeVBO();
}

void NC_STACK_base::MakeVBO()
{
    for (GFX::TMesh &m : Meshes)
        GFX::Engine.MeshMakeVBO(&m);

    for (NC_STACK_base * &kid : _KIDS)
        kid->MakeVBO();
}

NC_STACK_base::~NC_STACK_base()
{
    FreeVBO();
}

void TObjectCache::Render(baseRender_msg *arg)
{
    if (Meshes.empty())
        return;

    Transform.CalcGlobal();

    TF::TForm3D *view = TF::Engine.GetViewPoint();

    mat4x4 tf = view->CalcSclRot;

    if ( !(Transform.flags & TF::TForm3D::FLAG_NO_WRLD_ROT) )
        tf *= (Transform.TForm - view->CalcPos);
    else
        tf *= mat4x4(Transform.CalcPos - view->CalcPos);

    float distance = tf.Transform( Transform.Pos ).length();

    for(GFX::TMesh &msh : Meshes)
    {
        arg->adeCount += msh.Indixes.size() / 3;

        GFX::TRenderNode& rend = GFX::Engine.AllocRenderNode();
        rend = GFX::TRenderNode( GFX::TRenderNode::TYPE_MESH );

        rend.Distance = distance;
        rend.Color = msh.Mat.Color;
        rend.Flags = msh.Mat.Flags;

        if ((msh.Mat.Flags & GFX::RFLAGS_DYNAMIC_TEXTURE) && msh.Mat.TexSource)
        {
            msh.Mat.TexSource->SetTime(arg->globTime, arg->frameTime);
            uint32_t frameid = msh.Mat.TexSource->GetCurrentFrameID();

            if (frameid < msh.CoordsCache.size())
            {
                rend.Tex = msh.CoordsCache.at(frameid).Tex;
                rend.coordsID = frameid;
            }
        }
        else
            rend.Tex = msh.Mat.Tex;

        rend.Flags |= arg->flags;

        rend.Mesh = &msh;
        rend.TForm = tf;
        rend.TimeStamp = arg->globTime;
        rend.FrameTime = arg->frameTime;
        rend.FogStart = fadeStart;
        rend.FogLength = fadeLength;

        GFX::GFXEngine::Instance.QueueRenderMesh(&rend);
    }
}
