// NC_STACK_ypagun: gun/flak turret attached to a host station or building.
#ifndef YGUN_H_INCLUDED
#define YGUN_H_INCLUDED

#include "nucleus/nucleas.h"
#include "game/ypabact.h"

class NC_STACK_ypagun: public NC_STACK_ypabact
{
public:
    size_t Init(IDVList &stak) override;
    size_t Deinit() override;
    size_t SetParameters(IDVList &stak) override;
    void AI_layer2(update_msg *arg) override;
    void AI_layer3(update_msg *arg) override;
    void User_layer(update_msg *arg) override;
    void FightWithBact(bact_arg75 *arg) override;
    void Die() override;
    size_t SetPosition(bact_arg80 *arg) override;
    void EnergyInteract(update_msg *arg) override;
    EnergyFlow::Rates GetPowerFlow() override;
    void Renew() override;
    bool TestTargetSector(const NC_STACK_ypabact *) const override;
    void ApplyMountAngles(const World::TRoboGun &mount);
    virtual void ypagun_func128(const vec3d &basis, bool directDown);
    virtual vec3d ypagun_func129(const vec3d &axis, float angle);

    NC_STACK_ypagun()
    {
        _gunMaxUp    = 0.0;
        _gunMaxDown  = 0.0;
        _gunMaxSide  = 0.0;
        _gunBasis    = vec3d(0.0, 0.0, 0.0);
        _gunRott     = vec3d(0.0, 0.0, 0.0);
        _gunType  = 0;
        _gunFireTime = 0;
        _gunFireCount = 0;
        _gunFlags = 0;
        _gunDownTime = 0;
        _pedestalDistance = -1.0f;
    };
    ~NC_STACK_ypagun() override {};

    const std::string ClassName() const override {
        return __ClassName;
    };

    enum GUN_ATT
    {
        GUN_ATT_SIDEANGLE = 0x80002000,
        GUN_ATT_UPANGLE = 0x80002001,
        GUN_ATT_DOWNANGLE = 0x80002002,
        GUN_ATT_FIRETYPE = 0x80002003,
        GUN_ATT_FIRETIME = 0x80002004,
        GUN_ATT_SETGROUND = 0x80002005,
        GUN_ATT_ROBOGUN = 0x80002006,
        GUN_ATT_LEVITATE = 0x80002007
    };

    enum GUN_TYPE
    {
        GUN_TYPE_DUMMY  = 0, // passive/non-targetable legacy-style module
        GUN_TYPE_REAL   = 1, // flak
        GUN_TYPE_PROTO  = 2, // mg
        GUN_TYPE_RADAR  = 3, // passive, damageable/targetable radar module
        GUN_TYPE_POWER  = 4, // passive, damageable/targetable power module
        GUN_TYPE_SPAWNER = 5 // passive vehicle spawner
    };

    enum GUN_FLAGS
    {
        GUN_FLAGS_GROUND   = 1,
        GUN_FLAGS_ROBO     = 2,
        GUN_FLAGS_FALLDOWN = 4,
        GUN_FLAGS_SHOT     = 8,
        GUN_FLAGS_LEVITATE  = 16
    };

    virtual void setGUN_sideAngle(int);
    virtual void setGUN_upAngle(int);
    virtual void setGUN_downAngle(int);
    virtual void setGUN_fireType(int);
    virtual void setGUN_fireTime(int);
    virtual void setGUN_setGround(int);
    virtual void setGUN_roboGun(int);
    virtual void setGUN_levitate(int);
    bool getGUN_levitate() const { return (_gunFlags & GUN_FLAGS_LEVITATE) != 0; }

    virtual int getGUN_sideAngle();
    virtual int getGUN_upAngle();
    virtual int getGUN_downAngle();
    virtual int getGUN_fireType();
    virtual int getGUN_fireTime();
    virtual bool getGUN_setGround();
    virtual bool IsRoboGun() const;

    // Radio reports of the player's guns: only guns with their own voice set speak.
    bool HasVoiceSet() const;
    void ReportToHostStation(int msgID, int priority, int cooldownMs = 0);
    void DieFromLostSupport();
    bool IsPrimaryWeaponElevationAllowed(const vec3d &direction, bool useNativeLimits = false) const override;
    bool IsSpawner() const { return _gunType == GUN_TYPE_SPAWNER; }

    bool IsPassiveModule() const
    {
        return _gunType == GUN_TYPE_RADAR || _gunType == GUN_TYPE_POWER || IsSpawner() ||
               (_gunType == GUN_TYPE_DUMMY && (_isUnitGunChild || _spawn_units));
    }


    bool CheckPedestal();

private:
    bool UsesContinuousRotation() const { return _gunType == GUN_TYPE_RADAR || IsSpawner(); }
    void UpdateContinuousRotation(const update_msg *arg);

public:

    //Data
    static constexpr const char * __ClassName = "ypagun.class";

    float _gunMaxUp = 0.0f;
    float _gunMaxDown = 0.0f;
    float _gunMaxSide = 0.0f;
    vec3d _gunBasis; // Basis Z
    vec3d _gunRott; // Basis Y
    uint8_t _gunType = 0;
    int _gunFireTime = 0;
    int _gunFireCount = 0;
    uint8_t _gunFlags = 0;
    int _gunDownTime = 0;
    float _pedestalDistance = 0.0f; // support distance from the first pedestal check, -1 = not measured
};

#endif // YGUN_H_INCLUDED
