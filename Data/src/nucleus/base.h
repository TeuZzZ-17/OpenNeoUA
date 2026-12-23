// NC_STACK_base: scene-graph node with kids, transform and polygon data (a model).
#ifndef BASE_H_INCLUDED
#define BASE_H_INCLUDED

#include <deque>
#include <list>
#include "nucleus/nucleas.h"
#include "system/tform.h"
#include "system/gfx.h"
#include "system/inpt.h"
#include "nucleus/skeleton.h"
#include "nucleus/ade.h"


class NC_STACK_base;
class NC_STACK_skeleton;
class NC_STACK_ade;
namespace World { class ParticleSystem; }

using BaseList = std::list<NC_STACK_base *>;



struct area_arg_65
{
    bool debugPlayerParticles = false;
    // Optional render-only destination; absent preserves mission particles.
    World::ParticleSystem *particleSystem = nullptr;
    //polys *rndrSTK_cur;
    //polysDat *argSTK_cur;
    int timeStamp = 0;
    int frameTime = 0;
    TF::TForm3D *ViewTForm = nullptr;
    TF::TForm3D *OwnerTForm = nullptr;
    NC_STACK_skeleton *OBJ_SKELETON = nullptr;
    UAskeleton::Data *sklt = nullptr;
    float minZ = 0.0f;
    float maxZ = 0.0f;
    float fadeStart = 0.0f;
    float fadeLength = 0.0f;
    int ambientLight = 0;
    uint32_t flags = 0;
    // OpenNeoUA custom: per-emitter tint copied to particles spawned during this render.
    GFX::TColorF tint = GFX::TColorF(1.0, 1.0, 1.0, 1.0);
    // When true, tint is treated as a target hue rather than an RGB multiplier.
    // Used by faction-coloured plasma so the cyan source VP can become red/yellow/etc.
    bool colorizeTint = false;
    // OpenNeoUA custom: per-emitter visual scale/spin copied to particles spawned during this render.
    vec3d particleScale = vec3d(1.0, 1.0, 1.0);
    vec3d particleSpin = vec3d(0.0, 0.0, 0.0);
    // OpenNeoUA custom: per-emitter particle lifetime multiplier. Neutral 1.0 preserves vanilla.
    float particleLifetimeScale = 1.0f;
    // OpenNeoUA custom: when enabled, particle tint alpha also attenuates additive RGB.
    bool particleTintAlphaAffectsAdditive = false;

    area_arg_65()
    {
        timeStamp = 0;
        frameTime = 0;
        ViewTForm = nullptr;
        OwnerTForm = nullptr;
        sklt = nullptr;
        minZ = 0.0;
        maxZ = 0.0;
        fadeStart = 0.0;
        fadeLength = 0.0;
        ambientLight = 0;
        flags = 0;
        tint = GFX::TColorF(1.0, 1.0, 1.0, 1.0);
        colorizeTint = false;
        particleScale = vec3d(1.0, 1.0, 1.0);
        particleSpin = vec3d(0.0, 0.0, 0.0);
        particleLifetimeScale = 1.0f;
    }
};

struct baseRender_msg
{
    bool debugPlayerParticles = false;
    World::ParticleSystem *particleSystem = nullptr;
    int frameTime = 0;
    int globTime = 0;
    int adeCount = 0;
    float minZ = 0.;
    float maxZ = 0.;
    uint32_t flags = 0;
    // OpenNeoUA custom: per-render main visual target hue/alpha. Neutral (1,1,1,1) = no change.
    GFX::TColorF tint = GFX::TColorF(1.0, 1.0, 1.0, 1.0);
    // Render tint as a target hue while preserving source intensity/alpha.
    bool colorizeTint = false;
    // OpenNeoUA custom: transient VP fade factor. The mesh renderer uses this
    // separately from tint alpha so additive LUMTRACY materials can fade by
    // RGB intensity while ordinary alpha-blended materials keep using alpha.
    float vpFadeFactor = 1.0f;
    // OpenNeoUA custom: per-render particle controls inherited by emitted particles.
    GFX::TColorF particleTint = GFX::TColorF(1.0, 1.0, 1.0, 1.0);
    bool particleColorizeTint = false;
    vec3d particleScale = vec3d(1.0, 1.0, 1.0);
    vec3d particleSpin = vec3d(0.0, 0.0, 0.0);
    float particleLifetimeScale = 1.0f;
    // OpenNeoUA custom: decoration particle alpha must also fade additive RGB.
    bool particleTintAlphaAffectsAdditive = false;
    // Building-sector BASEs include the terrain material in the same visual.
    // When enabled, keep the canonical BODEN*.ILBM sector surface neutral while
    // tinting the rest of the root building BASE, including flat foundations.
    bool excludeSectorTerrainFromTint = false;
    // Construction-only material reference; its first atlas frame stays frozen.
    const GFX::TMesh *genesisReference = nullptr;
    // World height of the ground the drawn sector stands on: its sun shadows fade
    // below it. NaN = no limit (units, effects).
    float shadowGround = NAN;
};


struct base_64arg
{
    int TimeStamp = 0;
    int DTime = 0;
    TInputState *field_8 = nullptr;
    int field_C = 0;
    int field_10 = 0;
};


struct TObjectCache
{
    std::list<GFX::TMesh> Meshes;
    TF::TForm3D Transform;
    float fadeStart = 0.;
    float fadeLength = 0.;

    void Render(baseRender_msg *arg);
};

class NC_STACK_base: public NC_STACK_nucleus
{
public:
    enum USEFLAG
    {
        UF_X = 1,
        UF_Y = 2,
        UF_Z = 4,
        UF_XYZ = (UF_X | UF_Y | UF_Z),
        UF_XY  = (UF_X | UF_Y),
        UF_XZ  = (UF_X | UF_Z),
        UF_YZ  = (UF_Y | UF_Z)
    };

    class Instance
    {
    public:
        Instance(NC_STACK_base *bas) : Bas(bas) {};
        virtual ~Instance() = default;

        // Restart every particle emitter's generation clock (this Instance's
        // own Particles, recursively into KidsOpts) so the next Emit() call
        // begins a fresh [genStart, genEnd) window, as if freshly created.
        void RearmParticles();

    public:
        NC_STACK_base *Bas = nullptr;
        std::vector<std::unique_ptr<Instance>> KidsOpts;
        std::vector<std::unique_ptr<NC_STACK_ade::InstanceOpts>> Particles;
        bool skipGeometry = false; // Per-instance root mesh suppression; particles and child instances still render.
        // OpenNeoUA custom: meshes drawn in place of the shared root meshes for
        // this instance only (terrain craters); nullptr = the shared ones.
        std::list<GFX::TMesh> *meshOverride = nullptr;
        // Lazy per-instance material variants. Shared BASEs and source textures stay untouched.
        std::list<GFX::TMesh> genesisMeshes;
        const GFX::TMesh *genesisReference = nullptr;
        const std::list<GFX::TMesh> *genesisSource = nullptr;
        bool genesisExcludesTerrain = false;
    };

public:
    size_t Init(IDVList &stak) override;
    size_t Deinit() override;

    size_t LoadingFromIFF(IFFile **file) override;
    size_t SavingIntoIFF(IFFile **file) override;

    virtual void AddKid(NC_STACK_base *kid);
    virtual void ChangeParentTo(NC_STACK_base *parent, TF::TForm3D *tform);

    virtual void SetPosition(const vec3d &v, int flag = UF_XYZ);
    virtual void ChangePosition(const vec3d &v, int flag = UF_XYZ);
    virtual void SetEulerRotation(int32_t x, int32_t y, int32_t z, int flag = UF_XYZ);
    virtual void ChangeEulerRotation(int32_t x, int32_t y, int32_t z, int flag = UF_XYZ);
    virtual void SetScale(const vec3d &v, int flag = UF_XYZ);
    virtual void ChangeScale(const vec3d &v, int flag = UF_XYZ);

    virtual size_t Render(baseRender_msg *arg, Instance * inst = nullptr, bool doCopy = false);
    virtual size_t RenderImmediately(baseRender_msg *arg, Instance * inst = nullptr);

    virtual void RecalcInternal(bool kids = false);

    TObjectCache *MakeCache();
    virtual void MakeCache(TObjectCache *);

    ~NC_STACK_base() override;

    const std::string ClassName() const override {
        return __ClassName;
    };

    enum //Flags
    {
        FLAG_MOVING = 1,        // Not used, only for save
        FLAG_ROTATING = 2,      // Not used, only for save
        FLAG_MAINOBJT = 4,      // Not used, only for save
        FLAG_RENDERALL = 8,     // Not used, only for save
        FLAG_TERMCOLL = 0x10,   // Not used, only for save
        FLAG_INPUTHANDLE = 0x20,// Not used, only for save
        FLAG_FOLLOWPARENT = 0x40
    };

    virtual void SetSkeleton(NC_STACK_skeleton *);
    virtual void SetAde(NC_STACK_ade *);
    virtual void SetParentFollow(bool follow);
    virtual void SetVizLimit(int32_t);
    virtual void SetAmbientLight(int32_t);
    virtual void SetFadeLength(int32_t);
    virtual void SetStatic(bool);

    virtual NC_STACK_skeleton *GetSkeleton();
    virtual bool IsParentFollow();
    virtual int32_t GetVisLimit();
    virtual int32_t GetAmbientLight();
    virtual AdeList *GetAdeList();

    TF::TForm3D &TForm();
    virtual BaseList &GetKidList();

    virtual area_arg_65 *GetRenderParams();

    virtual int32_t GetFadeLength();
    virtual bool IsStatic();

    vec3d GetPos();
    vec3d GetScale();
    // Farthest drawn point from the model origin (skeleton, meshes and kids).
    // Used by frustum culling: a long barrel must not vanish with its base.
    float GetVisualReach();

    virtual std::unique_ptr<Instance> GenRenderInstance();
    static void CheckOpts(std::unique_ptr<Instance> &vpOpts, NC_STACK_base *bas);
    // Sector ground surface of a LEGO/building BASE (BODEN1..BODEN5 textures).
    static bool IsSectorTerrainMesh(const GFX::TMesh &mesh);
    std::list<GFX::TMesh> &GetRenderMeshes(Instance *instance,
                                          const GFX::TMesh *genesisReference,
                                          bool excludeTerrain);

    static GFX::TMesh *FindMeshByRenderParams(std::list<GFX::TMesh> *list, const GFX::TRenderParams &p);

    void ComputeStaticFog();

    static void GenerateMeshCoordsCache(GFX::TMesh *mesh);
    void MakeCoordsCache();

    void FreeVBO();
    void MakeVBO();


protected:
    int ReadIFFTagSTRC(IFFile *mfile);
    int ReadIFFTagADES(IFFile *mfile);
    int ReadIFFTagKIDS(IFFile *mfile);



public:
    static NC_STACK_base *LoadBaseFromFile(const std::string &fname);


public:
    //Data
    static constexpr const char * __ClassName = "base.class";

public:

    std::list<GFX::TMesh> Meshes;

    NC_STACK_skeleton *_skeleton = nullptr;
    AdeList _ADES;
    TF::TForm3D _transform;
    NC_STACK_base *_parent = nullptr;
    BaseList _KIDS;
//    base_node kid_node;
    int _visLimit = 0;
    float _visualReach = -1.0f; // GetVisualReach() cache
    area_arg_65 _renderMsg;
    NC_STACK_nucleus *_embed = nullptr;

    // Not used. Save it.
    vec3d ___svdMove;
    int16_t ___svdRx = 0;
    int16_t ___svdRy = 0;
    int16_t ___svdRz = 0;
    int16_t ___svdFlags = 0;
};

#endif // BASE_H_INCLUDED
