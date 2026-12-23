// NC_STACK_network: network object interface.
#ifndef NETWORK_H_INCLUDED
#define NETWORK_H_INCLUDED

#include "nucleus/nucleas.h"



class NC_STACK_network: public NC_STACK_nucleus
{
public:
    size_t Init(IDVList &stak) override;
    size_t Deinit() override;

    NC_STACK_network() {

    };
    ~NC_STACK_network() override {};

    const std::string ClassName() const override {
        return __ClassName;
    };
    //Data
    static constexpr const char * __ClassName = "network.class";
};

#endif // NETWORK_H_INCLUDED
