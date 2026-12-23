// ILBM/VBMP image loader (NC_STACK_ilbm).
#ifndef ILBM_H_INCLUDED
#define ILBM_H_INCLUDED

#include "nucleus/bitmap.h"

// Legacy colour-key PNG pages (fonts, ILBM replacements): alpha < 128 becomes the
// 255|255|0 key colour and every other pixel turns opaque; blending is switched off.
void ILBM_NormalizeLegacyColorKeyPngSurface(SDL_Surface *s);

struct BMHD_type
{
    uint16_t width = 0;
    uint16_t height = 0;
    uint16_t x = 0;
    uint16_t y = 0;
    int8_t nPlanes = 0;
    int8_t masking = 0;
    int8_t compression = 0;
    int8_t flags = 0;
    uint16_t transparentColor = 0;
    int8_t xAspect = 0;
    int8_t yAspect = 0;
    uint16_t pageWidth = 0;
    uint16_t pageHeight = 0;
};

struct VBMP_type
{
    uint16_t width = 0;
    uint16_t height = 0;
    uint16_t flags = 0;
};

class NC_STACK_ilbm: public NC_STACK_bitmap
{
public:
    size_t Init(IDVList &stak) override;
    size_t LoadingFromIFF(IFFile **file) override;
    size_t SavingIntoIFF(IFFile **pmfile) override;
    rsrc * rsrc_func64(IDVList &stak) override;
    size_t rsrc_func66(rsrc_func66_arg *arg) override;

    NC_STACK_ilbm() {};
    ~NC_STACK_ilbm() override {};

    const std::string ClassName() const override {
        return __ClassName;
    };

    enum ILBM_ATT
    {
        ILBM_ATT_FMT = 0x80003000,
        ATT_ALPHAPALETTE = 0x80003001, // Special mode for compatibility
    };

    virtual void setILBM_saveFmt(int);

    virtual int getILBM_saveFmt();

    size_t ilbm_func5__sub0(NC_STACK_ilbm *obj, IFFile **pmfile);
    rsrc * READ_ILBM(IDVList &stak, IFFile *mfil, int val5);

    //Data
    static constexpr const char * __ClassName = "ilbm.class";

public:
    bool _saveAsIlbm = false;
};

#endif // ILBM_H_INCLUDED
