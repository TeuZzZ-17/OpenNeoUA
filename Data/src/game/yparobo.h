// NC_STACK_yparobo: host station (robo): production, AI wishes, resources and player control.
#ifndef YROBO_H_INCLUDED
#define YROBO_H_INCLUDED

#include "nucleus/nucleas.h"
#include "game/ypabact.h"
#include "world/protos.h"


class NC_STACK_yparobo;

struct robo_t1
{
    uint32_t field_0 = 0;
    uint32_t field_4 = 0;
};

struct robo_arg128
{
    int flags = 0;
    BactTarget tgt = {};
    uint8_t tgType = 0;
    vec3d tgt_pos;
    uint32_t prim_comm_id = 0;
    uint32_t comm_id = 0;
    float distance = 0.0f;
    NC_STACK_ypabact *comm_bact = nullptr;
    NC_STACK_ypabact *comm_bacto = nullptr;
};

struct robo_arg134
{
    NC_STACK_ypabact *unit = nullptr;
    int field_4 = 0;
    int field_8 = 0;
    int field_C = 0;
    int field_10 = 0;
    int field_14 = 0;
};

struct robo_t2
{
    int field_0 = 0;
    int field_4 = 0;
    int field_8 = 0;
    int field_C = 0;
    int field_10 = 0;
    int field_14 = 0;
    int field_18 = 0;
};

struct robo_loct1
{
    int energ = 0;
    float distance = 0.0f;
    int aggr = 0;
    uint8_t tgType = 0;
    vec3d tgt_pos;
    NC_STACK_ypabact *tgt_bact = nullptr;
    int command_id = 0;
    int forbidden = 0;
    int want = 0;
    int good = 0;
    int bad = 0;
    int job = 0;
};

class NC_STACK_yparobo: public NC_STACK_ypabact
{
public:
    size_t Init(IDVList &stak) override;
    size_t Deinit() override;
    size_t SetParameters(IDVList &stak) override;
    void AI_layer1(update_msg *arg) override;
    void AI_layer3(update_msg *arg) override;
    void AI_doMove(update_msg *arg);
    void User_layer(update_msg *arg) override;
    void Move(move_msg *arg) override;
    void HandleShapeWorldCollision(const Collision::Contact &contact) override;
    void UpdateUnitGuns(update_msg *arg) override;
    void Die() override;
    size_t SetPosition(bact_arg80 *arg) override;
    void EnergyInteract(update_msg *arg) override;
    EnergyFlow::Rates GetPowerFlow() override;
    bool IsEnergyFlowFull(float lossPerSecond) const override;
    void BeforeSoundCarrierUpdate() override;
    void Renew() override;
    void HandBrake(update_msg *) override;
    void CorrectPositionOnLand() override;
    void DeadTimeUpdate(update_msg *arg) override;
    virtual void yparobo_func128(robo_arg128 *arg);
    virtual void yparobo_func129(IDVPair *arg);
    virtual void yparobo_func130(IDVPair *arg);
    virtual void yparobo_func131(IDVPair *arg);
    virtual size_t yparobo_func132(setTarget_msg *arg);
    virtual bool MakeSquad(const std::vector<int> &VhclIDS, vec3d pos, bool usable);
    virtual int placeMessage(robo_arg134 *arg);

    NC_STACK_yparobo();
    ~NC_STACK_yparobo() override {};

    const std::string ClassName() const override {
        return __ClassName;
    };

    enum ROBOSTATE
    {
        ROBOSTATE_SAFEZONE = 1,
        ROBOSTATE_ROBOFOUND = 2,
        ROBOSTATE_DOCKINUSE = 4,
        ROBOSTATE_SETDOCKTARGET = 8,

        ROBOSTATE_BUILDRADAR = 0x10,
        ROBOSTATE_BUILDPOWER = 0x20,
        ROBOSTATE_BUILDCONQUER = 0x40,
        ROBOSTATE_BUILDDEFENSE = 0x80,
        ROBOSTATE_BUILDSAFE = 0x100,

        ROBOSTATE_READYDEFENSE = 0x200,
        ROBOSTATE_READYCONQUER = 0x400,
        ROBOSTATE_READYRADAR = 0x800,
        ROBOSTATE_READYPOWER = 0x1000,
        ROBOSTATE_READYSAFE = 0x2000,

        ROBOSTATE_PLAYERROBO = 0x4000,
        ROBOSTATE_DANGER = 0x8000,

        ROBOSTATE_FOUNDPLACE = 0x10000,
        ROBOSTATE_CHANGEPLACE = 0x20000,
        ROBOSTATE_READYRECON = 0x40000,
        ROBOSTATE_BUILDRECON = 0x80000,
        ROBOSTATE_READYROBO = 0x100000,
        ROBOSTATE_BUILDROBO = 0x200000,

        ROBOSTATE_MOVE = 0x400000,
        ROBOSTATE_USEVHCLPARTS = 0x800000
    };

    enum ROBO_ATT
    {
        ROBO_ATT_PROTO = 0x80002001,
        ROBO_ATT_EP_CONQUER = 0x80002002,
        ROBO_ATT_EP_DEFENSE = 0x80002003,
        ROBO_ATT_EP_RADAR = 0x80002004,
        ROBO_ATT_EP_POWER = 0x80002005,
        ROBO_ATT_EP_SAFETY = 0x80002006,
        ROBO_ATT_COMM_COUNT = 0x80002007,
        ROBO_ATT_BATT_VEHICLE = 0x80002008,
        ROBO_ATT_BATT_BUILDING = 0x80002009,
        ROBO_ATT_BATT_BEAM = 0x8000200A,
        ROBO_ATT_FILL_MODE = 0x8000200B,
        ROBO_ATT_WAIT_SWAY = 0x8000200C,
        ROBO_ATT_WAIT_ROTATE = 0x8000200D,
        ROBO_ATT_GUNS = 0x8000200E,
        ROBO_ATT_EP_CHANGEPLACE = 0x8000200F,
        ROBO_ATT_EP_RECONNOITRE = 0x80002010,
        ROBO_ATT_EP_ROBO = 0x80002011,
        ROBO_ATT_ROBOSTATE = 0x80002012,
        ROBO_ATT_VIEWANGLE = 0x80002013,
        ROBO_ATT_SAFDELAY = 0x80002014,
        ROBO_ATT_POWDELAY = 0x80002015,
        ROBO_ATT_RADDELAY = 0x80002016,
        ROBO_ATT_CPLDELAY = 0x80002017,
        ROBO_ATT_DEFDELAY = 0x80002018,
        ROBO_ATT_CONDELAY = 0x80002019,
        ROBO_ATT_ROBDELAY = 0x8000201A,
        ROBO_ATT_RECDELAY = 0x8000201B,
        ROBO_ATT_LOADFLAGS = 0x8000201C,
        ROBO_ATT_LOSSFLAGS = 0x8000201D,
        ROBO_ATT_ABSRELOAD = 0x8000201E
    };


    void setBACT_inputting(bool) override;
    virtual void setROBO_proto(World::TRoboProto *);
    virtual void setROBO_epConquer(int);
    virtual void setROBO_epDefense(int);
    virtual void setROBO_epRadar(int);
    virtual void setROBO_epPower(int);
    virtual void setROBO_epSafety(int);
    virtual void setROBO_commCount(int);
    virtual void setROBO_battVehicle(int);
    virtual void setROBO_battBeam(int);
    virtual void setROBO_fillMode(int);
    virtual void setROBO_waitSway(float);
    virtual void setROBO_waitRotate(float);
    virtual void setROBO_epChangeplace(int);
    virtual void setROBO_epReconnoitre(int);
    virtual void setROBO_epRobo(int);
    virtual void setROBO_viewAngle(int);
    virtual void setROBO_safDelay(int);
    virtual void setROBO_powDelay(int);
    virtual void setROBO_radDelay(int);
    virtual void setROBO_cplDelay(int);
    virtual void setROBO_defDelay(int);
    virtual void setROBO_conDelay(int);
    virtual void setROBO_robDelay(int);
    virtual void setROBO_recDelay(int);

    World::rbcolls *getBACT_collNodes() override
    { return &_roboColls; }

    virtual int getROBO_epConquer();
    virtual int getROBO_epDefense();
    virtual int getROBO_epRadar();
    virtual int getROBO_epPower();
    virtual int getROBO_epSafety();
    virtual int getROBO_commCount();
    virtual int getROBO_battVehicle();
    virtual int getROBO_battBeam();
    virtual int getROBO_fillMode();
    virtual std::vector<World::TRoboGun> &GetGuns();
    virtual int getROBO_epChangeplace();
    virtual int getROBO_epReconnoitre();
    virtual int getROBO_epRobo();
    virtual int getROBO_roboState();
    virtual int getROBO_safDelay();
    virtual int getROBO_powDelay();
    virtual int getROBO_radDelay();
    virtual int getROBO_cplDelay();
    virtual int getROBO_defDelay();
    virtual int getROBO_conDelay();
    virtual int getROBO_robDelay();
    virtual int getROBO_recDelay();
    virtual int getROBO_loadFlags();
    virtual int getROBO_lossFlags();
    virtual int getROBO_absReload();

    void ypabact_func65__sub0();

    bool IsPlayerRobo() const;
    bool IsPlayerRoboAIBehavior() const;
    bool IsPlayerRoboAIBehaviorMoveActive() const;
    bool GetPlayerRoboAIBehaviorMoveTarget(vec3d *target) const;
    bool GetPlayerRoboRelocationTarget(vec3d *target, bool *isTeleport) const;
    static int ScalePlayerMobileMoveEnergyCost(int cost);

public:
    void HandleUserCommands(update_msg *arg);

protected:

    void checkCommander();
    void InitForce(NC_STACK_ypabact *unit);
    void sub_4A9F24(NC_STACK_ypabact *unit);

    NC_STACK_ypabact *AllocForce(robo_loct1 *arg);

    void buildConquer();
    void buildDefense();
    void buildRobo();
    void buildReconnoitre();
    void buildSupport(update_msg *arg);

    void buildRadar(update_msg *arg);
    void buildPower(update_msg *arg);
    void buildSafe(update_msg *arg);
    void changePlace();


    void AI_doWish(update_msg *arg);
    void AI_service(update_msg *arg);
    void AI_clearAttackerSlots();
    void AI_solveTrouble(update_msg *arg);
    void AI_checkWorld(update_msg *arg);

    void doBeamUpdate(int a2);
    void doUserCommands(update_msg *arg);
    bool TryStartPlayerMobileMove(update_msg *arg);
    bool ShouldUsePlayerMobileMove() const;
    bool ShouldUsePlayerRoboIdleMotion() const;
    bool IsPlayerDirectlyControllingThisRobo() const;
    bool UpdatePlayerMobileMove(update_msg *arg);
    bool UpdatePlayerRoboIdleMotion(update_msg *arg);
    int CalcPlayerMobileMoveEnergyCost(update_msg *arg) const;
    int GetHostCreationTime(const NC_STACK_ypabact *unit) const;
    void ResetPlayerMobileMove();
    void UpdatePlayerMobileMoveEnergy(float currentTargetDistance, bool forceFinish);
    void DrainPlayerMobileMoveResource(int resourceTotal, float &resourceRemaining, float &resourceRemainder, int &resourceValue, uint8_t lossFlag, float progressDistance, bool forceFinish);
    void ResetPlayerRoboResourceTrend();
    void UpdatePlayerRoboResourceTrend(int frameTime);
    void UpdatePlayerRoboResourceTrendSlot(int slot, int value, uint8_t flag, int frameTime);
    bool ShouldUsePlayerRoboResourceTrend() const;
    void ResetPlayerMobileCockpitPitch();
    void ApplyPlayerMobileMovePitch(float speedPitchScale);
    void PositionRoboGuns();
    void wallow(update_msg *arg);
    void searchEnemyRobo();
    void usersRoboEnergyCheck();

    void checkDanger();
    size_t checkCollisions(float a2);
    void ChangeSectorEnergyFromRoboCollision(yw_arg129 *arg);

    bool yparobo_func70__sub2__sub1();
    void yparobo_func70__sub2__sub0();
    int yparobo_func70__sub6__sub0(const Common::Point &sc);
    int yparobo_func70__sub6__sub2(const Common::Point &sc);
    int yparobo_func70__sub6__sub1(const Common::Point &sc);
    int yparobo_func70__sub6__sub7();
    int yparobo_func70__sub6__sub6(int *a2, Common::Point *pCellId);
    int yparobo_func70__sub6__sub5(int *a2, Common::Point *pCellId);
    int yparobo_func70__sub6__sub13();
    int yparobo_func70__sub6__sub12();
    int yparobo_func70__sub6__sub3(const Common::Point &sc);
    int yparobo_func70__sub6__sub4(const Common::Point &sc);
    int yparobo_func70__sub6__sub8();
    int yparobo_func70__sub6__sub9();
    int yparobo_func70__sub6__sub10();
    int yparobo_func70__sub6__sub11();
    int sub_4F4E48(const Common::Point &cellId);
    int64_t VisibleDefenders(const Common::Point &sc) const;
    bool IsThreatOpen(const NC_STACK_ypabact *target, int maxSquads, bool nearOnly) const;
    void dropStaleWishes();
    float sub_4F4C6C(NC_STACK_ypabact *bctnd);

    int yparobo_func134__sub1(robo_arg134 *arg);

    void sub_4A4538(NC_STACK_ypabact *bact);
    void sub_4A448C(NC_STACK_ypabact *bact);

    int sb_0x4a45cc__sub0(NC_STACK_ypabact *bact);
    void sb_0x4a7010__sub1__sub0(NC_STACK_ypabact *unit1, NC_STACK_ypabact *unit2);
    void sb_0x4a7010__sub1(NC_STACK_ypabact *unit, robo_t1 *rbt);
    int sub_4A5A08(NC_STACK_ypabact *bact, float a2, float a3);
    int sub_4A58C0(NC_STACK_ypabact *bact, NC_STACK_ypabact *bact2);

    void sub_4A1270(const vec3d &vaxis, float angle);
    void sub_4A1014(float angle);
    void sub_4A10E8(float angle);

    cellArea * yparobo_func0__sub0();
    void sub_4F4FF4(int a2, setTarget_msg *parg67);

    void yparobo_func71__sub0(update_msg *arg);
    int FindBestBldPowerStation();
    int FindBestBldDefenceCenter();
    int FindBestBldRadar();


public:

    //Data
    static constexpr const char * __ClassName = "yparobo.class";


    float _roboFlotage = 0.0f;
    World::rbcolls _roboColls;
    float _roboYPos = 0.0f;
    bool _shapeWallowPending = false;
    double _shapeWallowRequestedY = 0;

    float _roboTwistStrength = 0.0f;
    float _roboFluxStrength = -1.0f; // Absent: legacy player bob with no AI flux.
    int32_t _roboState = 0;
    int _roboNewAI = 0;
    int _roboTimeScale = 0;

    uint8_t _roboEpConquer = 0;
    uint8_t _roboEpRadar = 0;
    uint8_t _roboEpPower = 0;
    uint8_t _roboEpDefense = 0;
    uint8_t _roboEpSafety = 0;
    uint8_t _roboEpRecon = 0;
    uint8_t _roboEpChangePlace = 0;
    uint8_t _roboEpRobo = 0;

    int _roboDockEnerg = 0;
    int _roboDockCnt = 0;
    uint32_t _roboDockUser = 0;
    int _roboDockTime = 0;
    vec3d _roboDockTargetPos;
    NC_STACK_ypabact *_roboDockTargetBact = nullptr;
    uint8_t _roboDockTargetType = 0;
    uint8_t _roboDockAggr = 0;
    uint32_t _roboDockTargetCommandID = 0;
    vec3d _roboDockPos;

    int _roboRadarValue = 0;
    cellArea *_roboRadarCell = nullptr;  //For AI
    int _roboRadarCellID = 0;  //For AI
    int _roboRadarCellIndex = 0;
    int _roboRadarTime = 0;
    int _roboRadarDelay = 0; //??

    int _roboSafetyValue = 0;
    cellArea *_roboSafetyCell = nullptr;  //For AI
    int _roboSafetyCellID = 0;  //For AI
    int _roboSafetyCellIndex = 0;
    int _roboSafetyTime = 0;
    int _roboSafetyDelay = 0; //??

    //Power
    int _roboPowerValue = 0;
    cellArea *_roboPowerCell = nullptr;  //For AI
    int _roboPowerCellID = 0;  //For AI
    int _roboPowerCellIndex = 0;
    int _roboPowerTime = 0;
    bool _roboPowerPaused = false; // the running power delay is a pause of this AI, not the level's opening delay
    int _roboPowerDelay = 0; //??

    //Enemy
    int _roboEnemyValue = 0;
    cellArea *_roboEnemyCell = nullptr;  //For AI
    int _roboEnemyCellID = 0;  //For AI
    uint32_t _roboEnemyCommandID = 0;  //For AI
    int _roboEnemyTime = 0;
    uint32_t _roboEnemyDiv = 0;
    int _roboEnemyDelay = 0; //??

    int _roboConqValue = 0;
    cellArea *_roboConqCell = nullptr;  //For AI
    int _roboConqCellID = 0;  //For AI
    int _roboConqCellIndex = 0;
    int _roboConqTime = 0;
    int _roboConqDelay = 0; //??

    int _roboPositionValue = 0;
    cellArea *_roboPositionCell = nullptr;  //For AI
    int _roboPositionCellID = 0;  //For AI
    int _roboPositionCellIndex = 0;  //For AI
    int _roboPositionTime = 0;
    int _roboPositionDelay = 0; //??

    int _roboExploreValue = 0;
    cellArea *_roboExploreCell = nullptr;  //For AI
    int _roboExploreCellID = 0;  //For AI
    int _roboExploreCellIndex = 0;  //For AI
    int _roboExploreTime = 0;
    int _roboExploreDelay = 0; //??
    int _roboSupportDelay = 0; // support wish, paced like the defence wish

    int _roboDangerValue = 0;
    cellArea *_roboDangerCell = nullptr;  //For AI
    int _roboDangerCellID = 0;  //For AI
    uint32_t _roboDangerCommandID = 0;  //For AI
    int _roboDangerTime = 0;
    int _roboDangerDelay = 0; //??

    int _roboVehicleCellID = 0;  //For AI
    cellArea *_roboVehicleCell = nullptr;  //For AI
    int _roboVehicleDuty = 0;  //For AI
    uint32_t _roboVehicleCommandID = 0;  //For AI


    int _roboBuildingCellID = 0;  //For AI
    cellArea *_roboBuildingCell = nullptr;  //For AI
    int _roboBuildingDuty = 0;  //For AI

    int _roboTestEnemyTime = 0;

    std::vector<World::TRoboGun> _roboGuns;

    int _roboEnergyLife = 0; //??

    int _roboEnergyMove = 0; //??

    uint8_t _roboFillMode = 0;
    uint8_t _roboEnergyLoadFlags = 0;
    uint8_t _roboEnergyLossFlags = 0;

    struct PlayerRoboResourceTrend
    {
        int sampleValue = 0;
        int windowTime = 0;
        int holdTime = 0;
        int direction = 0;
        bool initialized = false;
    };

    std::array<PlayerRoboResourceTrend, 3> _playerRoboResourceTrends;
    uint8_t _playerRoboResourceTrendLoadFlags = 0;
    uint8_t _playerRoboResourceTrendLossFlags = 0;

    int _roboEnergyReloadPS = 0; // Reload per second

    int _roboBuildSpare = 0;
    int _roboVehicleSpare = 0;

    int _roboBeamTimePre = 0;
    vec3d _roboBeamPos;
    int _roboBeamFXTime = 0;

    bool _playerRoboAIBehavior = false;
    bool _playerRoboAIBehaviorMoveActive = false;
    int _playerRoboAIBehaviorTargetCellID = 0;
    cellArea *_playerRoboAIBehaviorTargetCell = nullptr;
    int _playerRoboAIBehaviorEnergyTotal = 0;
    float _playerRoboAIBehaviorEnergyRemaining = 0.0f;
    float _playerRoboAIBehaviorEnergyRemainder = 0.0f;
    int _playerRoboAIBehaviorMainEnergyTotal = 0;
    float _playerRoboAIBehaviorMainEnergyRemaining = 0.0f;
    float _playerRoboAIBehaviorMainEnergyRemainder = 0.0f;
    int _playerRoboAIBehaviorBuildEnergyTotal = 0;
    float _playerRoboAIBehaviorBuildEnergyRemaining = 0.0f;
    float _playerRoboAIBehaviorBuildEnergyRemainder = 0.0f;
    int _playerRoboAIBehaviorMoveEnergyTotal = 0;
    float _playerRoboAIBehaviorMoveEnergyRemaining = 0.0f;
    float _playerRoboAIBehaviorMoveEnergyRemainder = 0.0f;
    float _playerRoboAIBehaviorTotalDistance = 0.0f;
    float _playerRoboAIBehaviorLastDistance = 0.0f;
    std::array<robo_t1, 16> _roboAttackers;
    int _roboAttackersTime = 0;
    int _roboAttackersClearTime = 0; //FIX IT
};

#endif // YROBO_H_INCLUDED
