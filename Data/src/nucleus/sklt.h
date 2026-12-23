// NC_STACK_sklt: skeleton loaded from an SKLT file.
#ifndef SKLT_H_INCLUDED
#define SKLT_H_INCLUDED

#include "nucleus/skeleton.h"

class NC_STACK_sklt: public NC_STACK_skeleton
{
public:
    size_t LoadingFromIFF(IFFile **file) override;
    virtual size_t func6(IFFile **file);
    rsrc * rsrc_func64(IDVList &stak) override;
    size_t rsrc_func66(rsrc_func66_arg *arg) override;

    NC_STACK_sklt() {};
    ~NC_STACK_sklt() override {};

    const std::string ClassName() const override {
        return __ClassName;
    };

    //Data
    static constexpr const char * __ClassName = "sklt.class";
};

#endif // SKLT_H_INCLUDED
