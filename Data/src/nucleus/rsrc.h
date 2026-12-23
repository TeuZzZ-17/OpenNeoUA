// Resource base (NC_STACK_rsrc): shared, reference-counted resources such as bitmaps and skeletons.
#ifndef RSRC_H_INCLUDED
#define RSRC_H_INCLUDED

#include <string>
#include <list>
#include "nucleus/nucleas.h"

struct rsrc;

using RSRCList = std::list<rsrc *>;

struct rsrc
{
    const std::string name;
    const bool shared;

    int32_t ref_cnt = 0;
    void *data = nullptr;
    int textureArchiveSet = 0;
    std::string variantKey;
    RSRCList::iterator listIt;
    bool listLinked = false;

    rsrc(const std::string &_name, bool _shared):
        name(_name),
        shared(_shared)
    {
        ref_cnt = 0;
        data = nullptr;
    }
};

struct rsrc_func66_arg
{
    const char *filename;
    IFFile *file = nullptr;
    int OpenedStream = 0;
};

class NC_STACK_rsrc: public NC_STACK_nucleus
{
public:
    size_t Init(IDVList &stak) override;
    size_t Deinit() override;
    virtual rsrc * rsrc_func64(IDVList &stak);
    virtual size_t rsrc_func65(rsrc *res);
    virtual size_t rsrc_func66(rsrc_func66_arg *arg) {
        return 0;
    };

    NC_STACK_rsrc()
    {
        resource = nullptr;
        _flags = 0;
    };

    ~NC_STACK_rsrc() override {};

    const std::string ClassName() const override {
        return __ClassName;
    };

    enum RSRC_ATT
    {
        RSRC_ATT_NAME = 0x80001000,
        RSRC_ATT_TRYSHARED = 0x80001001,
        RSRC_ATT_PDATA = 0x80001002,
        RSRC_ATT_DONTCOPY = 0x80001003,
        RSRC_ATT_PIFFFILE = 0x80001005,
        RSRC_ATT_SHAREDLIST = 0x80001006,
        RSRC_ATT_PRIVATELIST = 0x80001007,
        RSRC_ATT_TOTAIL = 0x80001008,
        RSRC_ATT_SKIP_SET_LOOSE_OVERRIDE = 0x80001009,
        RSRC_ATT_SET_LOOSE_PNG_PATH = 0x8000100A,
        RSRC_ATT_EXTERNAL_TEXTURE_FILE = 0x8000100B,
        RSRC_ATT_EXTERNAL_VARIANT_KEY = 0x8000100C
    };

    //Set

    //Get
    virtual const std::string getRsrc_name() const;
    virtual int getRsrc_tryShared();
    virtual void *getRsrc_pData();
    virtual int getRsrc_dontCopy();

    virtual bool IsSameRes(NC_STACK_rsrc *res)
    {
        return resource == res->resource;
    }

    // Last-resort texture source for external BASEs: the SET.BAS of another set (Set1).
    // The world installs these; Load fills the archive resources, Release frees what nobody uses.
    static void (*FallbackArchiveLoad)(int setId);
    static void (*FallbackArchiveRelease)();

    // Keeps a loaded Set1 fallback archive alive across a whole level/set load so
    // multiple missing textures do not reload and destroy Set1/SET.BAS repeatedly.
    class ScopedFallbackArchiveBatch
    {
    public:
        ScopedFallbackArchiveBatch();
        ~ScopedFallbackArchiveBatch();
        ScopedFallbackArchiveBatch(const ScopedFallbackArchiveBatch &) = delete;
        ScopedFallbackArchiveBatch &operator=(const ScopedFallbackArchiveBatch &) = delete;
    };

    //Data
public:
    static constexpr const char * __ClassName = "rsrc.class";

protected:
    rsrc *resource = nullptr;
    uint32_t _flags = 0;

protected:
    static RSRCList privateList;
    static RSRCList publicList;
};

#endif // RSRC_H_INCLUDED
