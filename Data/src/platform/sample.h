// NC_STACK_sample: sound sample resource.
#ifndef SAMPLE_H_INCLUDED
#define SAMPLE_H_INCLUDED

#include "nucleus/rsrc.h"
#include "system/sound.h"

class NC_STACK_sample: public NC_STACK_rsrc
{
public:
    size_t Init(IDVList &stak) override;
    rsrc * rsrc_func64(IDVList &stak) override;
    size_t rsrc_func65(rsrc *pres) override;

    NC_STACK_sample() {};
    ~NC_STACK_sample() override {};

    const std::string ClassName() const override {
        return __ClassName;
    };

    enum SMPL_ATT
    {
        SMPL_ATT_PSAMPLE = 0x80002000,
        SMPL_ATT_TYPE = 0x80002001,
        SMPL_ATT_LEN = 0x80002002,
        SMPL_ATT_BUFFER = 0x80002003
    };

    virtual TSampleData *GetSampleData();
    virtual int getSMPL_type();
    virtual int getSMPL_len();
    virtual void *getSMPL_buffer();

    //Data
    static constexpr const char * __ClassName = "sample.class";

public:
    TSampleData * p_sampl = nullptr;
};

#endif // SAMPLE_H_INCLUDED
