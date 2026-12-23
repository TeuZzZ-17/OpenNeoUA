// NC_STACK_embed: reader of resources embedded in SET.BAS archives.
#ifndef EMBED_H_INCLUDED
#define EMBED_H_INCLUDED

#include "nucleus/nucleas.h"
#include <deque>

class NC_STACK_embed: public NC_STACK_nucleus
{
public:
    size_t Init(IDVList &) override;
    size_t Deinit() override;
    size_t LoadingFromIFF(IFFile **file) override;
    size_t SavingIntoIFF(IFFile **file) override;

    NC_STACK_embed() {};
    ~NC_STACK_embed() override {};

    const std::string ClassName() const override {
        return __ClassName;
    };

    //Data
    static constexpr const char * __ClassName = "embed.class";

    std::deque<NC_STACK_rsrc *> _resources;
};

#endif // EMBED_H_INCLUDED
